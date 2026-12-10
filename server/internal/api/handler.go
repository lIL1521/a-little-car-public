package api

import (
	"a-little-car-server/internal/auth"
	"a-little-car-server/internal/config"
	"a-little-car-server/internal/database"
	"a-little-car-server/internal/mqtt"
	"a-little-car-server/internal/web"
	"crypto/rand"
	"encoding/hex"
	"io"
	"log/slog"
	"net/http"
	"strings"

	"github.com/gin-gonic/gin"
	mqttPackets "github.com/mochi-mqtt/server/v2/packets"
)

// StartHTTPServer 启动 HTTP/WS 服务。返回 *http.Server 以供调用方优雅关闭
// （收到退出信号时调用 Shutdown 等待进行中的请求完成）。
func StartHTTPServer(addr string, proxyHeader string, trustedProxies []string) *http.Server {
	// 设置为 release 模式，避免 debug 日志和 trusted proxy 警告
	gin.SetMode(gin.ReleaseMode)
	r := gin.New()
	r.Use(gin.Recovery())

	// 代理配置
	if proxyHeader != "" && len(trustedProxies) > 0 {
		// 设置信任的代理 IP/CIDR
		if err := r.SetTrustedProxies(trustedProxies); err != nil {
			slog.Error("Failed to set trusted proxies", "error", err)
		}
		// 指定代理传递真实 IP 的请求头
		r.RemoteIPHeaders = []string{proxyHeader}
		r.ForwardedByClientIP = true
		slog.Info("Proxy trusted", "header", proxyHeader, "proxies", trustedProxies)
	} else {
		// 显式配置可信代理（空值表示不信任任何代理）
		r.SetTrustedProxies(nil)
	}

	api := r.Group("/api")
	{
		api.POST("/login", loginHandler)
		api.POST("/pair", pairHandler)

		// 需要 JWT 认证的路由组（后续可扩展）
		authorized := api.Group("/")
		authorized.Use(jwtAuthMiddleware())
		{
			authorized.POST("/mqtt/credential", mqttCredentialHandler)
			authorized.GET("/devices", listDevicesHandler)
			authorized.GET("/devices/:ble_mac/status", deviceStatusHandler)
			authorized.DELETE("/devices/:ble_mac", unpairDeviceHandler)
			authorized.DELETE("/mqtt/credential", deleteMqttCredentialHandler)
		}
	}

	// WebSocket：JWT 经 Sec-WebSocket-Protocol 子协议传递，实时推送设备状态/传感器
	r.GET("/ws", wsHandler)

	// 嵌入式前端（单文件部署；默认关闭，通过 --serve-web 开启）
	// 用 NoRoute 回退托管：Gin 不允许 "/" 的 catch-all 与 "/api" 静态段共存（会 panic）
	if config.Cfg.ServeWeb {
		webFS, err := web.Static()
		if err != nil {
			slog.Error("Failed to load embedded web UI", "error", err)
		} else {
			fileServer := http.FileServer(http.FS(webFS))
			r.NoRoute(func(c *gin.Context) {
				// 资源存在则直接返回；否则回退 index.html（SPA 路由）
				if f, err := webFS.Open(strings.TrimPrefix(c.Request.URL.Path, "/")); err == nil {
					f.Close()
					fileServer.ServeHTTP(c.Writer, c.Request)
					return
				}
				// API/WS 未匹配路径不落入 SPA 回退，直接 404
				if strings.HasPrefix(c.Request.URL.Path, "/api") || strings.HasPrefix(c.Request.URL.Path, "/ws") {
					c.Status(http.StatusNotFound)
					return
				}
				c.Request.URL.Path = "/"
				fileServer.ServeHTTP(c.Writer, c.Request)
			})
			slog.Info("Web UI enabled", "url", "/")
		}
	}

	srv := &http.Server{
		Addr:    addr,
		Handler: r,
	}

	go func() {
		slog.Info("HTTP Server started", "address", addr)
		if err := srv.ListenAndServe(); err != nil && err != http.ErrServerClosed {
			slog.Error("HTTP Server failed to start", "error", err)
		}
	}()
	return srv
}

// --- JWT 认证中间件 ---

func jwtAuthMiddleware() gin.HandlerFunc {
	return func(c *gin.Context) {
		authHeader := c.GetHeader("Authorization")
		if authHeader == "" {
			c.AbortWithStatusJSON(http.StatusUnauthorized, gin.H{"error": "missing authorization header"})
			return
		}

		// 期望格式: "Bearer <token>"
		parts := strings.SplitN(authHeader, " ", 2)
		if len(parts) != 2 || parts[0] != "Bearer" {
			c.AbortWithStatusJSON(http.StatusUnauthorized, gin.H{"error": "invalid authorization format"})
			return
		}

		username, err := auth.ValidateJWT(parts[1])
		if err != nil {
			c.AbortWithStatusJSON(http.StatusUnauthorized, gin.H{"error": "invalid or expired token"})
			return
		}

		// 将用户名写入上下文，供后续 handler 使用
		c.Set("username", username)
		c.Next()
	}
}

// --- Login / Pair Handler ---

type LoginReq struct {
	Username string `json:"username" binding:"required"`
	Password string `json:"password" binding:"required"`
}

func loginHandler(c *gin.Context) {
	var req LoginReq
	if err := c.ShouldBindJSON(&req); err != nil {
		c.JSON(http.StatusBadRequest, gin.H{"error": "username and password are required"})
		return
	}

	token, err := auth.LoginWithPassword(req.Username, req.Password)
	if err != nil {
		c.JSON(http.StatusUnauthorized, gin.H{"error": "invalid credentials"})
		return
	}

	c.JSON(http.StatusOK, gin.H{
		"message":     "login ok",
		"token":       token,
		"mqtt_broker": config.Cfg.MqttBrokerAddr,
	})
}

type PairReq struct {
	Username string `json:"username" binding:"required"`
	OTP      string `json:"otp" binding:"required"`
	BleMac   string `json:"ble_mac" binding:"required"`
}

func pairHandler(c *gin.Context) {
	var req PairReq
	if err := c.ShouldBindJSON(&req); err != nil {
		c.JSON(http.StatusBadRequest, gin.H{"error": "username, otp and ble_mac are required"})
		return
	}

	if !auth.ValidateTOTP(req.Username, req.OTP) {
		c.JSON(http.StatusForbidden, gin.H{"error": "invalid OTP or locked"})
		return
	}

	// 配对成功，生成动态 MQTT 凭证（device_ 前缀，与 app_ 前缀区分确保全局唯一）
	mqttClientID := "device_" + hex.EncodeToString(randBytesOrPanic(8))
	mqttPass := hex.EncodeToString(randBytesOrPanic(16))
	mqttPassHash := auth.HashMQTTPassword(mqttPass) // 存储哈希，防止数据库泄露导致凭证泄漏

	// 检查设备是否已配对，如果是则更新凭证
	existing, err := database.GetDeviceByBleMac(req.BleMac)
	if err == nil && existing != nil {
		// 已存在则更新 MQTT 凭证
		existing.MqttClientID = mqttClientID
		existing.MqttPass = mqttPassHash
		existing.Username = req.Username
		database.DB.Save(existing)
	} else {
		// 新建设备记录
		device := &database.Device{
			BleMac:       req.BleMac,
			Username:     req.Username,
			MqttClientID: mqttClientID,
			MqttPass:     mqttPassHash,
		}
		if err := database.SaveDevice(device); err != nil {
			slog.Error("failed to save device", "error", err)
			c.JSON(http.StatusInternalServerError, gin.H{"error": "failed to pair device"})
			return
		}
	}

	c.JSON(http.StatusOK, gin.H{
		"status":         "paired",
		"mqtt_client_id": mqttClientID,
		"mqtt_password":  mqttPass,
		"mqtt_broker":    config.Cfg.MqttBrokerAddr,
	})
}

// --- 设备列表（JWT 保护，供 App 端查询已配对设备） ---

// listDevicesHandler 返回当前用户绑定的所有 ESP32 设备列表
func listDevicesHandler(c *gin.Context) {
	username, exists := c.Get("username")
	if !exists {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "missing user context"})
		return
	}
	userStr, ok := username.(string)
	if !ok || userStr == "" {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "invalid user context"})
		return
	}

	devices, err := database.GetDevicesByUsername(userStr)
	if err != nil {
		slog.Error("failed to query devices", "error", err)
		c.JSON(http.StatusInternalServerError, gin.H{"error": "failed to query devices"})
		return
	}

	type DeviceInfo struct {
		BleMac       string `json:"ble_mac"`
		MqttClientID string `json:"mqtt_client_id"`
	}

	result := make([]DeviceInfo, 0, len(devices))
	for _, d := range devices {
		result = append(result, DeviceInfo{
			BleMac:       d.BleMac,
			MqttClientID: d.MqttClientID,
		})
	}

	slog.Info("Device list queried",
		"username", userStr,
		"count", len(result),
	)
	c.JSON(http.StatusOK, gin.H{"devices": result})
}

// deviceStatusHandler 查询指定 BLE MAC 设备的 MQTT 在线状态
func deviceStatusHandler(c *gin.Context) {
	bleMac := c.Param("ble_mac")
	if bleMac == "" {
		c.JSON(http.StatusBadRequest, gin.H{"error": "ble_mac is required"})
		return
	}

	// 获取请求者身份
	username, exists := c.Get("username")
	if !exists {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "missing user context"})
		return
	}
	userStr, ok := username.(string)
	if !ok || userStr == "" {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "invalid user context"})
		return
	}

	// 查数据库获取设备
	device, err := database.GetDeviceByBleMac(bleMac)
	if err != nil {
		c.JSON(http.StatusNotFound, gin.H{"error": "device not found"})
		return
	}

	// 校验设备归属：只允许设备拥有者查询状态
	if device.Username != userStr {
		c.JSON(http.StatusForbidden, gin.H{"error": "device does not belong to current user"})
		return
	}

	// 检查 MQTT Broker 上该客户端是否在线
	online := false
	if mqtt.Server != nil {
		_, ok := mqtt.Server.Clients.Get(device.MqttClientID)
		online = ok
	}

	c.JSON(http.StatusOK, gin.H{
		"ble_mac":        bleMac,
		"mqtt_client_id": device.MqttClientID,
		"online":         online,
	})
}

// randBytesOrPanic 安全生成随机字节，失败则 panic（避免静默使用零值）
func randBytesOrPanic(n int) []byte {
	b := make([]byte, n)
	if _, err := io.ReadFull(rand.Reader, b); err != nil {
		panic("failed to generate random bytes: " + err.Error())
	}
	return b
}

// --- MQTT 凭证生成（JWT 保护，供安卓/App 端使用） ---

// mqttCredentialHandler 为已登录用户生成动态 MQTT 凭证（app_ 前缀）
// 同账号可多次调用，每次生成不同 client_id，实现多设备同时在线
func mqttCredentialHandler(c *gin.Context) {
	username, exists := c.Get("username")
	if !exists {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "missing user context"})
		return
	}
	userStr, ok := username.(string)
	if !ok || userStr == "" {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "invalid user context"})
		return
	}

	mqttClientID := "app_" + hex.EncodeToString(randBytesOrPanic(8))
	mqttPass := hex.EncodeToString(randBytesOrPanic(16))
	mqttPassHash := auth.HashMQTTPassword(mqttPass)

	session := &database.UserSession{
		Username:     userStr,
		MqttClientID: mqttClientID,
		MqttPass:     mqttPassHash,
	}
	if err := database.SaveUserSession(session); err != nil {
		slog.Error("failed to save user session", "error", err)
		c.JSON(http.StatusInternalServerError, gin.H{"error": "failed to generate MQTT credentials"})
		return
	}

	slog.Info("MQTT credential issued for app user",
		"username", userStr,
		"client_id", mqttClientID,
	)
	c.JSON(http.StatusOK, gin.H{
		"mqtt_client_id": mqttClientID,
		"mqtt_password":  mqttPass,
		"mqtt_broker":    config.Cfg.MqttBrokerAddr,
	})
}

// unpairDeviceHandler 解除设备配对（JWT 保护）
// DELETE /api/devices/:ble_mac
func unpairDeviceHandler(c *gin.Context) {
	bleMac := c.Param("ble_mac")
	if bleMac == "" {
		c.JSON(http.StatusBadRequest, gin.H{"error": "ble_mac is required"})
		return
	}

	username, exists := c.Get("username")
	if !exists {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "missing user context"})
		return
	}
	userStr, ok := username.(string)
	if !ok || userStr == "" {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "invalid user context"})
		return
	}

	// 校验设备归属：只能解除自己名下的设备
	device, err := database.GetDeviceByBleMac(bleMac)
	if err != nil {
		c.JSON(http.StatusNotFound, gin.H{"error": "device not found"})
		return
	}
	if device.Username != userStr {
		c.JSON(http.StatusForbidden, gin.H{"error": "device does not belong to current user"})
		return
	}

	// 删除前保存 MQTT ClientID 以便断开连接
	mqttClientID := device.MqttClientID

	// 删除设备记录
	if err := database.DeleteDeviceByBleMac(bleMac); err != nil {
		slog.Error("failed to unpair device", "ble_mac", bleMac, "error", err)
		c.JSON(http.StatusInternalServerError, gin.H{"error": "failed to unpair device"})
		return
	}

	// 断开设备 MQTT 连接，防止已解除配对的设备继续在线
	if mqtt.Server != nil {
		if client, ok := mqtt.Server.Clients.Get(mqttClientID); ok {
			mqtt.Server.DisconnectClient(client, mqttPackets.CodeDisconnect)
			slog.Info("Device MQTT client disconnected after unpair", "client_id", mqttClientID)
		}
	}

	slog.Info("Device unpaired", "ble_mac", bleMac, "username", userStr)
	c.JSON(http.StatusOK, gin.H{"status": "unpaired"})
}

// deleteMqttCredentialHandler 删除当前 App 端的 MQTT 会话凭证（JWT 保护）
// DELETE /api/mqtt/credential
func deleteMqttCredentialHandler(c *gin.Context) {
	username, exists := c.Get("username")
	if !exists {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "missing user context"})
		return
	}
	userStr, ok := username.(string)
	if !ok || userStr == "" {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "invalid user context"})
		return
	}

	// 删除该用户所有 App MQTT 会话
	if err := database.DeleteUserSessionsByUsername(userStr); err != nil {
		slog.Error("failed to delete user sessions", "username", userStr, "error", err)
		c.JSON(http.StatusInternalServerError, gin.H{"error": "failed to delete credentials"})
		return
	}

	slog.Info("MQTT credentials deleted", "username", userStr)
	c.JSON(http.StatusOK, gin.H{"status": "deleted"})
}
