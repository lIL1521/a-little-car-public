package database

import (
	"fmt"
	"time"
	"unicode"

	"gorm.io/driver/sqlite"
	"gorm.io/gorm"
)

type User struct {
	Username     string `gorm:"primaryKey"`
	PasswordHash string
	TotpSecret   string
	RetryCount   int
	LockedUntil  time.Time
	LastOtp      string // 防止同一时间步长重放
	LastOtpStep  int64  // 记录时间步长
}

type Device struct {
	BleMac       string `gorm:"primaryKey"` // 小车蓝牙MAC
	Username     string // 绑定的用户
	MqttClientID string `gorm:"uniqueIndex"` // 动态生成的MQTT ClientID（全局唯一）
	MqttPass     string // 动态生成的MQTT密码（SHA-256哈希）
}

// UserSession 手机/App 端 MQTT 会话凭证（JWT 保护下发，支持同账号多设备）
type UserSession struct {
	ID           uint   `gorm:"primaryKey;autoIncrement"`
	Username     string // 所属用户
	MqttClientID string `gorm:"uniqueIndex"` // app_<random>，全局唯一
	MqttPass     string // MQTT密码（SHA-256哈希）
	CreatedAt    time.Time
}

var DB *gorm.DB

// containsCJK 检测路径是否包含中日韩文字（中文目录会导致 SQLite 在某些系统上异常）
func containsCJK(s string) bool {
	for _, r := range s {
		if unicode.In(r, unicode.Han, unicode.Hangul, unicode.Hiragana, unicode.Katakana) {
			return true
		}
	}
	return false
}

func InitDB(dbPath string) {
	if containsCJK(dbPath) {
		panic(fmt.Sprintf("database path contains CJK characters, which is unsupported: %s\nPlease move the database to a path without Chinese/Japanese/Korean characters.", dbPath))
	}

	var err error
	DB, err = gorm.Open(sqlite.Open(dbPath), &gorm.Config{})
	if err != nil {
		panic("failed to connect database: " + err.Error())
	}
	if err := DB.AutoMigrate(&User{}, &Device{}, &UserSession{}); err != nil {
		panic("failed to auto-migrate database: " + err.Error())
	}
}

func SaveUser(username, hash, secret string) error {
	return DB.Create(&User{Username: username, PasswordHash: hash, TotpSecret: secret}).Error
}

func GetUser(username string) (*User, error) {
	var user User
	err := DB.Where("username = ?", username).First(&user).Error
	return &user, err
}

func SaveDevice(device *Device) error {
	return DB.Create(device).Error
}

func GetDeviceByClientID(clientID string) (*Device, error) {
	var device Device
	err := DB.Where("mqtt_client_id = ?", clientID).First(&device).Error
	return &device, err
}

func GetDeviceByBleMac(bleMac string) (*Device, error) {
	var device Device
	err := DB.Where("ble_mac = ?", bleMac).First(&device).Error
	return &device, err
}

// DeleteDeviceByBleMac 解除设备配对（按 BLE MAC 删除设备记录）
func DeleteDeviceByBleMac(bleMac string) error {
	return DB.Where("ble_mac = ?", bleMac).Delete(&Device{}).Error
}

// GetDevicesByUsername 获取指定用户的所有已配对设备（供 App 端查询设备列表）
func GetDevicesByUsername(username string) ([]Device, error) {
	var devices []Device
	err := DB.Where("username = ?", username).Find(&devices).Error
	return devices, err
}

// --- UserSession CRUD ---

func SaveUserSession(session *UserSession) error {
	return DB.Create(session).Error
}

func GetUserSessionByClientID(clientID string) (*UserSession, error) {
	var session UserSession
	err := DB.Where("mqtt_client_id = ?", clientID).First(&session).Error
	return &session, err
}

// GetUserSessionsByUsername 获取用户所有活跃会话（用于管理/查询）
func GetUserSessionsByUsername(username string) ([]UserSession, error) {
	var sessions []UserSession
	err := DB.Where("username = ?", username).Find(&sessions).Error
	return sessions, err
}

// DeleteUserSession 删除指定会话（用于登出/清理）
func DeleteUserSession(clientID string) error {
	return DB.Where("mqtt_client_id = ?", clientID).Delete(&UserSession{}).Error
}

// DeleteUserSessionsByUsername 删除用户所有会话（重置密码时使用）
func DeleteUserSessionsByUsername(username string) error {
	return DB.Where("username = ?", username).Delete(&UserSession{}).Error
}
