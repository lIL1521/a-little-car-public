package mqtt

import (
	"a-little-car-server/internal/auth"
	"crypto/rand"
	"encoding/hex"
	"encoding/json"
	"log/slog"
	"net"
	"strings"
	"sync"
	"time"

	mqtt "github.com/mochi-mqtt/server/v2"
	"github.com/mochi-mqtt/server/v2/listeners"
	"github.com/mochi-mqtt/server/v2/packets"
)

var Server *mqtt.Server

// --- 延迟测试：进行中的 ping 请求 ---
type pingRequest struct {
	appClientID string
	deviceMac   string
	t1          time.Time
}

var pendingPings sync.Map // map[string]*pingRequest

// --- WebSocket 转发枢纽：把 MQTT 状态/传感器消息推送给浏览器 ---

// WSMessage 一条待推送的 MQTT 消息
type WSMessage struct {
	Topic   string
	Payload []byte
}

// WSHub 简单的发布/订阅枢纽，WS 连接通过 Subscribe/Unsubscribe 注册
// 消费慢的客户端会被丢弃（缓冲 64 条），避免阻塞 broker 回调
type WSHub struct {
	mu      sync.RWMutex
	clients map[chan WSMessage]struct{}
}

// Hub 全局枢纽实例，供 HTTP/WS 层订阅
var Hub = &WSHub{clients: make(map[chan WSMessage]struct{})}

// Subscribe 注册一个消息通道
func (h *WSHub) Subscribe() chan WSMessage {
	h.mu.Lock()
	defer h.mu.Unlock()
	ch := make(chan WSMessage, 64)
	h.clients[ch] = struct{}{}
	return ch
}

// Unsubscribe 注销通道并关闭它
func (h *WSHub) Unsubscribe(ch chan WSMessage) {
	h.mu.Lock()
	defer h.mu.Unlock()
	if _, ok := h.clients[ch]; ok {
		delete(h.clients, ch)
		close(ch)
	}
}

// Publish 广播一条消息到所有订阅者（非阻塞，满则丢弃）
func (h *WSHub) Publish(topic string, payload []byte) {
	h.mu.RLock()
	defer h.mu.RUnlock()
	msg := WSMessage{Topic: topic, Payload: payload}
	for ch := range h.clients {
		select {
		case ch <- msg:
		default:
		}
	}
}

func InitBroker(addr string) error {
	opts := &mqtt.Options{InlineClient: true}
	Server = mqtt.New(opts)

	serverHook := &AuthHook{}
	if err := Server.AddHook(serverHook, nil); err != nil {
		return err
	}

	tcpListener := listeners.NewTCP(listeners.Config{ID: "tcp1", Address: addr})
	if err := Server.AddListener(tcpListener); err != nil {
		return err
	}

	// ─── Ping/Pong 回显 ───
	if err := Server.Subscribe("pong/#", 0, func(cl *mqtt.Client, sub packets.Subscription, pk packets.Packet) {
		parts := strings.SplitN(pk.TopicName, "/", 2)
		if len(parts) < 2 {
			return
		}
		clientID := parts[1]
		recvAt := time.Now()
		go func() {
			if err := Server.Publish("ping/"+clientID, pk.Payload, false, 0); err != nil {
				slog.Warn("Pong echo failed", "client_id", clientID, "error", err)
			}
			slog.Debug("Pong echo timing", "client_id", clientID,
				"server_us", time.Since(recvAt).Microseconds(),
				"payload", string(pk.Payload))
		}()
	}); err != nil {
		return err
	}

	// ─── 延迟测试：Android → Server → ESP32 → Server → Android ───
	// Phase 1: Android 发 latency/{deviceMac}，服务器立即回 ACK 并转发到 esp32/{mac}/ping
	// Phase 2: ESP32 回 esp32/{mac}/pong，服务器计算 RTT 并返回结果给 Android
	if err := Server.Subscribe("latency/+", 0, func(cl *mqtt.Client, sub packets.Subscription, pk packets.Packet) {
		// 注：内联订阅回调中 cl 始终为 InlineClient，需用 pk.Origin 获取原始发布者
		originID := pk.Origin
		if !strings.HasPrefix(originID, "app_") {
			return
		}
		parts := strings.SplitN(pk.TopicName, "/", 2)
		if len(parts) < 2 {
			return
		}
		deviceMac := parts[1]

		b := make([]byte, 4)
		if _, err := rand.Read(b); err != nil {
			return
		}
		reqID := hex.EncodeToString(b)
		t1 := time.Now()

		pendingPings.Store(reqID, &pingRequest{
			appClientID: originID,
			deviceMac:   deviceMac,
			t1:          t1,
		})

		// Phase 1 ACK
		ackPayload, _ := json.Marshal(map[string]interface{}{
			"req_id": reqID,
			"t1":     t1.UnixMilli(),
		})
		go func() {
			if err := Server.Publish("latency/"+originID+"/ack", ackPayload, false, 0); err != nil {
				slog.Warn("Latency ACK failed", "app_client", originID, "error", err)
			}
		}()

		// 转发 ping 到 ESP32
		pingPayload, _ := json.Marshal(map[string]interface{}{"req_id": reqID})
		go func() {
			if err := Server.Publish("esp32/"+deviceMac+"/ping", pingPayload, false, 0); err != nil {
				slog.Warn("Latency forward to ESP32 failed", "device_mac", deviceMac, "error", err)
				pendingPings.Delete(reqID)
			}
		}()

		slog.Debug("Latency test started", "req_id", reqID, "device_mac", deviceMac, "app_client", originID)
	}); err != nil {
		return err
	}

	// ─── ESP32 Pong 响应 ───
	if err := Server.Subscribe("esp32/+/pong", 0, func(cl *mqtt.Client, sub packets.Subscription, pk packets.Packet) {
		// 注：内联订阅回调中 cl 始终为 InlineClient，需用 pk.Origin 获取原始发布者
		if !strings.HasPrefix(pk.Origin, "device_") {
			return
		}
		var msg map[string]interface{}
		if err := json.Unmarshal(pk.Payload, &msg); err != nil {
			return
		}
		reqID, ok := msg["req_id"].(string)
		if !ok || reqID == "" {
			return
		}

		val, exists := pendingPings.LoadAndDelete(reqID)
		if !exists {
			return
		}
		req := val.(*pingRequest)
		t2 := time.Now()
		esp32Rtt := t2.Sub(req.t1).Microseconds()

		resultPayload, _ := json.Marshal(map[string]interface{}{
			"req_id":       reqID,
			"t1":           req.t1.UnixMilli(),
			"t2":           t2.UnixMilli(),
			"esp32_rtt_us": esp32Rtt,
		})
		go func() {
			if err := Server.Publish("latency/"+req.appClientID+"/result", resultPayload, false, 0); err != nil {
				slog.Warn("Latency result failed", "app_client", req.appClientID, "error", err)
			}
		}()

		slog.Debug("Latency test completed", "req_id", reqID, "device_mac", req.deviceMac,
			"esp32_rtt_us", esp32Rtt)
	}); err != nil {
		return err
	}

	// ─── 响应中继：ESP32 → Android ───
	// ESP32 回复 {"cmd":"forward","status":"ok"} 到 esp32/{mac}/resp
	// 服务器合并原始 cmd/status + 状态字段后发布到 esp32/{mac}/status
	if err := Server.Subscribe("esp32/+/resp", 0, func(cl *mqtt.Client, sub packets.Subscription, pk packets.Packet) {
		slog.Debug("Resp relay triggered", "origin", pk.Origin, "topic", pk.TopicName, "payload", string(pk.Payload))
		// 注：内联订阅回调中 cl 始终为 InlineClient，需用 pk.Origin 获取原始发布者
		if !strings.HasPrefix(pk.Origin, "device_") {
			//slog.Debug("Resp relay: not a device, skipping (origin=%s)", pk.Origin)
			return
		}
		statusTopic := strings.Replace(pk.TopicName, "/resp", "/status", 1)

		state := map[string]interface{}{
			"speed": 0, "battery": 80, "fault_code": 0, "channel": "mqtt",
			"ts": time.Now().UnixMilli(),
		}
		var msg map[string]interface{}
		if err := json.Unmarshal(pk.Payload, &msg); err == nil {
			// 透传原始 cmd/status，Android 的 onEsp32Response() 依赖此字段
			if cmd, ok := msg["cmd"]; ok {
				state["cmd"] = cmd
			}
			if status, ok := msg["status"]; ok {
				state["status"] = status
			}
			if s, ok := msg["speed"]; ok {
				state["speed"] = s
			}
			if b, ok := msg["battery"]; ok {
				state["battery"] = b
			}
			if f, ok := msg["fault_code"]; ok {
				state["fault_code"] = f
			}
			if ch, ok := msg["channel"]; ok {
				state["channel"] = ch
			}
		}
		newPayload, err := json.Marshal(state)
		if err != nil {
			return
		}
		slog.Debug("Resp relay publishing", "status_topic", statusTopic, "payload", string(newPayload))
		go func() {
			if err := Server.Publish(statusTopic, newPayload, false, 0); err != nil {
				slog.Warn("Resp relay failed", "client_id", cl.ID, "topic", statusTopic, "error", err)
			} else {
				slog.Debug("Resp relay published OK", "topic", statusTopic)
			}
		}()
	}); err != nil {
		return err
	}

	// ─── 状态 & 传感器 → WebSocket 转发 ───
	// esp32/{mac}/status（响应中继产出）与 esp32/{mac}/sensors（ESP32 传感器上行）
	// 推送给 Hub，由 HTTP WS 端点分发给浏览器
	for _, t := range []string{"esp32/+/status", "esp32/+/sensors"} {
		if err := Server.Subscribe(t, 0, func(cl *mqtt.Client, sub packets.Subscription, pk packets.Packet) {
			Hub.Publish(pk.TopicName, pk.Payload)
		}); err != nil {
			return err
		}
	}

	go func() {
		if err := Server.Serve(); err != nil {
			slog.Error("MQTT Broker serve error", "error", err)
		}
	}()
	slog.Info("MQTT Broker started", "address", addr)
	return nil
}

// --- 认证 Hook 实现 ---

type AuthHook struct {
	mqtt.HookBase
}

func (h *AuthHook) ID() string {
	return "auth-hook"
}

func (h *AuthHook) Provides(b byte) bool {
	return b == mqtt.OnConnectAuthenticate || b == mqtt.OnConnect || b == mqtt.OnDisconnect || b == mqtt.OnACLCheck || b == mqtt.OnPublished
}

func (h *AuthHook) OnConnectAuthenticate(cl *mqtt.Client, pk packets.Packet) bool {
	clientID := string(pk.Connect.ClientIdentifier)
	password := string(pk.Connect.Password)
	if clientID == "" {
		slog.Warn("MQTT authentication rejected: empty client ID")
		return false
	}
	if !auth.ValidateMQTTCredentials(clientID, password) {
		slog.Warn("MQTT authentication failed", "client_id", clientID)
		return false
	}
	return true
}

func (h *AuthHook) OnConnect(cl *mqtt.Client, pk packets.Packet) error {
	// 启用 TCP_NODELAY 禁用 Nagle 算法，避免小包延迟（LAN 下尤为重要）
	if tcpConn, ok := cl.Net.Conn.(*net.TCPConn); ok {
		_ = tcpConn.SetNoDelay(true)
	}
	slog.Info("MQTT Client Connected", "client_id", cl.ID)
	return nil
}

func (h *AuthHook) OnDisconnect(cl *mqtt.Client, err error, expire bool) {
	slog.Info("MQTT Client Disconnected", "client_id", cl.ID, "reason", err)
}

// OnPublished publish 完成回调（publishToSubscribers 已全部送达后触发）
// 用于指令中继：Android 发 {"action":"forward","speed":50}
// 服务器转换成 {"cmd":"forward","params":{"speed":50}} 后重新发布
func (h *AuthHook) OnPublished(cl *mqtt.Client, pk packets.Packet) {
	// 仅处理 app_ 客户端发往 esp32/{mac}/cmd 的消息
	if !strings.HasPrefix(cl.ID, "app_") {
		return
	}
	if !strings.HasSuffix(pk.TopicName, "/cmd") {
		return
	}

	slog.Debug("Cmd relay OnPublished triggered", "client_id", cl.ID, "topic", pk.TopicName, "payload", string(pk.Payload))

	var msg map[string]interface{}
	if err := json.Unmarshal(pk.Payload, &msg); err != nil {
		return
	}
	action, hasAction := msg["action"]
	if !hasAction || action == "" {
		return
	}

	delete(msg, "action")
	delete(msg, "duration_ms")
	delete(msg, "ts")

	params := make(map[string]interface{})
	for k, v := range msg {
		if k != "cmd" {
			params[k] = v
		}
	}
	newMsg := map[string]interface{}{"cmd": action}
	if len(params) > 0 {
		newMsg["params"] = params
	}
	newPayload, err := json.Marshal(newMsg)
	if err != nil {
		return
	}
	// 发布到隔离主题 /relay，避免 ESP32 同时收到原始格式和中继格式
	relayTopic := strings.Replace(pk.TopicName, "/cmd", "/relay", 1)
	slog.Debug("Cmd relay publishing", "topic", relayTopic, "payload", string(newPayload))
	go func() {
		if err := Server.Publish(relayTopic, newPayload, false, 0); err != nil {
			slog.Warn("Cmd relay failed", "client_id", cl.ID, "topic", relayTopic, "error", err)
		} else {
			slog.Debug("Cmd relay published OK", "topic", relayTopic)
		}
	}()
}

// OnACLCheck 发布/订阅权限校验
func (h *AuthHook) OnACLCheck(cl *mqtt.Client, topic string, write bool) bool {
	// 服务端内联客户端放行
	if strings.HasPrefix(cl.ID, "__mochi__") {
		return true
	}
	isApp := strings.HasPrefix(cl.ID, "app_")
	isDevice := strings.HasPrefix(cl.ID, "device_")

	if write {
		// 发布权限
		switch {
		case isApp && strings.HasSuffix(topic, "/cmd"):
			return true
		case isApp && strings.HasPrefix(topic, "pong/"):
			return true
		case isApp && strings.HasPrefix(topic, "latency/"):
			return true
		case isDevice && strings.HasSuffix(topic, "/resp"):
			return true
		case isDevice && strings.HasSuffix(topic, "/pong"):
			return true
		case isDevice && strings.HasSuffix(topic, "/sensors"):
			return true
		default:
			slog.Warn("ACL deny: publish", "client_id", cl.ID, "topic", topic)
			return false
		}
	} else {
		// 订阅权限
		switch {
		case isApp && strings.HasSuffix(topic, "/status"):
			return true
		case isApp && strings.HasPrefix(topic, "ping/"):
			return true
		case isApp && strings.HasPrefix(topic, "latency/"):
			return true
		case isDevice && strings.HasSuffix(topic, "/relay"):
			return true
		case isDevice && strings.HasSuffix(topic, "/ping"):
			return true
		default:
			slog.Warn("ACL deny: subscribe", "client_id", cl.ID, "topic", topic)
			return false
		}
	}
}
