# 项目分析文档

## 一、项目概述

**a-little-car-control** 是一款基于 Android 平台的小车遥控控制应用，采用 **Jetpack Compose + Material 3** 构建纯声明式 UI。应用提供了仪表盘首页、遥控控制界面、设置页面、UI 色彩调整界面等多个界面，支持通过 **蓝牙 BLE** 和 **MQTT** 两种通信通道与硬件小车交互，并集成了调试模式、API 配置、生物识别保护等功能。

项目采用 **MVVM + UseCase + Repository 分层架构**，通过 Hilt 依赖注入串联各层，willdo 模块作为完整的数据源层（DataSource）接入，已整合真实通信与存储能力。

| 维度 | 说明 |
|------|------|
| 应用类型 | 硬件遥控控制应用 |
| 目标平台 | Android 16（API 36 + Extension 1） |
| UI 框架 | Jetpack Compose + Material 3 |
| 架构模式 | MVVM（ViewModel + UseCase + Repository + DataSource） |
| 依赖注入 | Hilt（Dagger Hilt） |
| 通信方式 | BLE（低功耗蓝牙）+ MQTT（消息队列遥测传输） |
| 数据持久化 | DataStore Preferences + Room（本地数据库）+ EncryptedSharedPreferences |
| 当前阶段 | 全功能开发阶段 |

---

## 二、项目配置与技术栈

### 2.1 构建配置

| 配置项 | 值 |
|--------|-----|
| 根项目名称 | `a-little-car-control` |
| 模块结构 | 单模块（`:app`） |
| AGP 版本 | `9.2.1` |
| Kotlin 版本 | `2.2.10` |
| Compose BOM | `2025.12.00` |
| compileSdk | `36`（Extension 1） |
| targetSdk | `36` |
| minSdk | `32`（Android 12L / API 32） |
| buildToolsVersion | `37.0.0` |
| Java 兼容性 | Java 11 |

### 2.2 核心依赖库

| 依赖库 | 版本 | 用途 |
|--------|------|------|
| Jetpack Compose BOM | `2025.12.00` | Compose 统一物料版本管理 |
| Compose Material 3 | BOM 管理 | Material Design 3 UI 组件 |
| Material3 Adaptive Navigation Suite | BOM 管理 | 自适应底部导航框架 |
| Compose UI | BOM 管理 | Compose 核心 UI 框架 |
| Compose UI Graphics | BOM 管理 | Canvas 绘制（摇杆控件依赖） |
| Activity Compose | `1.8.0` | Activity 与 Compose 集成 |
| Core KTX | `1.10.1` | Kotlin 扩展核心库 |
| Lifecycle Runtime KTX | `2.6.1` | 生命周期感知协程支持 |
| Lifecycle ViewModel KTX | `2.6.1` | ViewModel 核心库 |
| Lifecycle ViewModel Compose | `2.6.1` | ViewModel Compose 集成 |
| Hilt Navigation Compose | `1.2.0` | Hilt + Navigation Compose 集成 |
| Hilt Android | `2.59.2` | Hilt 依赖注入框架 |
| Hilt Compiler (KSP) | `2.59.2` | Hilt KSP 注解处理器 |
| DataStore Preferences | `1.1.1` | 异步 Key-Value 存储 |
| Room Runtime | `2.8.4` | 本地关系数据库 |
| Room KTX | `2.8.4` | Room Kotlin 协程扩展 |
| Room Compiler (KSP) | `2.8.4` | Room KSP 注解处理器 |
| Retrofit | `2.11.0` | HTTP 网络请求框架 |
| Retrofit Moshi Converter | `2.11.0` | Retrofit Moshi JSON 转换器 |
| OkHttp | `4.12.0` | HTTP 网络客户端 |
| OkHttp Logging Interceptor | `4.12.0` | HTTP 请求日志拦截器 |
| Moshi | `1.15.1` | JSON 解析库 |
| Moshi Kotlin | `1.15.1` | Moshi Kotlin 反射适配器 |
| Paho MQTT Client | `1.2.5` | MQTT 客户端核心库 |
| Paho Android Service | `1.1.1` | MQTT Android 后台服务 |
| kotlinx-coroutines-android | `1.9.0` | Android 协程调度器 |
| Security-Crypto | `1.1.0` | EncryptedSharedPreferences 安全存储 |
| Gson | `2.11.0` | JSON 序列化/反序列化 |
| Timber | `5.0.1` | 日志记录框架 |
| JUnit | `4.13.2` | 单元测试框架 |
| Compose UI Test | BOM 管理 | Compose UI 测试 |
| Espresso Core | `3.5.1` | 仪器化界面测试 |

### 2.3 插件配置

**根项目**（`build.gradle.kts`）：

```kotlin
plugins {
    id("com.android.application") version "9.2.1" apply false
    id("org.jetbrains.kotlin.android") version "2.2.10" apply false
    id("org.jetbrains.kotlin.plugin.compose") version "2.2.10" apply false
    id("com.google.dagger.hilt.android") version "2.59.2" apply false
    id("com.google.devtools.ksp") version "2.2.10-2.0.2" apply false
}
```

**App 模块**（`app/build.gradle.kts`）：

```kotlin
plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.plugin.compose")
    id("com.google.dagger.hilt.android")
    id("com.google.devtools.ksp")
}
```

> **注意**：Kotlin Android 插件通过 `kotlin.plugin.compose` 间接激活，Hilt 和 KSP 插件提供依赖注入与注解处理能力。

### 2.5 仓库镜像配置

| 仓库 | 地址 |
|------|------|
| 本地 Maven | `${rootDir}/gradle/local-m2` |
| 腾讯云镜像 | `https://mirrors.cloud.tencent.com/nexus/repository/maven-public/` |
| 华为云镜像 | `https://repo.huaweicloud.com/repository/maven/` |
| Google | `https://dl.google.com/dl/android/maven2/` |
| Maven Central | 标准仓库 |
| Gradle Plugin Portal | 标准仓库 |

---

## 三、项目结构

```
a-little-car-control/
├── build.gradle.kts                        # 根构建脚本
├── settings.gradle.kts                     # 仓库 & 模块配置
├── gradle.properties                       # Gradle 守护进程 & AndroidX 配置
├── local.properties                        # SDK 本地路径
├── gradlew / gradlew.bat                   # Gradle Wrapper
├── gradle/
│   ├── libs.versions.toml                  # 版本目录
│   ├── local-m2/                           # 本地 Maven 缓存
│   └── wrapper/
│       └── gradle-wrapper.properties
├── app/
│   ├── build.gradle.kts                    # 模块构建脚本
│   ├── proguard-rules.pro                  # 混淆规则
│   └── src/
│       ├── main/
│       │   ├── AndroidManifest.xml         # 清单文件（已声明蓝牙/网络/生物识别权限）
│       │   ├── java/com/carcontrol/app/
│       │   │   ├── CarControlApplication.kt           # Hilt 应用入口
│       │   │   ├── MainActivity.kt                    # 应用主入口
│       │   │   ├── di/                                # ★ 应用层 DI 模块
│       │   │   │   └── DataStoreModule.kt             # DataStore 注入
│       │   │   ├── data/                              # ★ 应用层数据
│       │   │   │   ├── datastore/                     # DataStore 偏好存储
│       │   │   │   │   └── UserPreferencesStore.kt    # 用户偏好存储（颜色/配置）
│       │   │   │   └── repository/                    # 仓库
│       │   │   │       └── ColorOverridesRepository.kt
│       │   │   ├── domain/                            # ★ 领域层：UseCase
│       │   │   │   └── usecase/
│       │   │   │       ├── AuthUseCases.kt            # 登录/登出/会话查询
│       │   │   │       ├── BleScanUseCase.kt          # BLE 扫描
│       │   │   │       ├── ControlUseCase.kt          # 遥控指令
│       │   │   │       ├── DeviceUseCases.kt          # 设备管理
│       │   │   │       └── SettingsUseCase.kt         # 设置参数
│       │   │   ├── ui/
│       │   │   │   ├── viewmodel/                     # ★ 展示层：ViewModel
│       │   │   │   │   ├── HomeViewModel.kt           # 首页状态管理
│       │   │   │   │   ├── HomeMqttCoordinator.kt     # 首页 MQTT 重连协调器
│       │   │   │   │   ├── HomeDeviceCoordinator.kt   # 首页设备配网协调器
│       │   │   │   │   ├── ControlViewModel.kt        # 遥控状态管理
│       │   │   │   │   └── SettingsViewModel.kt       # 设置状态管理
│       │   │   │   ├── screens/                       # UI 屏幕层
│       │   │   │   │   ├── HomeScreen.kt              # 仪表盘首页
│       │   │   │   │   ├── ControlScreen.kt           # 遥控控制页
│       │   │   │   │   ├── SettingsScreen.kt          # 设置页
│       │   │   │   │   ├── AppInfoDialog.kt           # 应用信息弹窗
│       │   │   │   │   ├── DevicePairingWizard.kt     # 配网引导向导
│       │   │   │   │   ├── DevicePairingWizardContent.kt # 配网引导内容容器
│       │   │   │   │   ├── DeviceDetailDialog.kt      # 设备详情弹窗
│       │   │   │   │   ├── DeviceManagementPanel.kt   # 设备管理面板
│       │   │   │   │   ├── DebugModePanel.kt          # 调试日志面板
│       │   │   │   │   ├── UiColorAdjustmentScreen.kt # UI 色彩调整界面
│       │   │   │   │   ├── VoiceControlSheet.kt       # 语音控制底部面板
│       │   │   │   │   └── sec_component/             # ★ 可复用子组件库（30个组件）
│       │   │   │   ├── theme/                         # 主题与样式
│       │   │   │   │   ├── Color.kt                   # 颜色定义 + ColorOverridesState
│       │   │   │   │   ├── Theme.kt                   # 主题配置（深浅双主题）
│       │   │   │   │   └── Type.kt                    # 字体排版
│       │   │   │   └── ui_luoji/                      # 遗留业务逻辑层（逐步迁移至ViewModel）
│       │   │   │       ├── AppDialogLogic.kt
│       │   │   │       ├── ConfigValidationLogic.kt
│       │   │   │       ├── DebugModeLogic.kt
│       │   │   │       ├── DebugModeState.kt
│       │   │   │       ├── DeviceManagementLogic.kt
│       │   │   │       ├── DevicePairingLogic.kt
│       │   │   │       ├── DevicePairingWizardLogic.kt
│       │   │   │       ├── HomeScreenLogic.kt
│       │   │   │       ├── HomeScreenOperation.kt
│       │   │   │       └── JoystickSnapController.kt
│       │   │   └── willdo/                             # ★ 完整数据源层（DataSource）
│       │   │       ├── auth/                           # 认证模块
│       │   │       │   ├── BiometricHelper.kt          # 生物识别认证
│       │   │       │   ├── DynamicBaseUrlInterceptor.kt# 动态 Base URL 拦截器
│       │   │       │   ├── JwtInterceptor.kt           # JWT OkHttp 拦截器
│       │   │       │   └── TotpGenerator.kt            # TOTP 验证码生成
│       │   │       ├── ble/                            # BLE 通信模块
│       │   │       │   ├── BleManager.kt               # BLE 核心管理
│       │   │       │   └── BleCommandSender.kt         # BLE 指令发送
│       │   │       ├── mqtt/
│       │   │       │   ├── MqttManager.kt              # MQTT 连接/发布/订阅
│       │   │       │   ├── MqttReconnectManager.kt     # MQTT 自动重连管理
│       │   │       │   └── MqttHealthMonitor.kt        # MQTT 通道健康监测
│       │   │       ├── data/                           # willdo 数据子层
│       │   │       │   ├── local/
│       │   │       │   │   ├── SecureStorage.kt
│       │   │       │   │   ├── AppDatabase.kt
│       │   │       │   │   ├── ServerConfigEntity.kt
│       │   │       │   │   ├── ServerConfigDao.kt
│       │   │       │   │   └── ServerUrlProvider.kt    # 服务器 URL 构建与缓存
│       │   │       │   ├── remote/
│       │   │       │   │   └── ApiService.kt
│       │   │       │   ├── repository/
│       │   │       │   │   ├── AuthRepository.kt
│       │   │       │   │   └── DeviceRepository.kt
│       │   │       │   └── model/                      # 数据模型（8个文件，含数据类/枚举）
│       │   │       ├── debug/                          # 调试日志模块
│       │   │       │   └── DebugLogger.kt              # 调试日志采集器
│       │   │       ├── di/                             # willdo DI 模块
│       │   │       │   ├── NetworkModule.kt
│       │   │       │   ├── DatabaseModule.kt
│       │   │       │   └── StorageModule.kt
│       │   │       ├── domain/
│       │   │       │   ├── DualChannelController.kt
│       │   │       │   └── InputValidator.kt
│       │   │       ├── net/
│       │   │       │   └── MdnsResolver.kt               # .local 主机名 mDNS 解析（IP 缓存）
│       │   │       └── utils/
│       │   │           ├── NetworkMonitor.kt           # 网络状态 Flow 监测
│       │   │           └── FileLoggingTree.kt
│       │   └── res/
│       │       ├── drawable/                # 矢量图标资源
│       │       ├── mipmap-{hdpi~xxxhdpi}/   # 启动图标
│       │       ├── values/                  # strings / colors / themes
│       │       └── xml/                     # 备份规则
│       ├── test/                            # 单元测试
│       └── androidTest/                     # 仪器化测试
└── build/                                   # 构建产物
```

---

## 四、架构设计

### 4.1 整体架构

项目采用 **MVVM（Model-View-ViewModel）** 分层架构：UI 屏调用 ViewModel 收集状态，ViewModel 通过 UseCase 调用 Repository/DataSource。依赖注入由 Hilt 统一管理。

```
┌──────────────────────────────────────────────────────────────────────────┐
│                           UI Layer (Composable)                           │
│     HomeScreen · ControlScreen · SettingsScreen  (screens/)               │
│     sec_component/ (30 reusable components)                              │
└───────────────────────────┬──────────────────────────────────────────────┘
                            │ hiltViewModel()
┌───────────────────────────▼──────────────────────────────────────────────┐
│                       ViewModel Layer (ui/viewmodel/)                     │
│     HomeViewModel · ControlViewModel · SettingsViewModel                  │
│     (StateFlow, lifecycle-aware, @HiltViewModel)                         │
└───────────────────────────┬──────────────────────────────────────────────┘
                            │ invoke()
┌───────────────────────────▼──────────────────────────────────────────────┐
│                        Domain Layer (domain/usecase/)                     │
│     ControlUseCase · AuthUseCases · SettingsUseCase                       │
│     BleScanUseCase · GetDevicesUseCase · SetCurrentDeviceUseCase          │
└───────────────────────────┬──────────────────────────────────────────────┘
                            │
┌───────────────────────────▼──────────────────────────────────────────────┐
│                     Repository / DataSource Layer                         │
│                                                                          │
│  ┌──────────────────────────────────────────────────────────────────┐   │
│  │         willdo/ (完整数据源层, com.carcontrol.app.willdo)            │   │
│  │                                                                  │   │
│  │  ┌──────────┐ ┌────────────┐ ┌───────────┐ ┌────────────────┐  │   │
│  │  │ ble/     │ │ mqtt/      │ │ data/     │ │ auth/           │  │   │
│  │  │BleManager│ │MqttManager │ │local·remote│ │Biometric·JWT·TOTP│  │   │
│  │  └──────────┘ └────────────┘ │repository │ └────────────────┘  │   │
│  │                              └───────────┘                      │   │
│  │  ┌────────────────────┐ ┌─────────────────┐                    │   │
│  │  │ domain/            │ │ di/              │                    │   │
│  │  │DualChannelController│ │Network·Database·│                    │   │
│  │  └────────────────────┘ │Storage Modules   │                    │   │
│  │                          └─────────────────┘                    │   │
│  └──────────────────────────────────────────────────────────────────┘   │
│                                                                          │
│  ┌──────────────────────────────────────────────────────────────────┐   │
│  │         app 层 (com.carcontrol.app)                                │   │
│  │  data/datastore/UserPreferencesStore (DataStore 偏好存储)          │   │
│  │  di/DataStoreModule                                                │   │
│  └──────────────────────────────────────────────────────────────────┘   │
│                                                                          │
│  ┌──────────────────────────────────────────────────────────────────┐   │
│  │         ui_luoji/ (遗留Object单例，逐步迁移至ViewModel)               │   │
│  └──────────────────────────────────────────────────────────────────┘   │
└──────────────────────────────────────────────────────────────────────────┘
```

### 4.2 架构特点

| 特性 | 说明 |
|------|------|
| **单 Activity** | 仅 `MainActivity` 一个 Activity，完全通过 Composable 管理界面 |
| **MVVM 分层** | UI → ViewModel → UseCase → Repository/DataSource，职责清晰 |
| **依赖注入** | Hilt 管理所有依赖作用域（SingletonComponent / ActivityComponent） |
| **Composable 导航** | 使用 `NavigationSuiteScaffold`（Material3 Adaptive Navigation Suite）实现底部导航 |
| **页面切换动画** | `AnimatedContent` 实现 `UiColorAdjustmentScreen` 与主页面的滑动切换 |
| **状态管理** | ViewModel 通过 `StateFlow` 暴露状态，UI 层通过 `collectAsState()` 收集 |
| **导航定义** | `enum class AppDestinations` 定义三个目的地：首页、控制、设置 |
| **UI 预览** | 每个 Screen 文件均包含 `@Preview` 预览函数 |

### 4.3 导航流程

```mermaid
flowchart LR
    A[MainActivity] --> B[NavigationSuiteScaffold]
    B --> C[HomeScreen]
    B --> D[ControlScreen]
    B --> E[SettingsScreen]

    C --> C1[DevicePairingWizard]
    C --> C2[AppInfoDialog]
    C --> C3[BluetoothSearchDialog]
    C --> C4[DeviceManagementPanel]

    D --> D1[DeviceDetailDialog]
    D --> D2[VoiceControlSheet]
    D --> D3[ConfirmDialog - 紧急停止/切换通道]

    E --> E1[LoginDialog]
    E --> E2[DangerousOperationWarning]
    E --> E3[UiColorAdjustmentScreen]

    C2 --> C2a[VoiceRecognitionConfigDialog]
    C2 --> C2b[LlmConfigDialog]
    C2 --> C2c[ServerConfigDialog]
    C2 --> C2d[DebugModePanel]
```

### 4.4 状态管理

| 作用域 | 实现方式 | 示例 |
|--------|----------|------|
| ViewModel 层 | `ViewModel` + `MutableStateFlow` + `StateFlow` | `ControlViewModel.channelState`、`SettingsViewModel.isLoggedIn` |
| 页面级 UI 状态 | `remember { mutableStateOf() }` | `showBluetoothSearchDialog`、`showPairingWizard` 等 |
| 页面级（持久化） | `rememberSaveable { mutableStateOf() }` | `currentDestination`（导航选中态） |
| 全局级（UI） | Object 单例 + `State<T>` | `DebugModeState.isEnabled` |
| 全局颜色覆盖 | `ColorOverridesState` 类 + `mutableStateOf` 属性 | `CarControlTheme(colorOverrides)` 传递 |
| 全局数据 | `willdo` 层通过 Hilt 注入的单例 + `StateFlow` | `MqttManager.connectionState`、`BleManager.connectionState` |
| 持久化偏好 | DataStore + `Flow` 映射 | `UserPreferencesStore.primaryColor`、`SecureStorage.getJwtToken()` |

### 4.5 主题系统

应用支持深色/浅色双主题，并提供了运行时色彩调整功能：

- **深色调色板**：通过 `buildDarkColorScheme()` 构建，背景 `#1A1C1E`，主色 `#FF8A65`（汽车橙）
- **浅色调色板**：通过 `buildLightColorScheme()` 构建，背景 `#FFFBFE`
- **系统配色模式**：通过 `useSystemColors` 开关切换至 Material3 默认配色
- **自动深色模式**：通过 `autoDarkMode` 开关跟随系统暗色模式
- **色彩覆盖**：`ColorOverridesState` 类管理运行时颜色覆盖，用户可在 `UiColorAdjustmentScreen` 中通过 RGB 滑块实时调整

---

## 五、UI 组件详解

### 5.1 主屏幕（Screens）

注：以下为项目中的主要 Screen / 弹窗文件（位于 `app/src/main/java/com/carcontrol/app/ui/screens/`），共 11 个。

| 文件 | 行数（约） | 说明 |
|------|-----------|------|
| `HomeScreen.kt` | ~518 | 仪表盘首页：设备列表、设备管理入口、蓝牙搜索、应用信息；传递真实设备数据至 DeviceManagementPanel；蓝牙图标点击时先检查 BLUETOOTH_SCAN 运行时权限；重新配对流程改为协程（先解绑后断开 BLE） |
| `ControlScreen.kt` | ~308 | 遥控控制：通道状态、数据面板、摇杆、底部操作栏（紧急停止/语音/切换通道）；锁定竖屏防止排版错乱；BackHandler 弹窗优先拦截；摇杆指令前置校验（无设备/离线/通道切换/接收端离线提示）；进入时刷新当前设备信息 |
| `SettingsScreen.kt` | ~310 | 设置页：账户信息（收集 loginState，LaunchedEffect 监听登录成功自动关闭弹窗）、危险操作、UI 色彩调整入口、MQTT/BLE 滑块配置 |
| `AppInfoDialog.kt` | ~339 | 应用信息弹窗：应用信息卡片 + 语音/大模型/服务器配置入口 + Debug/生物识别开关 |
| `UiColorAdjustmentScreen.kt` | ~378 | UI 色彩调整：主色/次要色/强调色 RGB 调节 + 深色背景色调节 + 实时预览；BackHandler 支持系统返回键 |
| `VoiceControlSheet.kt` | ~331 | 语音控制底部面板：脉冲动画麦克风 + 语音文本显示 + 识别结果回调（`onTextResult` 供大模型处理） |
| `DeviceManagementPanel.kt` | ~308 | 设备管理：通过参数接收真实已绑定设备列表，无设备时显示 "--" 占位符；长按操作菜单仅对真实设备可用；解绑/重置网络 |
| `DevicePairingWizard.kt` | ~328 | 四步配网向导：WiFi 输入 → 服务器地址 → 账户验证/TOTP/MQTT 服务器配置 → MQTT 连接；最新一次压缩验证中已拆出 `DevicePairingWizardContent.kt` / `DevicePairingWizardLogic.kt` |
| `DevicePairingWizardContent.kt` | ~188 | 配网向导内容容器：负责四步 UI 渲染与步骤切换 |
| `DevicePairingWizardLogic.kt` | 完整 | 配网向导动作/副作用逻辑：Wi-Fi、服务器、登录、TOTP、MQTT 连接 |
| `DeviceDetailDialog.kt` | ~148 | 设备详情：IP/连接时间/在线状态/延迟/BLE 地址 |
| `DebugModePanel.kt` | ~283 | 调试日志面板：过滤芯片 + 日志列表 + 实时刷新/暂停/导出/清空 |

### 5.2 可复用子组件库（`sec_component/`）

| 组件文件 | 分类 | 复用场景 |
|---------|------|---------|
| `DialogHeader.kt` | 通用基础 | 所有 Dialog 的标题栏（标题 + ✕ 关闭） |
| `InfoRow.kt` | 通用基础 | Label/Value 左右布局信息行 |
| `SettingsSwitchRow.kt` | 通用基础 | Icon + Label + Switch 开关行 |
| `CommonDialogs.kt` | 通用基础 | `ConfirmDialog` / `DialogCard` / `DialogActionRow` |
| `SectionDivider.kt` | 通用基础 | 统一的分割线组件 |
| `TextFieldStyles.kt` | 通用基础 | 统一的 OutlinedTextField 颜色配置 |
| `ConfigSectionItem.kt` | 配置相关 | Icon + Title + Summary + 箭头配置条目 |
| `AppInfoSection.kt` | 配置相关 | 应用信息卡片（名称/版本号/构建号） |
| `VoiceRecognitionConfigDialog.kt` | 配置相关 | 语音识别配置弹窗（地址输入校验） |
| `LlmConfigDialog.kt` | 配置相关 | 大模型配置弹窗（API Key + 地址 + Prompt） |
| `ServerConfigDialog.kt` | 配置相关 | 服务器配置弹窗（含 mTLS 证书上传） |
| `LoginDialog.kt` | 配置相关 | 用户名/密码登录弹窗 |
| `TotpConfigDialog.kt` | 配置相关 | TOTP 配置弹窗 |
| `CompactMetric.kt` | 控件 | 紧凑数据面板 + 单行指标项（速度/电量/指令延迟等）；"终端延迟" 标签已改为 "指令延迟" |
| `JoystickControl.kt` | 控件 | Canvas 绘制摇杆 + 拖拽手势 + 回中动画 |
| `SettingsSliderCard.kt` | 控件 | 设置滑块卡片（Title + Value + Slider） |
| `DangerousOperationSection.kt` | 危险操作 | 危险操作入口 + 二级确认（删除/工厂重置） |
| `BluetoothSearchDialog.kt` | 设备 | 蓝牙设备搜索弹窗（旋转动画 + 搜索过滤） |
| `HomeDialogs.kt` | 主页弹窗 | 首页中的连接/权限/重连提示弹窗合集 |
| `ControlScreenSections.kt` | 控制页 | 通道状态行与底部操作栏复用区 |
| `PairingStepIndicator.kt` | 配网 | 配网步骤指示器 StepDot |
| `PairingStep1WifiInput.kt` | 配网 | 配网步骤1：Wi-Fi 输入 |
| `PairingStep2ServerInput.kt` | 配网 | 配网步骤2：服务器地址输入 |
| `PairingStep3Provisioning.kt` | 配网 | 配网步骤3：下发配网 |
| `PairingStep3ConnectionSections.kt` | 配网 | 步骤3/4 的账户验证、TOTP、MQTT 连接展示；同时包含 `PairingStep4MqttConnectionSection` 函数实现 |
| `ColorAdjustSection.kt` | 色彩调整 | 颜色 RGB 调节区（色点+名称+Hex + R/G/B 滑块） |
| `ColorSwatch.kt` | 色彩调整 | 彩色圆形色块 + 标签 |
| `RgbSliderRow.kt` | 色彩调整 | 单行 RGB 滑块 |
| `HomeDeviceListSection.kt` | 主页组件 | 首页设备列表子视图（设备行、长按菜单） |
| `ReconnectionStatusDialog.kt` | 连接相关 | 重连状态提示/进度弹窗 |

> 注意：`PairingStep4MqttConnectionSection` 并未以单独文件存在，其实现定义在 `PairingStep3ConnectionSections.kt` 中，`DevicePairingWizardContent.kt` 与 `DevicePairingWizard.kt` 直接引用该函数。

### 5.3 摇杆控件（JoystickControl）

应用中最复杂的自定义 UI 组件，使用 Compose `Canvas` 实现：

| 特性 | 实现方式 |
|------|----------|
| **视觉结构** | 外边框描边圆 → 同心虚线圈（25%/50%/75%）→ 十字准线 → 摇杆球（阴影+高光） |
| **拖拽检测** | `detectDragGestures` 监听触摸事件 |
| **坐标归一化** | 映射为 -1.0 ~ 1.0 范围 |
| **边界约束** | 超出圆形边界时按比例缩放到边缘 |
| **回中动画** | `Animatable.animateTo(0f)` + `Spring.DampingRatioNoBouncy` |
| **实时坐标显示** | 摇杆下方 `X: -0.32  Y: 0.67` 格式；Y 值在接近零时显示 `0.00` 而非 `-0.00` |
| **指令回调** | `onControlChange(x, y)` 回调，y 上推为正 |
| **拖拽节流** | `AtomicLong` 记录上次发送时间，间隔 ≥80ms 防 MQTT 洪水 |
| **松手回中复位** | `onDragEnd` 触发 `onControlChange(0f, 0f)`，确保松手后立即发送停止指令 |

### 5.4 最近一次配网压缩验证

最新一次重构把 `DevicePairingWizard` 的主文件进一步瘦身，并把配网向导拆成了更清晰的 UI 与逻辑层：

| 项目 | 结果 |
|------|------|
| 主向导文件 | 约 `328` 行 |
| UI 拆分 | `DevicePairingWizardContent.kt`（~188 行）承担外层容器与四步 UI 渲染 |
| 逻辑拆分 | `DevicePairingWizardLogic.kt` 承担发送配置、登录、TOTP、MQTT 连接与自动化副作用 |
| 步骤复用 | `PairingStep3ConnectionSections.kt`（包含 `PairingStep4MqttConnectionSection` 的实现）承担步骤 3/4 的复用 UI |
| 编译验证 | `./gradlew :app:compileDebugKotlin` 已通过 |
| 剩余警告 | 主要集中在其他文件，当前配网向导链路已通过编译验证 |

---

## 六、架构层详解

### 6.1 ViewModel 层（`ui/viewmodel/`）

| ViewModel | 职责 | 关键状态流 |
|-----------|------|-----------|
| `HomeViewModel` | 首页状态管理 | `devices`、`deviceNames`、`isScanning`、`scanResults`、`bleConnectionState`、`connectingAddress`、`connectedAddress`、`reconnectionState`；`startReconnection` 新增保存当前设备 MAC；`clearDeviceForRepair` 改为 `suspend` 协程（MQTT 断开前发送 logout + 阻塞自动重连 + 根据 BLE 状态分支解绑） |
| `HomeMqttCoordinator` | 首页 MQTT 重连协调器 | `reconnectionState`（ReconnectionState 状态机：BLE_CONNECTING→BLE_CONNECTED→SENDING_CTW7→CONFIGURING_MQTT→CONNECTING_MQTT→COMPLETED/FAILED）、自动重连编排（`connectMqtt`/`reconnectDevice`/`reconnectMqttOnly`）；各重连路径成功时均保存当前设备 MAC；`reconnectDeviceAndSendCtw7` 仅在 MQTT 未连接时断开（避免不必要的通道切换） |
| `HomeDeviceCoordinator` | 首页设备配网协调器 | 配网流程编排（`provisionDevice`/`sendServerUrl`/`sendAuthTotp`/`sendMqttServer`/`saveDeviceAfterProvision`）、凭据查询（`hasSavedMqttCredential`/`clearDeviceForRepair`）；`clearDeviceForRepair` 改为 `suspend`，新增通知服务端解绑 + BLE 终止配对指令（预留）+ `isBleConnected` 参数 |
| `ControlViewModel` | 遥控状态管理 | `channelState`、`carState`（速度/电量/故障码）、`mqttState`、`bleState`、`channelLabel`、`currentDeviceFlow`、`switchedToBle`、`commandLatencyMs`（MQTT 通道延迟）、`healthState`、`suspectHint`；`sendEmergencyStop()` 改为 `String?` 返回（null=已发送，非 null=阻止原因）；新增 `sendJoystickControl(x, y)` 含前置校验（无设备/离线/通道切换/接收端离线）+ 速度转向映射 |
| `SettingsViewModel` | 设置状态管理 | `loginState`（LoginUiState sealed class: Idle/Loading/Success/Error）、`isLoggedIn`、`displayName`、`mqttKeepAlive`、`bleSpeedLimit`、`isVoiceConfigured`、`isLlmConfigured` |

所有 ViewModel 及 Coordinator 均为 `@HiltViewModel`，通过构造函数注入 UseCase 或 DataSource。`HomeMqttCoordinator` 与 `HomeDeviceCoordinator` 由 `HomeViewModel` 组合使用，职责分离。

### 6.2 UseCase 层（`domain/usecase/`）

| UseCase | 依赖 | 职责 |
|---------|------|------|
| `ControlUseCase` | `DualChannelController` | 发送控制指令、停止、切换通道 |
| `AuthSessionUseCase` | `AuthRepository` | 查询登录状态/用户名 |
| `LoginUseCase` | `AuthRepository` | 执行登录 |
| `LogoutUseCase` | `AuthRepository` | 执行登出 |
| `SettingsUseCase` | `SecureStorage` | 读取/更新 MQTT/BLE/语音/大模型配置 |
| `BleScanUseCase` | `BleManager` | 启动/停止 BLE 扫描 |
| `GetDevicesUseCase` | `DeviceRepository` | 获取设备列表 |
| `SetCurrentDeviceUseCase` | `DeviceRepository` | 设置当前设备 |

### 6.3 willdo 数据源层

willdo 作为完整的数据源层（DataSource），已整合真实通信与存储：

| 模块 | 组件 | 用途 |
|------|------|------|
| `BleManager` | 单例 `@Singleton` | BLE 扫描、连接、GATT 通信、通知接收、心跳 |
| `MqttManager` | 单例 `@Singleton` | MQTT 连接、断开、消息发布/订阅、自动重连；`connect()` 在已连接时可更新 bleMac 并重新订阅（支持重连到不同设备） |
| `MqttHealthMonitor` | 单例 `@Singleton` | MQTT 通道健康监测：延迟计算（滑动窗口均值）、抖动/保底 Ping、状态机（ONLINE/SUSPECT/OFFLINE）、BLE 互斥；BLE 通道下清除 suspectHint；SUSPECT 超时探测改进：设备在线但无 Ping 回执时保持 SUSPECT 而非直接转为 OFFLINE；`resumePing` 立即发送延迟测试；服务器延迟主来源为 latency ACK/result，辅助来源为 PUBACK RTT；PING 指令 PUBACK 也触发指令延迟 fallback |
| `MqttReconnectManager` | 类（构造注入） | MQTT 自动重连管理器：监听连接状态、限制最大重试次数（默认 5 次）、重连风暴抑制 |
| `DualChannelController` | 单例 `@Singleton` | 双通道自动切换决策、控制指令路由；`sendStop()` 改为返回 `Boolean`（true 已实际发送，false 当前通道不可用） |
| `SecureStorage` | 单例 `@Singleton` | 加密 SharedPreferences（JWT/设备/配置） |
| `AppDatabase` | Room 数据库 | 本地持久化（服务器配置） |
| `ApiService` | Retrofit 接口 | HTTP API（登录/MQTT凭证/设备状态查询）；新增 `DELETE /api/devices/{bleMac}`（解除设备配对）、`DELETE /api/mqtt/credential`（删除 MQTT 会话凭证） |
| `BleCommandSender` | 单例 `@Singleton` | 带重试的 BLE 指令（配网/配对）；新增 `sendUnpair()` 终止配对指令（预留 stub，待 ESP32 固件支持后启用） |
| `BiometricHelper` | 单例 `@Singleton` | 系统级生物识别认证 |
| `JwtInterceptor` | OkHttp 拦截器 | JWT Token 自动附加 |
| `TotpGenerator` | 工具类 | TOTP 动态验证码生成 |
| `InputValidator` | 工具类 | 速度/转向参数校验 |
| `FileLoggingTree` | Timber 日志树 | 文件日志记录 |
| `ScanDeviceInfo` | 数据类 | BLE 扫描设备信息（设备名、MAC、RSSI） |
| `ReconnectionState` | 枚举+数据类 | 重连步骤状态机（BLE_CONNECTING→BLE_CONNECTED→SENDING_CTW7→CONFIGURING_MQTT→CONNECTING_MQTT→COMPLETED/FAILED） |
| `DeviceStatusResponse` | 数据类 | 服务器设备状态响应（IP/在线状态/延迟/连接时间） |

### 6.4 遗留 ui_luoji 层

`ui_luoji/` 为旧版业务逻辑层，均为 Kotlin 单例 `object`，部分功能已迁移至 ViewModel。

| 逻辑模块 | 职责 | 迁移状态 |
|---------|------|---------|
| `AppDialogLogic` | 弹窗交互（Bug/Debug/生物识别） | 待迁移 |
| `ConfigValidationLogic` | 配置验证（语音/大模型等配置输入校验，无状态纯函数） | 待迁移 |
| `DebugModeLogic` | 调试日志管理 | 待迁移 |
| `DebugModeState` | 调试状态 | 待迁移 |
| `DeviceManagementLogic` | 设备管理 | 待迁移 |
| `DevicePairingLogic` | 设备配网 | 待迁移 |
| `DevicePairingWizardLogic` | 配网向导动作/副作用逻辑（发送配置、登录、TOTP、MQTT 连接） | 待迁移 |
| `HomeScreenLogic` | 首页 UI 工具函数（BLE 设备名查找、绑定设备构建、扫描、蓝牙就绪检查） | 待迁移 |
| `HomeScreenOperation` | 首页操作编排（蓝牙就绪检查→连接分发、pending 连接分发） | 待迁移 |
| `JoystickSnapController` | 摇杆捕捉/定速巡航状态机（8 个捕捉点，纯逻辑不依赖 Compose） | 待迁移 |

> **说明**：早期版本中的 `BluetoothSearchLogic`、`ControlScreenLogic`、`SettingsLogic` 三个模块已随迁移至 `BleScanUseCase` / `ControlViewModel` / `SettingsViewModel` 而移除，当前实际存在 **10** 个遗留逻辑模块。

---

## 七、安全与权限

### 7.1 当前权限声明

`AndroidManifest.xml` 已声明以下权限：

| 权限 | 用途 |
|------|------|
| `BLUETOOTH_SCAN` | 扫描蓝牙 LE 设备 |
| `BLUETOOTH_CONNECT` | 连接蓝牙 LE 设备 |
| `ACCESS_FINE_LOCATION` | 蓝牙扫描需要位置权限 |
| `ACCESS_COARSE_LOCATION` | 蓝牙扫描备选位置权限 |
| `INTERNET` | MQTT 网络通信 |
| `ACCESS_NETWORK_STATE` | 检查网络状态 |
| `ACCESS_WIFI_STATE` | WiFi 状态检测（获取 SSID） |
| `NEARBY_WIFI_DEVICES` | Android 13+ WiFi 附近设备发现（替代位置权限） |
| `CHANGE_WIFI_STATE` | WiFi 状态变更监听 |
| `CHANGE_NETWORK_STATE` | 网络状态变更监听（网络切换时触发重连） |
| `FOREGROUND_SERVICE` | 后台蓝牙扫描服务 |
| `FOREGROUND_SERVICE_DATA_SYNC` | 后台数据同步服务（MQTT 保活） |
| `USE_BIOMETRIC` | 生物识别认证 |
| `RECORD_AUDIO` | 麦克风权限（语音控制） |

### 7.2 生物识别

`AppDialogLogic` 中集成了完整的生物识别认证流程：
- 使用 `BiometricManager` 检测设备硬件支持状态
- 使用 `BiometricPrompt` 执行认证
- 处理 5 种异常状态：无硬件、硬件不可用、未录入、安全更新、未知错误

---

## 八、UI 色彩调整系统

`UiColorAdjustmentScreen` 提供了完整的运行时色彩定制能力：

| 可调颜色 | 默认值 | 说明 |
|---------|--------|------|
| 主色（Primary） | `#FF8A65` 汽车橙 | 摇杆球、按钮主色 |
| 次要色（Secondary） | `#B0CCFF` 钢蓝 | 信号值、次要按钮 |
| 强调色（Tertiary） | `#7DDA87` 数据绿 | 数据指标、MQTT 在线 |
| 深色背景 | `#1A1C1E` | 深色模式背景色 |
| 深色表面 | `#1A1C1E` | 深色模式表面色 |
| 深色表面变体 | `#43474C` | 卡片背景色 |
| 深色轮廓 | `#54585D` | 边框描边色 |

调节方式为 R/G/B 三个滑块（0~255），所有颜色通过 `ColorOverridesState` 类实时响应。

---

## 九、可改进方向

| 问题 | 建议方案 | 当前状态 |
|------|----------|---------|
| 组件库文件不一致 | 同步 `sec_component` 文件清单并更新文档；视需要将 `PairingStep4MqttConnectionSection` 提取为独立文件以便维护与测试 | ⚠️ 建议（已同步为 30 个组件） |
| 无 ViewModel 层 | 引入 Jetpack ViewModel + StateFlow | ✅ 已完成（3个 @HiltViewModel + 2 个普通协调器类） |
| 页面间状态共享依赖单例 | 使用依赖注入（Hilt）管理作用域 | ✅ 已完成（Hilt + KSP） |
| 设置项无持久化 | 引入 DataStore Preferences 保存配置 | ✅ 已完成（`UserPreferencesStore`） |
| 蓝牙/MQTT 通信仅原型 | 集成真实 BLE API + Eclipse Paho MQTT | ✅ 已完成（`BleManager` + `MqttManager`） |
| 网络通信存根 | 接入 Retrofit + OkHttp + Moshi | ✅ 已完成 |
| 数据模型序列化 | 引入 Gson + Moshi 双 JSON 库 | ✅ 已完成 |
| 本地数据库 | 集成 Room | ✅ 已完成 |
| 安全存储 | 集成 EncryptedSharedPreferences | ✅ 已完成 |
| 日志记录 | 集成 Timber + 文件日志 | ✅ 已完成 |
| 状态提升层级不明确 | 定义明确的 UI 状态数据类 | ⚠️ 部分完成（ViewModel 已定义） |
| 遗留 ui_luoji 层 | 逐步迁移至 ViewModel + UseCase | ⚠️ 进行中（部分已迁移、部分待迁移，建议优先迁移 Debug/DeviceManagement 模块） |
| UI 层直接引用 Repository | 通过 UseCase 封装 | ⚠️ 部分完成（5个 UseCase） |
| 配置仅 GUI 无持久化 | 接入 SharedPreferences / EncryptedSharedPreferences | ✅ 已完成（语音/大模型/服务器配置持久化） |
| 假数据/硬编码 UI 指标 | 对接后端真实数据流 | ✅ 已完成（速度/电量/连接状态来自 MQTT/BLE 管理器） |
| 权限仅声明未运行时请求 | 实现 Compose 运行时权限请求流程 | ⚠️ 部分完成（HomeScreen 已实现 BLUETOOTH_SCAN 运行时权限请求） |
| 编译警告清理 | 配网向导已在最新验证中通过编译；剩余 warning 主要集中在 AppInfoDialog / SecureStorage / BleManager / Theme / DevicePairingLogic 等文件 | ⚠️ 进行中 |
| 单元测试覆盖 | 增加 ViewModel/UseCase 测试 | ❌ 未开始 |
| 重连/配对多窗口冲突 | 修复因 `reconnectTargetMac` / `pendingPairingDeviceAddress` / `skipWizardForAddress` 三个 LaunchedEffect 状态变量的残留冲突，导致首次 BLE 连接失败后重新配对时弹出"两个窗口"并卡死的问题。修复方案：在重新配对、搜索弹窗关闭、重连失败时清除所有冲突状态；注意不要监听 BLE DISCONNECTED 来清除 `reconnectTargetMac`，因 BLE 连接过程中会经历短暂断开导致重连序列无法启动 | ✅ 已完成（HomeScreen.kt） |

---

## 十、相关文件索引

### 10.1 构建配置

| 文件路径 | 说明 |
|----------|------|
| `build.gradle.kts` | 根构建脚本（插件声明） |
| `app/build.gradle.kts` | 模块构建脚本（依赖声明） |
| `settings.gradle.kts` | 仓库配置与模块注册 |
| `gradle.properties` | Gradle 全局属性 |
| `gradle/libs.versions.toml` | 版本目录（统一依赖版本管理） |
| `app/proguard-rules.pro` | 混淆规则 |

### 10.2 应用入口

| 文件路径 | 说明 |
|----------|------|
| `app/src/main/AndroidManifest.xml` | 应用清单（权限声明 + Activity 注册） |
| `app/src/main/java/com/carcontrol/app/CarControlApplication.kt` | Hilt 应用入口（`@HiltAndroidApp`） |
| `app/src/main/java/com/carcontrol/app/MainActivity.kt` | 主入口 + 导航框架 + AnimatedContent 页面切换 |

### 10.3 主界面（Screens）

| 文件路径 | 说明 |
|----------|------|
| `app/src/main/java/com/carcontrol/app/ui/screens/HomeScreen.kt` | 仪表盘首页（设备列表/管理/蓝牙搜索） |
| `app/src/main/java/com/carcontrol/app/ui/screens/ControlScreen.kt` | 遥控控制页（摇杆/数据面板/紧急停止） |
| `app/src/main/java/com/carcontrol/app/ui/screens/SettingsScreen.kt` | 设置页（账户/危险操作/色彩调整/滑块配置） |
| `app/src/main/java/com/carcontrol/app/ui/screens/AppInfoDialog.kt` | 应用信息弹窗（配置入口/开关） |
| `app/src/main/java/com/carcontrol/app/ui/screens/UiColorAdjustmentScreen.kt` | UI 色彩调整界面 |
| `app/src/main/java/com/carcontrol/app/ui/screens/VoiceControlSheet.kt` | 语音控制底部面板 |
| `app/src/main/java/com/carcontrol/app/ui/screens/DeviceManagementPanel.kt` | 设备管理面板 |
| `app/src/main/java/com/carcontrol/app/ui/screens/DevicePairingWizard.kt` | 配网引导向导 |
| `app/src/main/java/com/carcontrol/app/ui/screens/DevicePairingWizardContent.kt` | 配网引导内容容器 |
| `app/src/main/java/com/carcontrol/app/ui/screens/DeviceDetailDialog.kt` | 设备详细信息弹窗 |
| `app/src/main/java/com/carcontrol/app/ui/screens/DebugModePanel.kt` | 调试日志面板 |

### 10.4 可复用子组件（`sec_component/`）

| 文件路径 | 说明 |
|----------|------|
| `.../sec_component/DialogHeader.kt` | 通用对话框标题栏 |
| `.../sec_component/InfoRow.kt` | 通用信息行（Label/Value 布局） |
| `.../sec_component/SettingsSwitchRow.kt` | 通用开关行（Icon+Label+Switch） |
| `.../sec_component/CommonDialogs.kt` | 通用对话框容器/确认对话框/按钮行 |
| `.../sec_component/SectionDivider.kt` | 通用分割线 |
| `.../sec_component/TextFieldStyles.kt` | 通用 TextField 颜色配置 |
| `.../sec_component/ConfigSectionItem.kt` | 通用配置条目（Icon+Title+Summary+箭头） |
| `.../sec_component/AppInfoSection.kt` | 应用信息卡片 |
| `.../sec_component/VoiceRecognitionConfigDialog.kt` | 语音识别配置弹窗（地址输入校验） |
| `.../sec_component/LlmConfigDialog.kt` | 大模型配置弹窗（API Key + 地址 + Prompt） |
| `.../sec_component/ServerConfigDialog.kt` | 服务器配置弹窗（含 mTLS 证书） |
| `.../sec_component/LoginDialog.kt` | 登录对话框（loading/错误/禁用交互） |
| `.../sec_component/TotpConfigDialog.kt` | TOTP 配置弹窗 |
| `.../sec_component/CompactMetric.kt` | 紧凑数据面板/指标项 |
| `.../sec_component/JoystickControl.kt` | Canvas 绘制摇杆控件 |
| `.../sec_component/SettingsSliderCard.kt` | 设置滑块卡片 |
| `.../sec_component/DangerousOperationSection.kt` | 危险操作入口+警告+二级确认 |
| `.../sec_component/BluetoothSearchDialog.kt` | 蓝牙设备搜索弹窗 |
| `.../sec_component/HomeDialogs.kt` | 首页弹窗集合（连接/权限/重连提示） |
| `.../sec_component/ControlScreenSections.kt` | 控制页通用区块（通道状态/底部操作栏） |
| `.../sec_component/PairingStepIndicator.kt` | 配网步骤指示器 |
| `.../sec_component/PairingStep1WifiInput.kt` | 配网步骤1：Wi-Fi 输入 |
| `.../sec_component/PairingStep2ServerInput.kt` | 配网步骤2：服务器地址输入 |
| `.../sec_component/PairingStep3Provisioning.kt` | 配网步骤3：下发配网 |
| `.../sec_component/PairingStep3ConnectionSections.kt` | 配网步骤3/4 的账户验证、TOTP、MQTT 连接展示（包含 PairingStep4 实现） |
| `.../sec_component/ColorAdjustSection.kt` | 颜色 RGB 调节区 |
| `.../sec_component/ColorSwatch.kt` | 彩色圆形色块 |
| `.../sec_component/RgbSliderRow.kt` | 单行 RGB 滑块 |
| `.../sec_component/HomeDeviceListSection.kt` | 首页设备列表子视图 |
| `.../sec_component/ReconnectionStatusDialog.kt` | 重连状态/进度弹窗 |

### 10.5 业务逻辑层（`ui_luoji/`）

| 文件路径 | 说明 |
|----------|------|
| `.../ui_luoji/AppDialogLogic.kt` | 弹窗交互逻辑（Debug/生物识别） |
| `.../ui_luoji/ConfigValidationLogic.kt` | 配置验证业务逻辑（URL 格式验证、语音/大模型配置确认条件） |
| `.../ui_luoji/DebugModeLogic.kt` | 调试日志管理（过滤/导出/示例数据） |
| `.../ui_luoji/DebugModeState.kt` | 调试模式全局状态 |
| `.../ui_luoji/DeviceManagementLogic.kt` | 设备管理逻辑（状态颜色映射/确认消息） |
| `.../ui_luoji/DevicePairingLogic.kt` | 设备配网逻辑（WiFi 检测/URL 验证/模拟配网） |
| `.../ui_luoji/DevicePairingWizardLogic.kt` | 配网向导逻辑（发送配置、登录/TOTP、MQTT 连接、自动化副作用） |
| `.../ui_luoji/HomeScreenLogic.kt` | 首页UI逻辑工具函数：`findDeviceNameByAddress`、`deviceDisplayName`、`buildBoundDevices`、`startBleScan`、`ensureBluetoothReady`、`requiredHomePermissions`、`BoundDevice` 数据类 |
| `.../ui_luoji/HomeScreenOperation.kt` | 首页操作编排：`ensureBluetoothReadyForConnect`（蓝牙就绪检查→权限/蓝牙启用→连接分发）、`executePendingConnect`（pending连接分发） |
| `.../ui_luoji/JoystickSnapController.kt` | 摇杆捕捉/定速巡航状态机（8 个捕捉点，纯逻辑不依赖 Compose） |

### 10.6 主题与资源

| 文件路径 | 说明 |
|----------|------|
| `.../ui/theme/Color.kt` | 颜色定义 + `ColorOverridesState` 运行时颜色覆盖 |
| `.../ui/theme/Theme.kt` | 主题配置（深色/浅色 + 系统配色 + 自定义覆盖） |
| `.../ui/theme/Type.kt` | 字体排版定义 |
| `app/src/main/res/drawable/` | 26 个矢量图标资源 |
| `app/src/main/res/values/strings.xml` | 字符串资源 |
| `app/src/main/res/values/themes.xml` | XML 主题配置 |

### 10.7 ViewModel 层

| 文件路径 | 说明 |
|----------|------|
| `.../ui/viewmodel/HomeViewModel.kt` | 首页 ViewModel（设备列表 + BLE 扫描；`clearDeviceForRepair` 协程化 + MQTT 退出登录/断开/阻塞自动重连） |
| `.../ui/viewmodel/HomeMqttCoordinator.kt` | 首页 MQTT 重连协调器（重连状态机编排；各路径保存当前设备 MAC；条件断开 MQTT） |
| `.../ui/viewmodel/HomeDeviceCoordinator.kt` | 首页设备配网协调器（配网流程编排；`clearDeviceForRepair` 协程化 + 服务端解绑 + BLE 终止配对预留） |
| `.../ui/viewmodel/ControlViewModel.kt` | 遥控 ViewModel（通道状态 + 控制指令；`sendEmergencyStop()` 带前置校验返回 `String?`；新增 `sendJoystickControl()` 含设备/通道/在线状态校验） |
| `.../ui/viewmodel/SettingsViewModel.kt` | 设置 ViewModel（登录/配置参数） |

### 10.8 领域层（UseCase）

| 文件路径 | 说明 |
|----------|------|
| `.../domain/usecase/ControlUseCase.kt` | 遥控指令 UseCase |
| `.../domain/usecase/AuthUseCases.kt` | 认证 UseCase（会话/登录/登出） |
| `.../domain/usecase/DeviceUseCases.kt` | 设备管理 UseCase |
| `.../domain/usecase/SettingsUseCase.kt` | 设置参数 UseCase |
| `.../domain/usecase/BleScanUseCase.kt` | BLE 扫描 UseCase |

### 10.9 数据源层（willdo）

| 文件路径 | 说明 |
|----------|------|
| `.../willdo/mqtt/MqttManager.kt` | MQTT 连接/发布/订阅管理（`connect()` 支持已连接时更新 bleMac 并重新订阅） |
| `.../willdo/ble/BleManager.kt` | BLE 扫描/连接/GATT 通信（startScan() 含 try-catch 捕获 SecurityException 防止权限不足闪退） |
| `.../willdo/ble/BleCommandSender.kt` | BLE 指令发送（含重试）；`awaitNextResponse()` 真实等待 ESP32 回执，解析配网/配对结果码；新增 `sendUnpair()` 终止配对（预留 stub） |
| `.../willdo/mqtt/MqttHealthMonitor.kt` | MQTT 通道健康监测（延迟/状态机/互斥）；BLE 通道清除 suspectHint；SUSPECT 超时探测更精确；PUBACK RTT 作为服务器延迟辅助来源+Ping fallback |
| `.../willdo/mqtt/MqttReconnectManager.kt` | MQTT 自动重连管理器（最大重试次数/风暴抑制） |
| `.../willdo/domain/DualChannelController.kt` | 双通道自动切换控制器（`sendStop()` 返回 `Boolean`） |
| `.../willdo/domain/InputValidator.kt` | 输入参数校验工具 |
| `.../willdo/data/local/SecureStorage.kt` | 加密存储（EncryptedSharedPreferences） |
| `.../willdo/data/local/AppDatabase.kt` | Room 数据库 |
| `.../willdo/data/local/ServerConfigEntity.kt` | 服务器配置实体 |
| `.../willdo/data/local/ServerConfigDao.kt` | 配置 DAO |
| `.../willdo/data/remote/ApiService.kt` | Retrofit API 接口（新增 `DELETE /api/devices/{bleMac}`、`DELETE /api/mqtt/credential`） |
| `.../willdo/data/repository/AuthRepository.kt` | 认证仓库（新增 `unpairDevice` 通知服务端解除配对） |
| `.../willdo/data/repository/DeviceRepository.kt` | 设备仓库 |
| `.../willdo/data/model/CarDevice.kt` | 设备数据模型 |
| `.../willdo/data/model/MqttCredential.kt` | MQTT 凭证数据模型 |
| `.../willdo/data/model/ChannelState.kt` | 通道状态枚举 |
| `.../willdo/data/model/ApiResponse.kt` | API 响应数据模型 |
| `.../willdo/data/model/BleCommand.kt` | BLE 指令模型（新增 `CMD_UNPAIR = 0x09` 终止配对指令码，暂未启用） |
| `.../willdo/data/model/ScanDeviceInfo.kt` | BLE 扫描设备信息（设备名、MAC、RSSI） |
| `.../willdo/data/model/ReconnectionState.kt` | 重连步骤状态机枚举+数据类 |
| `.../willdo/data/model/DeviceStatusResponse.kt` | 服务器设备状态响应 |
| `.../willdo/auth/BiometricHelper.kt` | 生物识别认证 |
| `.../willdo/auth/JwtInterceptor.kt` | JWT OkHttp 拦截器 |
| `.../willdo/auth/TotpGenerator.kt` | TOTP 验证码生成（HmacSHA1/Base32） |
| `.../willdo/utils/NetworkMonitor.kt` | 网络状态 Flow 监测（ConnectivityManager） |
| `.../willdo/utils/FileLoggingTree.kt` | 文件日志记录 |
| `.../willdo/net/MdnsResolver.kt` | mDNS(.local 主机名)解析器（IP 内存/持久缓存 + 异步刷新，供 MQTT broker 与 HTTP API 主机解析） |
| `.../willdo/debug/DebugLogger.kt` | 调试日志采集器（Timber Tree，采集日志到内存环形缓冲区 + 文件系统） |
| `.../willdo/di/NetworkModule.kt` | 网络层 DI 模块 |
| `.../willdo/di/DatabaseModule.kt` | 数据库 DI 模块 |
| `.../willdo/di/StorageModule.kt` | 存储仓库 DI 模块 |

### 10.10 应用层 DI 模块

| 文件路径 | 说明 |
|----------|------|
| `.../di/DataStoreModule.kt` | DataStore 注入（提供 ColorOverridesRepository） |
