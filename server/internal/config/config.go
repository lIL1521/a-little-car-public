package config

import "time"

type Config struct {
	// --- 密码/TOTP 限流 ---
	Limit     int           // 失败重试上限（密码登录 & TOTP 共用）
	LimitTime time.Duration // 锁定持续时长

	// --- 日志 ---
	Debug bool // 是否开启 debug 级别日志

	// --- JWT ---
	JwtSecret     string        // JWT 签名密钥
	JwtExpiration time.Duration // JWT 有效时长

	// --- 端口 ---
	HttpPort string // HTTP API 监听端口
	MqttPort string // MQTT Broker 监听端口

	// --- MQTT Broker 客户端连接地址 ---
	MqttBrokerAddr string // 返回给客户端的 MQTT Broker 完整地址（如 mqtt://192.168.1.100:1883）

	// --- 存储 ---
	DbPath string // SQLite 数据库文件路径

	// --- 网络 ---
	BindAddr      string   // HTTP 监听地址 (默认 127.0.0.1)
	ProxyHeader   string   // 反向代理传递真实 IP 的请求头
	TrustedProxies []string // 可信代理 IP/CIDR 列表

	// --- Web UI ---
	ServeWeb bool // 是否托管嵌入式前端（单文件部署；默认关闭）
}

var Cfg = &Config{}
