package com.carcontrol.app.ui.screens

import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.tooling.preview.Preview
import com.carcontrol.app.ui.ui_luoji.DevicePairingWizardEffects
import com.carcontrol.app.ui.ui_luoji.detectCurrentWifi
import com.carcontrol.app.ui.ui_luoji.sendAuthTotp
import com.carcontrol.app.ui.ui_luoji.sendMqttServerConfig
import com.carcontrol.app.ui.ui_luoji.sendServerConfig
import com.carcontrol.app.ui.ui_luoji.sendWifiConfig
import com.carcontrol.app.ui.ui_luoji.startLogin
import com.carcontrol.app.ui.ui_luoji.startMqttConnect

/**
 * 配网引导：WiFi→服务器→登录+TOTP验证+MQTT配置→MQTT连接 四步流程
 * 步骤3合并了登录、TOTP验证和MQTT服务器配置下发，使用 JSON 发送 cTW5-{account,totp}
 * @param savedUsername 已保存的用户名（自动填充登录步骤）
 * @param preLoggedIn 是否已登录（自动跳过登录步骤）
 * @param savedTotpSecret 已保存的 TOTP 密钥（自动生成并验证）
 */
@Composable
fun DevicePairingWizard(
    onDismiss: () -> Unit,
    onMqttConnected: (ssid: String, password: String) -> Unit = { _, _ -> },
    savedUsername: String = "",
    savedPassword: String = "",
    preLoggedIn: Boolean = false,
    savedTotpSecret: String = "",
    savedServerHost: String = "",
    savedServerPort: Int = 8080,
    savedMqttHost: String = "",
    savedMqttPort: Int = 1883,
    onSendWiFi: suspend (ssid: String, password: String) -> Result<Unit> = { _, _ ->
        Result.success(Unit)
    },
    onSendServerUrl: suspend (host: String, port: String) -> Result<Unit> = { _, _ ->
        Result.success(Unit)
    },
    onLogin: suspend (username: String, password: String) -> Result<Unit> = { _, _ ->
        Result.success(Unit)
    },
    onSendAuthTotp: suspend (account: String, totp: String) -> Result<Unit> = { _, _ ->
        Result.failure(Exception("未接入 cTW5 下发"))
    },
    onSendMqttServer: suspend (host: String, port: String) -> Result<Unit> = { _, _ ->
        Result.failure(Exception("未接入 MQTT 服务器配置下发"))
    },
    onMqttConnect: suspend () -> Result<String> = {
        Result.failure(Exception("未接入 MQTT"))
    },
    /** 是否已有已保存的 MQTT 凭据（可跳过申请步骤直接连接） */
    hasSavedMqttCredential: Boolean = false,
    /** 检查服务器是否可达（步骤2→3过渡时调用，不可达则阻止进入步骤3） */
    onCheckServerReachable: suspend () -> Boolean = { true }
) {
    var currentStep by remember { mutableIntStateOf(1) }

    var ssid by remember { mutableStateOf("") }; var wifiPassword by remember { mutableStateOf("") }; var showWifiPassword by remember { mutableStateOf(false) }
    var serverHost by remember { mutableStateOf(savedServerHost) }; var serverPort by remember { mutableStateOf(savedServerPort.toString()) }
    var loginUsername by remember { mutableStateOf(savedUsername) }; var loginPassword by remember { mutableStateOf(savedPassword) }; var showLoginPassword by remember { mutableStateOf(false) }; var isLoggingIn by remember { mutableStateOf(false) }; var loginError by remember { mutableStateOf<String?>(null) }; var loginSucceeded by remember { mutableStateOf(false) }
    var totpCode by remember { mutableStateOf("") }; var totpRetriesLeft by remember { mutableIntStateOf(3) }; var lockoutEndTime by remember { mutableLongStateOf(0L) }; var lockoutSecondsLeft by remember { mutableIntStateOf(0) }
    var isConnectingMqtt by remember { mutableStateOf(false) }; var mqttResult by remember { mutableStateOf<String?>(null) }; var mqttSuccess by remember { mutableStateOf(false) }; var mqttClientId by remember { mutableStateOf("") }; var mqttBrokerUrl by remember { mutableStateOf("") }
    var mqttServerHost by remember { mutableStateOf(savedMqttHost) }; var mqttServerPort by remember { mutableStateOf(savedMqttPort.toString()) }
    var isSendingWifi by remember { mutableStateOf(false) }; var wifiSendError by remember { mutableStateOf<String?>(null) }; var isSendingServer by remember { mutableStateOf(false) }; var serverSendError by remember { mutableStateOf<String?>(null) }
    var serverAutoSent by remember { mutableStateOf(false) }
    /** 标记服务器 URL 是否已通过 BLE 成功发送到小车（避免重试时重复发送导致卡死） */
    var serverUrlBleSent by remember { mutableStateOf(false) }
    // TOTP 生成器
    val totpGenerator = remember { com.carcontrol.app.willdo.auth.TotpGenerator() }

    var mergedPhase by remember { mutableIntStateOf(0) }; var isSendingAuthTotp by remember { mutableStateOf(false) }; var authTotpError by remember { mutableStateOf<String?>(null) }; var authTotpSent by remember { mutableStateOf(false) }; var isSendingMqttServer by remember { mutableStateOf(false) }; var mqttServerError by remember { mutableStateOf<String?>(null) }; var mqttServerSent by remember { mutableStateOf(false) }

    val context = LocalContext.current; val scope = rememberCoroutineScope()

    DevicePairingWizardEffects(
        currentStep = currentStep,
        mergedPhase = mergedPhase,
        preLoggedIn = preLoggedIn,
        savedTotpSecret = savedTotpSecret,
        loginPassword = loginPassword,
        loginUsername = loginUsername,
        loginSucceeded = loginSucceeded,
        loginError = loginError,
        totpCode = totpCode,
        lockoutEndTime = lockoutEndTime,
        isLoggingIn = isLoggingIn,
        authTotpSent = authTotpSent,
        isSendingAuthTotp = isSendingAuthTotp,
        savedServerHost = savedServerHost,
        isSendingServer = isSendingServer,
        serverAutoSent = serverAutoSent,
        totpGenerator = totpGenerator,
        onStartLogin = {
            startLogin(
                scope = scope,
                loginUsername = loginUsername,
                loginPassword = loginPassword,
                savedTotpSecret = savedTotpSecret,
                totpGenerator = totpGenerator,
                totpCode = totpCode,
                isLoggingIn = isLoggingIn,
                onLogin = onLogin,
                setIsLoggingIn = { isLoggingIn = it },
                setLoginError = { loginError = it },
                setLoginSucceeded = { loginSucceeded = it },
                setTotpCode = { totpCode = it },
                setMergedPhase = { mergedPhase = it }
            )
        },
        onSendAuthTotp = {
            sendAuthTotp(
                scope = scope,
                loginUsername = loginUsername,
                totpCode = totpCode,
                lockoutEndTime = lockoutEndTime,
                isSendingAuthTotp = isSendingAuthTotp,
                totpRetriesLeft = totpRetriesLeft,
                onSendAuthTotp = onSendAuthTotp,
                setIsSendingAuthTotp = { isSendingAuthTotp = it },
                setAuthTotpError = { authTotpError = it },
                setAuthTotpSent = { authTotpSent = it },
                setTotpRetriesLeft = { totpRetriesLeft = it },
                setLockoutEndTime = { lockoutEndTime = it },
                setMergedPhase = { mergedPhase = it }
            )
        },
        onSendServerConfig = {
            sendServerConfig(
                scope = scope,
                serverHost = serverHost,
                serverPort = serverPort,
                isSendingServer = isSendingServer,
                onSendServerUrl = onSendServerUrl,
                setIsSendingServer = { isSendingServer = it },
                setServerSendError = { serverSendError = it },
                setCurrentStep = { currentStep = it },
                onCheckServerReachable = onCheckServerReachable,
                serverUrlBleSent = serverUrlBleSent,
                setServerUrlBleSent = { serverUrlBleSent = it }
            )
        },
        setLoginSucceeded = { loginSucceeded = it },
        setLoginError = { loginError = it },
        setTotpCode = { totpCode = it },
        setLockoutSecondsLeft = { lockoutSecondsLeft = it },
        setLockoutEndTime = { lockoutEndTime = it },
        setServerAutoSent = { serverAutoSent = it }
    )

    DevicePairingWizardContent(
        onDismiss = onDismiss,
        currentStep = currentStep,
        mergedPhase = mergedPhase,
        ssid = ssid,
        onSsidChange = { ssid = it },
        wifiPassword = wifiPassword,
        onPasswordChange = { wifiPassword = it },
        showWifiPassword = showWifiPassword,
        onToggleWifiPassword = { showWifiPassword = !showWifiPassword },
        onDetectWifi = {
            val detectedWifi = detectCurrentWifi(context)
            if (detectedWifi.isNotEmpty()) {
                ssid = detectedWifi
            }
        },
        onSendWifi = {
            sendWifiConfig(
                scope = scope,
                ssid = ssid,
                wifiPassword = wifiPassword,
                isSendingWifi = isSendingWifi,
                onSendWiFi = onSendWiFi,
                setIsSendingWifi = { isSendingWifi = it },
                setWifiSendError = { wifiSendError = it },
                setCurrentStep = { currentStep = it }
            )
        },
        isSendingWifi = isSendingWifi,
        wifiSendError = wifiSendError,
        serverHost = serverHost,
        serverPort = serverPort,
        onServerHostChange = { serverHost = it },
        onServerPortChange = { serverPort = it },
        onServerBack = { currentStep = 1; serverUrlBleSent = false },
        onSendServer = {
            sendServerConfig(
                scope = scope,
                serverHost = serverHost,
                serverPort = serverPort,
                isSendingServer = isSendingServer,
                onSendServerUrl = onSendServerUrl,
                setIsSendingServer = { isSendingServer = it },
                setServerSendError = { serverSendError = it },
                setCurrentStep = { currentStep = it },
                onCheckServerReachable = onCheckServerReachable,
                serverUrlBleSent = serverUrlBleSent,
                setServerUrlBleSent = { serverUrlBleSent = it }
            )
        },
        isSendingServer = isSendingServer,
        serverSendError = serverSendError,
        loginUsername = loginUsername,
        onLoginUsernameChange = { loginUsername = it; loginError = null },
        loginPassword = loginPassword,
        onLoginPasswordChange = { loginPassword = it; loginError = null },
        showLoginPassword = showLoginPassword,
        onToggleLoginPassword = { showLoginPassword = !showLoginPassword },
        loginError = loginError,
        isLoggingIn = isLoggingIn,
        loginSucceeded = loginSucceeded,
        preLoggedIn = preLoggedIn,
        totpCode = totpCode,
        onTotpCodeChange = { totpCode = it; authTotpError = null },
        totpRetriesLeft = totpRetriesLeft,
        lockoutEndTime = lockoutEndTime,
        lockoutSecondsLeft = lockoutSecondsLeft,
        authTotpError = authTotpError,
        isSendingAuthTotp = isSendingAuthTotp,
        authTotpSent = authTotpSent,
        mqttServerHost = mqttServerHost,
        onMqttServerHostChange = { mqttServerHost = it },
        mqttServerPort = mqttServerPort,
        onMqttServerPortChange = { mqttServerPort = it },
        mqttServerError = mqttServerError,
        isSendingMqttServer = isSendingMqttServer,
        mqttServerSent = mqttServerSent,
        savedMqttHost = savedMqttHost,
        savedMqttPort = savedMqttPort,
        onBackToStep2 = { currentStep = 2 },
        onBackToAuthPhase = { mergedPhase = 0 },
        onStartLogin = {
            startLogin(
                scope = scope,
                loginUsername = loginUsername,
                loginPassword = loginPassword,
                savedTotpSecret = savedTotpSecret,
                totpGenerator = totpGenerator,
                totpCode = totpCode,
                isLoggingIn = isLoggingIn,
                onLogin = onLogin,
                setIsLoggingIn = { isLoggingIn = it },
                setLoginError = { loginError = it },
                setLoginSucceeded = { loginSucceeded = it },
                setTotpCode = { totpCode = it },
                setMergedPhase = { mergedPhase = it }
            )
        },
        onSendAuthTotp = {
            sendAuthTotp(
                scope = scope,
                loginUsername = loginUsername,
                totpCode = totpCode,
                lockoutEndTime = lockoutEndTime,
                isSendingAuthTotp = isSendingAuthTotp,
                totpRetriesLeft = totpRetriesLeft,
                onSendAuthTotp = onSendAuthTotp,
                setIsSendingAuthTotp = { isSendingAuthTotp = it },
                setAuthTotpError = { authTotpError = it },
                setAuthTotpSent = { authTotpSent = it },
                setTotpRetriesLeft = { totpRetriesLeft = it },
                setLockoutEndTime = { lockoutEndTime = it },
                setMergedPhase = { mergedPhase = it }
            )
        },
        onEnterMqttPhase = { mergedPhase = 2 },
        onSendMqttServerConfig = {
            sendMqttServerConfig(
                scope = scope,
                mqttServerHost = mqttServerHost,
                mqttServerPort = mqttServerPort,
                savedMqttHost = savedMqttHost,
                savedMqttPort = savedMqttPort,
                isSendingMqttServer = isSendingMqttServer,
                onSendMqttServer = onSendMqttServer,
                setIsSendingMqttServer = { isSendingMqttServer = it },
                setMqttServerError = { mqttServerError = it },
                setMqttServerSent = { mqttServerSent = it },
                setCurrentStep = { currentStep = it },
                setMergedPhase = { mergedPhase = it }
            )
        },
        mqttResult = mqttResult,
        isConnectingMqtt = isConnectingMqtt,
        mqttSuccess = mqttSuccess,
        hasSavedMqttCredential = hasSavedMqttCredential,
        mqttClientId = mqttClientId,
        mqttBrokerUrl = mqttBrokerUrl,
        onStartConnect = {
            startMqttConnect(
                scope = scope,
                hasSavedMqttCredential = hasSavedMqttCredential,
                ssid = ssid,
                wifiPassword = wifiPassword,
                isConnectingMqtt = isConnectingMqtt,
                onMqttConnect = onMqttConnect,
                onMqttConnected = onMqttConnected,
                setIsConnectingMqtt = { isConnectingMqtt = it },
                setMqttResult = { mqttResult = it },
                setMqttSuccess = { mqttSuccess = it },
                setMqttClientId = { mqttClientId = it },
                setMqttBrokerUrl = { mqttBrokerUrl = it }
            )
        },
        onRetryConnect = { mqttResult = null; isConnectingMqtt = false },
        onDismissDialog = onDismiss
    )
}

@Preview(showBackground = true, showSystemUi = true)
@Composable
private fun DevicePairingWizardPreview() {
    DevicePairingWizard(onDismiss = {})
}
