# 项目分析文档

本文档以"能跑起来 + 能对接"为目标，基于当前代码现状总结架构、接口契约、认证逻辑、配置参数与数据模型。

## 1. 项目概览

- Go Module：`a-little-car-server`
- 启动后提供：
    - HTTP API（Gin，默认 `127.0.0.1:8080`）
    - MQTT Broker（Mochi MQTT，默认 `:1883`）
- 存储：SQLite 文件（默认 `car_control.db`）
- 认证体系：
    - **密码登录** → 签发 JWT（HS256，有效期可配置，默认 24h）
    - **TOTP 配对** → 生成动态 MQTT 凭证（含限流与防重放），供 ESP32 设备连接（`device_` 前缀）
    - **JWT 保护接口** → 为已登录 App 端签发动态 MQTT 凭证（`app_` 前缀），同账号多设备同时在线
    - **MQTT 连接** → 校验 client_id + password，同时支持 Device 表（ESP32）和 UserSession 表（手机 App）（服务端存 SHA-256 哈希，连接时做哈希比对）

## 2. 目录结构与职责

```
go.mod
cmd/
    server/
        main.go            # CLI + 启动编排（cobra）
internal/
    api/
        handler.go         # Gin 路由、JWT 中间件、Login/Pair/MQTT Credential Handler
        ws.go              # /ws WebSocket 端点（JWT 子协议 + ?devices= 过滤 + 实时推送）
    auth/
        auth.go            # bcrypt + TOTP + JWT + 密码登录限流 + MQTT 凭证校验（Device + UserSession）
    config/
        config.go          # 全局配置结构体（由 CLI flags 注入）
    database/
        sqlite.go          # GORM + SQLite 初始化与模型（User / Device / UserSession）
    mqtt/
        broker.go          # Mochi MQTT broker + AuthHook 认证 + ACL + WS 推送枢纽（Hub）
    web/
        embed.go           # //go:embed 嵌入式前端（static/ 由构建脚本从 webscreen/dist 拷贝）
        static/            # 前端静态文件（占位 index.html，构建时被 dist 覆盖）
scripts/
    build-web.sh           # 单文件部署构建：构建 webscreen → 拷贝 dist → go build
```

## 3. 运行与调试

### 3.1 启动服务

```bash
# 默认参数启动
go run ./cmd/server

# 自定义参数启动
go run ./cmd/server \
    --listen 127.0.0.1 \
  --http-port :8080 \
  --mqtt-port :1883 \
  --db ./data/car_control.db \
  --jwt-secret "my-secret-key-123" \
  --jwt-expiration 48h \
  --limit 5 \
  --limit-time 10m \
  --debug

# 监听所有网卡（对外提供服务；默认不启用）
go run ./cmd/server --listen 0.0.0.0

# Nginx/前置代理场景示例：只信任指定代理，并从指定 Header 取真实 IP
go run ./cmd/server \
    --trusted-proxies 127.0.0.1/32 \
    --proxy-header X-Real-IP
```

### 3.2 完整 CLI 参数列表

| 参数                   | 默认值                     | 说明                                                                 |
| -------------------- | ----------------------- | ------------------------------------------------------------------ |
| `--listen`           | `127.0.0.1`             | HTTP 监听地址（默认仅本机；用 `0.0.0.0` 监听所有网卡）                                |
| `--http-port`        | `:8080`                 | HTTP API 监听端口（形如 `:8080`）                                          |
| `--mqtt-port`        | `:1883`                 | MQTT Broker 监听地址                                                   |
| `--mqtt-broker-addr` | `mqtt://localhost:1883` | 返回给客户端的 MQTT Broker 完整地址（部署时需改为实际地址，如 `mqtt://192.168.1.100:1883`） |
| `--db`               | `car_control.db`        | SQLite 数据库文件路径                                                     |
| `--debug`            | `false`                 | 开启 debug 级别日志                                                      |
| `--limit`            | `3`                     | 密码登录 & TOTP 失败重试上限                                                 |
| `--limit-time`       | `5m`                    | 达到上限后的锁定持续时长                                                       |
| `--jwt-secret`       | 自动生成 32B                | JWT 签名密钥                                                           |
| `--jwt-expiration`   | `24h`                   | JWT 有效时长（如 `30m`、`7d`）                                             |
| `--proxy-header`     | `X-Real-IP`             | 前置代理传递真实 IP 的 Header 名称（传空字符串可关闭）                                  |
| `--trusted-proxies`  | 空                       | 可信代理 IP/CIDR 列表（逗号分隔）；非空时才会启用代理 IP 解析                              |
| `--serve-web`        | `false`                 | 是否托管嵌入式前端 UI（与 API 同一端口，`/`）；需先用 scripts/build-web.sh 构建含前端的单文件二进制 |

> 说明：当 `--jwt-secret` 为空时，服务启动会生成 32 字节随机值并以 hex 字符串形式写入配置；重启会改变密钥，从而使旧 token 失效。

> 说明：当 `--db` 路径包含中文/日文/韩文字（CJK）时，服务会拒绝启动（用于规避部分系统/环境下 SQLite 对非 ASCII 路径的兼容性问题）。

### 3.3 CLI 管理命令

```bash
# 插入用户并生成 TOTP secret
go run ./cmd/server insert-u -U <username> -p <password>
# 输出包含：TOTP Key（secret）与扫码 URL

# 删除用户的 TOTP 记录并清理设备绑定
go run ./cmd/server delete-otp -U <username>
```

## 4. 配置模型（internal/config）

全局变量 `config.Cfg` 由 `cobra` CLI flags 在 `init()` 中绑定：

```go
type Config struct {
    // 密码/TOTP 限流
    Limit     int           // 失败重试上限
    LimitTime time.Duration // 锁定持续时长

    // 日志
    Debug bool

    // JWT
    JwtSecret     string        // 签名密钥
    JwtExpiration time.Duration // 有效时长

    // 端口
    HttpPort string
    MqttPort string

    // MQTT Broker 客户端连接地址
    MqttBrokerAddr string

    // 存储
    DbPath string

    // 网络
    BindAddr       string
    ProxyHeader    string
    TrustedProxies []string
}
```

## 5. HTTP API（internal/api）

基于 Gin `gin.New()` 创建引擎（仅 Recovery 中间件），强制 `ReleaseMode`。代理相关行为：

- 当同时满足 `--proxy-header != ""` 且 `--trusted-proxies` 非空时：
    - 调用 `SetTrustedProxies(trustedProxies)`
    - 设置 `RemoteIPHeaders = []string{proxyHeader}` 并开启 `ForwardedByClientIP`
- 否则：调用 `SetTrustedProxies(nil)`（不信任任何代理，避免误用 `X-Forwarded-For` 等头导致 IP 欺骗）

路由组为 `/api`：

### 5.1 POST /api/login — 密码登录获取 JWT

- **用途**：App 端密码登录，返回 JWT token。
- **请求**：

```json
{
    "username": "alice",
    "password": "p@ssword123"
}
```

- **成功响应（200）**：

```json
{
    "message": "login ok",
    "token": "eyJhbGciOiJIUzI1NiIs...",
    "mqtt_broker": "mqtt://localhost:1883"
}
```

- **失败响应**：
    - 400：缺少 username 或 password
    - 401：凭证错误或账户被限流锁定

> **安全**：失败时统一返回 `"invalid credentials"`，不区分用户不存在和密码错误，防止用户名枚举。

### 5.2 POST /api/pair — TOTP 配对生成 MQTT 凭证（ESP32 设备）

- 用途：通过 TOTP 校验后生成一组“动态 MQTT 凭证”（client_id + password），供 ESP32 设备连接 MQTT。
- 请求 JSON：

```json
{
    "username": "alice",
    "otp": "123456",
    "ble_mac": "AA:BB:CC:DD:EE:FF"
}
```

- 成功响应（200）：

```json
{
    "status": "paired",
    "mqtt_client_id": "device_<16hex>",
    "mqtt_password": "<32hex>",
    "mqtt_broker": "mqtt://localhost:1883"
}
```

- 失败响应：
    - 400：缺少 username/otp/ble_mac 或 JSON 不合法
    - 403：OTP 错误或被锁定
    - 500：设备配对信息写入数据库失败

> 注意：`mqtt_client_id` 使用 `device_` 前缀，与 App 端 `app_` 前缀保证全局唯一。旧版 `client-` 前缀的设备仍受 MQTT 认证支持（向后兼容）。

### 5.3 POST /api/mqtt/credential — JWT 保护下发 App MQTT 凭证

- **用途**：供已通过 JWT 登录的安卓/App 端获取动态 MQTT 凭证，支持同账号多设备同时在线。
- **认证**：需在 HTTP Header 中携带 `Authorization: Bearer <JWT_token>`（由 `/api/login` 获取）。
- **请求**：Body 可为空（无需额外参数）。

- **成功响应（200）**：

```json
{
    "mqtt_client_id": "app_<16hex>",
    "mqtt_password": "<32hex>",
    "mqtt_broker": "mqtt://localhost:1883"
}
```

- **失败响应**：
    - 401：缺少或无效的 JWT token
    - 500：MQTT 凭证生成失败（数据库写入错误）

> **安全**：凭证明文密码仅在本次响应中返回一次，之后无法找回。服务端仅存储 SHA-256 哈希。同账号可多次调用此接口以获得多个 `app_` client_id，实现多设备同时在线。

> **重配对支持**：若同一 `ble_mac` 已存在，`/api/pair` 会更新其 MQTT 凭证（而非报错），适用于设备重置后重新配对场景。

### 5.4 GET /api/devices — JWT 保护查询已配对设备列表

- **用途**：供已登录的 App 端查询当前账号下绑定了哪些 ESP32 设备（含 `ble_mac` 和对应的 `mqtt_client_id`），以便后续通过 MQTT 向指定设备发送控制指令。
- **认证**：需在 HTTP Header 中携带 `Authorization: Bearer <JWT_token>`。
- **请求**：无请求体（GET 请求）。

- **成功响应（200）**：

```json
{
    "devices": [
        {
            "ble_mac": "AA:BB:CC:DD:EE:FF",
            "mqtt_client_id": "device_a1b2c3d4e5f6a7b8"
        }
    ]
}
```

- **失败响应**：
    - 401：缺少或无效的 JWT token
    - 500：数据库查询失败

> 若账户下无已配对设备，返回空数组 `{"devices": []}`。

### 5.5 GET /api/devices/:ble_mac/status — JWT 保护查询设备在线状态

- **用途**：供已登录的 App 端查询指定 BLE MAC 设备当前是否在线（通过 MQTT Broker 检查客户端连接状态）。
- **认证**：需在 HTTP Header 中携带 `Authorization: Bearer <JWT_token>`。
- **请求**：无请求体（GET 请求），`ble_mac` 为路径参数。

- **成功响应（200）**：

```json
{
    "ble_mac": "AA:BB:CC:DD:EE:FF",
    "mqtt_client_id": "device_a1b2c3d4e5f6a7b8",
    "online": true
}
```

- **失败响应**：
    - 401：缺少或无效的 JWT token
    - 404：设备未找到（未配对）

> 通过 `mqtt.Server.Clients.Get(clientID)` 检查设备是否与 MQTT Broker 保持连接，`online` 为 `true` 表示设备在线。

### 5.6 WS /ws — 实时状态/传感器推送（JWT 经子协议）

- **用途**：浏览器/前端通过 WebSocket 实时接收名下设备的 `esp32/{mac}/status` 与 `esp32/{mac}/sensors` 消息。
- **认证**：JWT 经 `Sec-WebSocket-Protocol` 子协议传递（取首个非空子协议），服务端用 `auth.ValidateJWT` 校验后回显同一子协议；缺失或无效返回 401。
- **参数**：`?devices=mac1,mac2`（逗号分隔 BLE MAC）过滤只接收指定设备；缺省推送用户名下全部设备（仍受设备归属校验）。
- **消息格式（JSON 文本帧）**：

```json
{"type":"status|sensors","mac":"AA:BB:CC:DD:EE:FF","data":{...}}
```

- **实现**：连接建立后订阅 `mqtt.Hub`（broker 将 `esp32/+/status` 与 `esp32/+/sensors` 推入枢纽），按「用户设备集合 + `?devices=` 过滤」筛选后转发；单 goroutine 读、主循环写，断开即退出。

## 6. 认证与安全逻辑（internal/auth）

### 6.1 密码

- `HashPassword` 使用 bcrypt cost=14。
- `CheckPassword` 对 hash 做 compare。

密码登录限流实现要点：

- 采用进程内内存 map 记录 `attempts/locked`（按 username 维度）。
- 达到 `config.Cfg.Limit` 后锁定 `config.Cfg.LimitTime`；服务重启后限流状态会丢失。

### 6.2 TOTP 校验（ValidateTOTP）

流程要点：

1. 读取用户（`database.GetUser`）。
2. 锁定检查：若当前时间早于 `LockedUntil`，直接拒绝。
3. 校验 OTP（`totp.Validate`）：
     - 失败：递增 `RetryCount`；若达到 `config.Cfg.Limit` 则锁定 `LimitTime` 并清零计数。
4. 防重放：按 30s 时间步长计算 `now := Unix()/30`，若同一步长重复使用同一 OTP，则拒绝。
5. 成功：重置重试/锁定状态，并记录 `LastOtp`、`LastOtpStep`。

> TOTP 的限流状态（`RetryCount`/`LockedUntil`）通过 GORM 持久化到数据库，服务重启后不会丢失，与密码登录限流（进程内内存）不同。

## 7. 数据库与数据模型（internal/database）

数据库初始化：

- 打开 SQLite：`car_control.db`
- 自动迁移：`User`、`Device`、`UserSession`

路径限制：

- 若数据库路径包含 CJK 字符（中文/日文/韩文），初始化阶段会直接拒绝启动。

### 7.1 User 表

字段含义：

- `Username`（主键）
- `PasswordHash`
- `TotpSecret`
- `RetryCount` / `LockedUntil`
- `LastOtp` / `LastOtpStep`（防重放）

### 7.2 Device 表（ESP32 设备凭证）

- `BleMac`（主键）：小车蓝牙 MAC（配对请求通过 `ble_mac` 传入）。
- `Username`：绑定用户。
- `MqttClientID`：动态生成（`device_` 前缀），唯一索引保证全局唯一。
- `MqttPass`：**存储的是 MQTT 密码的 SHA-256 哈希**（明文只在 `/api/pair` 响应中返回给客户端一次）。

补充：`delete-otp` 命令会清空用户的 `totp_secret/last_otp/last_otp_step`，并删除该用户绑定的所有 `Device` 和 `UserSession` 记录。

### 7.3 UserSession 表（App 端 MQTT 凭证，新增）

- `ID`（自增主键）：
- `Username`：所属用户。
- `MqttClientID`：动态生成（`app_` 前缀），唯一索引保证全局唯一。
- `MqttPass`：MQTT 密码的 SHA-256 哈希。
- `CreatedAt`：创建时间。

> 一个用户可以同时拥有多个 `UserSession` 记录（多设备同时在线）。App 端也可以主动删除旧会话（通过调用清理接口，当前暂未实现，需在业务层补充）。

## 8. MQTT Broker（internal/mqtt）

- 使用 `github.com/mochi-mqtt/server/v2` 创建 broker，并通过 TCP listener 监听 `--mqtt-port`（默认 `:1883`）。
- 内联客户端（`InlineClient: true`）用于在 Go 代码内直接发布消息。
- Hook：注册 `AuthHook`（提供认证 + ACL）：
    - `OnConnectAuthenticate`：从 CONNECT 报文读取 `client_id` 与 `password`，调用 `auth.ValidateMQTTCredentials` 做校验；失败会拒绝连接。
    - `OnConnect`：对 TCP 连接启用 `TCP_NODELAY`（禁用 Nagle 算法，降低 LAN 场景小包延迟），并记录连接日志。
    - `OnDisconnect`：记录断开日志。
    - `OnACLCheck`：按客户端前缀和主题模式精细化控制发布/订阅权限（见下方 ACL 表）。

### 8.1 内置主题订阅（服务器自动处理）

服务启动时注册以下主题，实现自动消息中继：

| 订阅主题 | 用途 | 行为 |
|---------|------|------|
| `pong/#` | Ping/Pong 回显 | 收到 `pong/{clientID}` 消息后，将其 payload 原样发布到 `ping/{clientID}`，用于 RTT 测量与心跳确认 |
| `esp32/+/cmd` | 指令中继（Android → ESP32） | 仅 `app_` 前缀客户端可发布。将 `{"action":"forward","speed":50}` 转换为 `{"cmd":"forward","params":{"speed":50}}` 后转发给 ESP32（过滤掉 `action`/`duration_ms`/`ts` 字段） |
| `esp32/+/resp` | 响应中继（ESP32 → Android） | 仅 `device_` 前缀客户端可发布。将 ESP32 的响应转换为统一状态格式 `{"speed":0,"battery":80,"fault_code":0,"channel":"mqtt","ts":...}` 后发布到 `esp32/{mac}/status` |
| `esp32/+/sensors` | 传感器上行（ESP32 → Web） | 仅 `device_` 前缀客户端可发布。ESP32 上报传感器数据，服务器订阅后与 `esp32/+/status` 一并推入 `mqtt.Hub`，由 `/ws` 端点分发给浏览器 |

> 注：`esp32/+/status` 与 `esp32/+/sensors` 两个主题在服务端被订阅并推送到 `mqtt.Hub`（WS 推送枢纽），供 WebSocket `/ws` 端点实时转发。

### 8.2 ACL 权限规则

`OnACLCheck` 实现精细化访问控制，不再为宽松模式：

| 客户端前缀 | 操作 | 允许的主题模式 | 说明 |
|-----------|------|--------------|------|
| `app_`（Android） | 发布（write） | `*/cmd`（以 `/cmd` 结尾） | App 发送控制指令 |
| `app_`（Android） | 发布（write） | `pong/*`（以 `pong/` 开头） | App 回复 Ping 心跳 |
| `app_`（Android） | 订阅（read） | `*/status`（以 `/status` 结尾） | App 接收设备状态 |
| `app_`（Android） | 订阅（read） | `ping/*`（以 `ping/` 开头） | App 接收 Ping 回显 |
| `device_`（ESP32） | 发布（write） | `*/resp`（以 `/resp` 结尾） | 设备上报指令响应 |
| `device_`（ESP32） | 发布（write） | `*/pong`（以 `/pong` 结尾） | 设备上报 Ping 延迟测试响应 |
| `device_`（ESP32） | 发布（write） | `*/sensors`（以 `/sensors` 结尾） | 设备上报传感器数据 |
| `device_`（ESP32） | 订阅（read） | `*/cmd`（以 `/cmd` 结尾） | 设备接收控制指令 |
| `__mochi__`（服务端内联） | 全部放行 | 任意 | 服务端内联客户端 |

### 8.3 认证要点

- broker 侧不依赖 MQTT `username` 字段；只校验 `client_id + password`。
- 服务端落库保存的是 `password` 的 SHA-256 哈希；连接时对客户端提交的明文做同样哈希再比对。
- `auth.ValidateMQTTCredentials` 同时查询两张表，按前缀分流避免不必要的查询：
    1. **Device 表**：校验 `device_`（及旧版 `client-`）前缀的 ESP32 设备。
    2. **UserSession 表**：校验 `app_` 前缀的手机/App 端。
       - 自动剥离 `_ping` 后缀：`app_{xxx}_ping` 共享 `app_{xxx}` 的凭证，用于独立的 Ping MQTT 客户端。
    - 两张表的 `MqttClientID` 均有唯一索引，保证全局唯一。
    - 未知前缀依次尝试两张表（兼容旧版/未定义前缀）。

## 9. 端到端流程（现有 + 新增）

### 9.1 ESP32 设备配对与 MQTT 连接（现有）

```mermaid
sequenceDiagram
    participant CLI as CLI/Server
    participant DB as SQLite(GORM)
    participant HTTP as Gin :8080
    participant MQTT as Mochi MQTT :1883
    participant ESP as ESP32 Device

    CLI->>DB: InitDB + AutoMigrate
    CLI->>MQTT: InitBroker (AuthHook)
    CLI->>HTTP: StartHTTPServer

    ESP->>HTTP: POST /api/pair {username, otp, ble_mac}
    HTTP->>DB: GetUser
    HTTP->>HTTP: ValidateTOTP (限流/防重放)
    HTTP-->>ESP: 返回 mqtt_client_id (device_) / mqtt_password
    ESP->>MQTT: CONNECT (device_<id> + password)
    MQTT->>DB: GetDeviceByClientID
    MQTT->>MQTT: 校验 password 哈希（SHA-256）
```

### 9.2 App 端 JWT 登录与 MQTT 凭证获取（新增）

```mermaid
sequenceDiagram
    participant CLI as CLI/Server
    participant DB as SQLite(GORM)
    participant HTTP as Gin :8080
    participant MQTT as Mochi MQTT :1883
    participant App as Android/App

    CLI->>DB: InitDB + AutoMigrate
    CLI->>MQTT: InitBroker (AuthHook)
    CLI->>HTTP: StartHTTPServer

    App->>HTTP: POST /api/login {username, password}
    HTTP-->>App: 返回 JWT token + mqtt_broker

    App->>HTTP: POST /api/mqtt/credential (Authorization: Bearer <JWT>)
    HTTP->>HTTP: JWT 中间件校验
    HTTP->>DB: SaveUserSession (app_<id>, 哈希)
    HTTP-->>App: 返回 mqtt_client_id (app_) / mqtt_password

    App->>MQTT: CONNECT (app_<id> + password)
    MQTT->>DB: GetUserSessionByClientID
    MQTT->>MQTT: 校验 password 哈希（SHA-256）
```

> 注意：App 端每次调用 `/api/mqtt/credential` 都会生成一个新的 `UserSession` 记录。同一用户在不同设备上可分别调用此接口，各自持有不同的 `app_<id>`，实现多设备同时在线互不干扰。

## 10. 已知缺口与改进建议（按优先级）

1. 密码登录限流为进程内内存实现：
    - 服务重启会丢失锁定状态；多实例部署时无法共享限流数据。

2. MQTT ACL 已实现精细化控制：
    - 当前按 `client_id` 前缀（`device_` / `app_`）和主题模式做了发布/订阅权限划分，覆盖了指令下发、状态上报、Ping/Pong 等核心场景。后续可根据业务需求扩展更多主题模式。

3. UserSession 无过期清理机制：
    - `UserSession` 表会持续增长（每调用一次 `/api/mqtt/credential` 新增一行）。建议在业务层补充以下任一策略：
        - **App 端主动注销**：新增 `/api/mqtt/session/delete` 接口，App 在登出时携带 `client_id` 调用。
        - **服务端定时清理**：新增后台 goroutine，定期删除超过 `--session-ttl` 的 `UserSession` 记录。
        - **数量上限**：限制每个用户最大活跃会话数，超出时淘汰最旧的。

4. ~`delete-otp` 命令未清理 UserSession~（已修复）
    - 当前 `delete-otp` 已同步清理该用户的所有 `Device` 和 `UserSession` 记录，无需额外操作。

---

文档基于当前源码状态整理，持续更新中