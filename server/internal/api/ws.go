package api

import (
	"a-little-car-server/internal/auth"
	"a-little-car-server/internal/database"
	"a-little-car-server/internal/mqtt"
	"encoding/json"
	"log/slog"
	"net/http"
	"strings"

	"github.com/gin-gonic/gin"
	"github.com/gorilla/websocket"
)

// wsUpgrader 基础升级器；CheckOrigin 放行（JWT 已在子协议中校验，同源策略由浏览器端控制）
var wsUpgrader = websocket.Upgrader{
	CheckOrigin: func(r *http.Request) bool { return true },
}

// wsHandler GET /ws?devices=mac1,mac2
//
// 认证：JWT 经 Sec-WebSocket-Protocol 子协议传递（复用 auth.ValidateJWT），
// 服务端在升级响应中回显同一子协议以保证浏览器接受连接。
//
// 数据：推送用户名下设备的实时状态（esp32/{mac}/status）与传感器
// （esp32/{mac}/sensors），消息格式为 {"type":"status|sensors","mac":"..","data":{..}}。
// ?devices= 逗号分隔 BLE MAC，用于过滤只关心的设备；缺省推送名下全部设备。
func wsHandler(c *gin.Context) {
	// 1. 从子协议中取 JWT 并校验
	token := ""
	for _, p := range websocket.Subprotocols(c.Request) {
		if p != "" {
			token = p
			break
		}
	}
	if token == "" {
		c.JSON(http.StatusUnauthorized, gin.H{"error": "missing jwt in Sec-WebSocket-Protocol"})
		return
	}
	username, err := auth.ValidateJWT(token)
	if err != nil {
		c.JSON(http.StatusUnauthorized, gin.H{"error": "invalid or expired token"})
		return
	}

	// 2. 用户名下设备（鉴权边界：只能收到自己设备的推送）
	devices, err := database.GetDevicesByUsername(username)
	if err != nil {
		slog.Error("WS: failed to query devices", "error", err)
		c.JSON(http.StatusInternalServerError, gin.H{"error": "failed to query devices"})
		return
	}
	owned := make(map[string]bool, len(devices))
	for _, d := range devices {
		owned[d.BleMac] = true
	}

	// 3. ?devices= 过滤（逗号分隔的 BLE MAC；未指定则推送全部名下设备）
	filter := map[string]bool{}
	if q := c.Query("devices"); q != "" {
		for _, mac := range strings.Split(q, ",") {
			mac = strings.TrimSpace(mac)
			if mac != "" {
				filter[mac] = true
			}
		}
	}

	// 4. 升级为 WebSocket（回显子协议）
	upgrader := wsUpgrader
	upgrader.Subprotocols = []string{token}
	conn, err := upgrader.Upgrade(c.Writer, c.Request, nil)
	if err != nil {
		slog.Error("WS upgrade failed", "error", err)
		return
	}
	defer conn.Close()

	// 5. 订阅 MQTT 转发枢纽
	sub := mqtt.Hub.Subscribe()
	defer mqtt.Hub.Unsubscribe(sub)

	slog.Debug("WS connected", "username", username, "filtered", len(filter) > 0)

	// 读协程：监听客户端关闭/异常，避免读取堆积
	done := make(chan struct{})
	go func() {
		defer close(done)
		for {
			if _, _, err := conn.ReadMessage(); err != nil {
				return
			}
		}
	}()

	// 6. 转发循环
	for {
		select {
		case <-done:
			return
		case msg := <-sub:
			// 主题形如 esp32/{mac}/status | esp32/{mac}/sensors
			parts := strings.SplitN(msg.Topic, "/", 3)
			if len(parts) < 3 {
				continue
			}
			mac := parts[1]
			if !owned[mac] || (len(filter) > 0 && !filter[mac]) {
				continue
			}
			typ := "status"
			if strings.HasSuffix(msg.Topic, "/sensors") {
				typ = "sensors"
			}
			out := map[string]interface{}{
				"type": typ,
				"mac":  mac,
				"data": json.RawMessage(msg.Payload),
			}
			// 在 data 载荷内追加 ESP32 在线状态：能收到该设备的传感器消息即认为
			// ESP32 与 MQTT 保持在线（与载荷中的 stm32.online 区分两个芯片的状态）
			if typ == "sensors" {
				var body map[string]interface{}
				if json.Unmarshal(msg.Payload, &body) == nil {
					body["esp32"] = map[string]interface{}{"online": 1}
					if newPayload, err := json.Marshal(body); err == nil {
						out["data"] = json.RawMessage(newPayload)
					}
				}
			}
			outBytes, _ := json.Marshal(out)
			if err := conn.WriteMessage(websocket.TextMessage, outBytes); err != nil {
				return
			}
		}
	}
}
