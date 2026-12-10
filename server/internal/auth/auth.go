package auth

import (
	"a-little-car-server/internal/config"
	"a-little-car-server/internal/database"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"strings"
	"sync"
	"time"

	"github.com/golang-jwt/jwt/v5"
	"github.com/pquerna/otp/totp"
	"golang.org/x/crypto/bcrypt"
)

// loginRateLimiter 密码登录的简单内存速率限制
var loginRateLimiter struct {
	sync.Mutex
	attempts map[string]int       // username -> 尝试次数
	locked   map[string]time.Time // username -> 锁定截止时间
}

func init() {
	loginRateLimiter.attempts = make(map[string]int)
	loginRateLimiter.locked = make(map[string]time.Time)
}

var (
	ErrInvalidCredentials = errors.New("invalid credentials")
	ErrInvalidToken       = errors.New("invalid or expired token")
)

func HashPassword(password string) (string, error) {
	bytes, err := bcrypt.GenerateFromPassword([]byte(password), 14)
	return string(bytes), err
}

func CheckPassword(password, hash string) bool {
	err := bcrypt.CompareHashAndPassword([]byte(hash), []byte(password))
	return err == nil
}

// GenerateJWT 为指定用户名生成 JWT token（有效期由 config.Cfg.JwtExpiration 控制）
func GenerateJWT(username string) (string, error) {
	now := time.Now()
	claims := jwt.MapClaims{
		"username": username,
		"exp":      now.Add(config.Cfg.JwtExpiration).Unix(),
		"iat":      now.Unix(),
		"sub":      username,
	}
	token := jwt.NewWithClaims(jwt.SigningMethodHS256, claims)
	return token.SignedString([]byte(config.Cfg.JwtSecret))
}

// ValidateJWT 验证 JWT token，验证通过返回用户名
func ValidateJWT(tokenString string) (string, error) {
	token, err := jwt.Parse(tokenString, func(token *jwt.Token) (interface{}, error) {
		if _, ok := token.Method.(*jwt.SigningMethodHMAC); !ok {
			return nil, ErrInvalidToken
		}
		return []byte(config.Cfg.JwtSecret), nil
	})
	if err != nil {
		return "", ErrInvalidToken
	}

	claims, ok := token.Claims.(jwt.MapClaims)
	if !ok || !token.Valid {
		return "", ErrInvalidToken
	}

	username, ok := claims["username"].(string)
	if !ok {
		return "", ErrInvalidToken
	}
	return username, nil
}

// checkLoginRateLimit 检查密码登录是否被限流
func checkLoginRateLimit(username string) bool {
	loginRateLimiter.Lock()
	defer loginRateLimiter.Unlock()

	if until, ok := loginRateLimiter.locked[username]; ok {
		if time.Now().Before(until) {
			return false // 仍被锁定
		}
		// 锁定过期，清除记录
		delete(loginRateLimiter.locked, username)
		delete(loginRateLimiter.attempts, username)
	}
	return true
}

// recordLoginFailure 记录一次登录失败
func recordLoginFailure(username string) {
	loginRateLimiter.Lock()
	defer loginRateLimiter.Unlock()

	loginRateLimiter.attempts[username]++
	if loginRateLimiter.attempts[username] >= config.Cfg.Limit {
		loginRateLimiter.locked[username] = time.Now().Add(config.Cfg.LimitTime)
		delete(loginRateLimiter.attempts, username)
	}
}

// resetLoginRateLimit 登录成功后重置限流
func resetLoginRateLimit(username string) {
	loginRateLimiter.Lock()
	defer loginRateLimiter.Unlock()
	delete(loginRateLimiter.attempts, username)
	delete(loginRateLimiter.locked, username)
}

// LoginWithPassword 密码登录（含限流），成功返回 JWT
func LoginWithPassword(username, password string) (string, error) {
	if !checkLoginRateLimit(username) {
		return "", errors.New("account temporarily locked due to too many login attempts")
	}

	user, err := database.GetUser(username)
	if err != nil {
		return "", ErrInvalidCredentials
	}

	if !CheckPassword(password, user.PasswordHash) {
		recordLoginFailure(username)
		return "", ErrInvalidCredentials
	}

	resetLoginRateLimit(username)
	return GenerateJWT(username)
}

// ValidateTOTP 验证 TOTP，增加防重放和限流逻辑
func ValidateTOTP(username, otp string) bool {
	user, err := database.GetUser(username)
	if err != nil {
		return false
	}

	// 1. 限流检查
	if time.Now().Before(user.LockedUntil) {
		return false
	}

	// 2. TOTP 验证
	valid := totp.Validate(otp, user.TotpSecret)

	if !valid {
		user.RetryCount++
		if user.RetryCount >= config.Cfg.Limit {
			user.LockedUntil = time.Now().Add(config.Cfg.LimitTime)
			user.RetryCount = 0
		}
		database.DB.Save(user)
		return false
	}

	// 3. 防重放检查
	now := time.Now().Unix() / 30
	if user.LastOtp == otp && user.LastOtpStep == now {
		return false
	}

	// 验证成功，重置状态
	user.RetryCount = 0
	user.LockedUntil = time.Time{}
	user.LastOtp = otp
	user.LastOtpStep = now
	database.DB.Save(user)
	return true
}

func DeleteOTPAndReset(username string) {
	database.DB.Model(&database.User{}).Where("username = ?", username).Updates(map[string]interface{}{
		"totp_secret":   "",
		"last_otp":      "",
		"last_otp_step": 0,
	})
	database.DB.Where("username = ?", username).Delete(&database.Device{})
	database.DB.Where("username = ?", username).Delete(&database.UserSession{})
}

// HashMQTTPassword 对 MQTT 密码做 SHA-256 哈希（非可逆，防止数据库泄露导致凭证泄漏）
func HashMQTTPassword(password string) string {
	hash := sha256.Sum256([]byte(password))
	return hex.EncodeToString(hash[:])
}

// ValidateMQTTCredentials 校验 MQTT 连接凭证（密码哈希比对）
// 根据 clientID 前缀决定查哪张表，避免不必要的数据库查询和 GORM 日志。
//   - device_ / client- → Device 表（ESP32）
//   - app_             → UserSession 表（手机 App）
//   - 其他             → 依次尝试两张表（兼容旧版/未知前缀）
//
// 对于 app_ 前缀，自动剥离 _ping 后缀以支持独立的 Ping MQTT 客户端。
// ping 客户端使用 app_{xxx}_ping 作为 clientID，共享同一份凭证。
func ValidateMQTTCredentials(clientID, password string) bool {
	passHash := HashMQTTPassword(password)

	switch {
	case strings.HasPrefix(clientID, "app_"):
		// 手机 App 端：自动剥离 _ping 后缀（独立 Ping 客户端）
		lookupID := strings.TrimSuffix(clientID, "_ping")
		session, err := database.GetUserSessionByClientID(lookupID)
		return err == nil && session.MqttPass == passHash

	case strings.HasPrefix(clientID, "device_"), strings.HasPrefix(clientID, "client-"):
		// ESP32 设备 + 旧版 client- 前缀兼容
		device, err := database.GetDeviceByClientID(clientID)
		return err == nil && device.MqttPass == passHash

	default:
		// 未知前缀，依次尝试两张表
		device, err := database.GetDeviceByClientID(clientID)
		if err == nil && device.MqttPass == passHash {
			return true
		}
		session, err := database.GetUserSessionByClientID(clientID)
		return err == nil && session.MqttPass == passHash
	}
}
