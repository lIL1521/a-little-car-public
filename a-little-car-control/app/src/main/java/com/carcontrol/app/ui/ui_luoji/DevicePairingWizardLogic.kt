package com.carcontrol.app.ui.ui_luoji

import android.content.Context
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import com.carcontrol.app.willdo.auth.TotpGenerator
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import timber.log.Timber

fun detectCurrentWifi(context: Context): String {
    return DevicePairingLogic.detectCurrentWifi(context)
}

fun sendWifiConfig(
    scope: CoroutineScope,
    ssid: String,
    wifiPassword: String,
    isSendingWifi: Boolean,
    onSendWiFi: suspend (String, String) -> Result<Unit>,
    setIsSendingWifi: (Boolean) -> Unit,
    setWifiSendError: (String?) -> Unit,
    setCurrentStep: (Int) -> Unit
) {
    if (isSendingWifi) return
    if (ssid.isBlank()) {
        setWifiSendError("WiFi SSID 不能为空")
        Timber.w("sendWifiConfig skipped: ssid blank")
        return
    }
    Timber.d("sendWifiConfig clicked: ssidLen=%d pwdLen=%d", ssid.length, wifiPassword.length)
    setIsSendingWifi(true)
    setWifiSendError(null)
    scope.launch {
        Timber.d("sendWifiConfig invoking onSendWiFi")
        val result = onSendWiFi(ssid, wifiPassword)
        Timber.d("sendWifiConfig onSendWiFi returned: success=%s", result.isSuccess)
        result.fold(
            onSuccess = {
                setWifiSendError(null)
                delay(2000)
                setIsSendingWifi(false)
                setCurrentStep(2)
            },
            onFailure = { e ->
                setIsSendingWifi(false)
                setWifiSendError(e.message ?: "WiFi 配置发送失败")
            }
        )
    }
}

fun sendServerConfig(
    scope: CoroutineScope,
    serverHost: String,
    serverPort: String,
    isSendingServer: Boolean,
    onSendServerUrl: suspend (String, String) -> Result<Unit>,
    setIsSendingServer: (Boolean) -> Unit,
    setServerSendError: (String?) -> Unit,
    setCurrentStep: (Int) -> Unit,
    onCheckServerReachable: suspend () -> Boolean = { true },
    /** 服务器地址是否已通过 BLE 发送到小车（若已发送则重试时仅检查可达性） */
    serverUrlBleSent: Boolean = false,
    /** 设置服务器地址 BLE 发送状态为已完成 */
    setServerUrlBleSent: (Boolean) -> Unit = {}
) {
    if (isSendingServer || serverHost.isBlank()) return
    Timber.d("sendServerConfig clicked: host=%s port=%s serverUrlBleSent=%s", serverHost, serverPort, serverUrlBleSent)

    if (serverUrlBleSent) {
        // 服务器 URL 已发送到小车（上一步成功但服务器不可达），
        // 跳过 BLE 重发（避免 `configureServerUrl` 反复等待 ESP32 响应导致卡死），
        // 仅重新检查服务器可达性
        Timber.d("sendServerConfig: serverUrl already sent via BLE, skipping BLE send")
        setIsSendingServer(true)
        setServerSendError(null)
        scope.launch {
            try {
                val reachable = onCheckServerReachable()
                if (reachable) {
                    setCurrentStep(3)
                } else {
                    setServerSendError("服务器不可达，请确认服务器已开机且地址正确")
                }
            } catch (e: Exception) {
                setServerSendError("检查服务器状态失败: ${e.message}")
            } finally {
                setIsSendingServer(false)
            }
        }
        return
    }

    setIsSendingServer(true)
    setServerSendError(null)
    scope.launch {
        try {
            Timber.d("sendServerConfig invoking onSendServerUrl")
            val result = onSendServerUrl(serverHost, serverPort)
            Timber.d("sendServerConfig onSendServerUrl returned: success=%s", result.isSuccess)
            result.fold(
                onSuccess = {
                    setServerSendError(null)
                    // 标记服务器 URL 已通过 BLE 发送，后续重试不再重复发送
                    setServerUrlBleSent(true)
                    // 服务器 URL 发送到小车成功后，检查服务器是否可达
                    // 若不可达则卡在步骤2，避免进入后续步骤后无法连接 MQTT
                    val reachable = onCheckServerReachable()
                    if (reachable) {
                        setCurrentStep(3)
                    } else {
                        setServerSendError("服务器不可达，请确认服务器已开机且地址正确。\n服务器地址已发送到设备，待服务器就绪后点击'下一步'重试")
                    }
                },
                onFailure = { e ->
                    setServerSendError(e.message ?: "服务器配置发送失败")
                }
            )
        } catch (e: kotlinx.coroutines.CancellationException) {
            Timber.w("sendServerConfig cancelled")
            setServerSendError("操作已取消")
            throw e
        } catch (e: Exception) {
            Timber.w(e, "sendServerConfig exception")
            setServerSendError(e.message ?: "发送过程异常")
        } finally {
            setIsSendingServer(false)
        }
    }
}

fun startLogin(
    scope: CoroutineScope,
    loginUsername: String,
    loginPassword: String,
    savedTotpSecret: String,
    totpGenerator: TotpGenerator,
    totpCode: String,
    isLoggingIn: Boolean,
    onLogin: suspend (String, String) -> Result<Unit>,
    setIsLoggingIn: (Boolean) -> Unit,
    setLoginError: (String?) -> Unit,
    setLoginSucceeded: (Boolean) -> Unit,
    setTotpCode: (String) -> Unit,
    setMergedPhase: (Int) -> Unit
) {
    if (isLoggingIn || loginUsername.isBlank() || loginPassword.isBlank()) return
    setIsLoggingIn(true)
    setLoginError(null)
    setLoginSucceeded(false)
    scope.launch {
        val result = onLogin(loginUsername, loginPassword)
        setIsLoggingIn(false)
        result.fold(
            onSuccess = {
                setLoginError(null)
                setLoginSucceeded(true)
                if (savedTotpSecret.isNotBlank() && totpCode.isBlank()) {
                    setTotpCode(totpGenerator.generate(savedTotpSecret))
                }
                setMergedPhase(0)
            },
            onFailure = { e ->
                setLoginError(e.message ?: "登录失败")
                setLoginSucceeded(false)
            }
        )
    }
}

fun sendAuthTotp(
    scope: CoroutineScope,
    loginUsername: String,
    totpCode: String,
    lockoutEndTime: Long,
    isSendingAuthTotp: Boolean,
    totpRetriesLeft: Int,
    onSendAuthTotp: suspend (String, String) -> Result<Unit>,
    setIsSendingAuthTotp: (Boolean) -> Unit,
    setAuthTotpError: (String?) -> Unit,
    setAuthTotpSent: (Boolean) -> Unit,
    setTotpRetriesLeft: (Int) -> Unit,
    setLockoutEndTime: (Long) -> Unit,
    setMergedPhase: (Int) -> Unit
) {
    if (isSendingAuthTotp || totpCode.length < 6 || lockoutEndTime > 0L) return
    setIsSendingAuthTotp(true)
    setAuthTotpError(null)
    setMergedPhase(1)
    scope.launch {
        val result = onSendAuthTotp(loginUsername, totpCode)
        setIsSendingAuthTotp(false)
        result.fold(
            onSuccess = {
                setAuthTotpError(null)
                setAuthTotpSent(true)
                setMergedPhase(0)
            },
            onFailure = { e ->
                setAuthTotpError("cTW5 下发失败: ${e.message}")
                setMergedPhase(0)
                val retriesLeft = totpRetriesLeft - 1
                setTotpRetriesLeft(retriesLeft)
                if (retriesLeft <= 0) {
                    setLockoutEndTime(System.currentTimeMillis() + 5 * 60 * 1000L)
                    setTotpRetriesLeft(3)
                    setAuthTotpError("验证失败次数过多，请 5 分钟后重试")
                }
            }
        )
    }
}

fun sendMqttServerConfig(
    scope: CoroutineScope,
    mqttServerHost: String,
    mqttServerPort: String,
    savedMqttHost: String,
    savedMqttPort: Int,
    isSendingMqttServer: Boolean,
    onSendMqttServer: suspend (String, String) -> Result<Unit>,
    setIsSendingMqttServer: (Boolean) -> Unit,
    setMqttServerError: (String?) -> Unit,
    setMqttServerSent: (Boolean) -> Unit,
    setCurrentStep: (Int) -> Unit,
    setMergedPhase: (Int) -> Unit
) {
    if (isSendingMqttServer) return
    val host = mqttServerHost.ifBlank { savedMqttHost }
    val port = mqttServerPort.ifBlank { savedMqttPort.toString() }
    if (host.isBlank()) {
        setMqttServerError("MQTT 服务器地址不能为空")
        return
    }
    setIsSendingMqttServer(true)
    setMqttServerError(null)
    setMergedPhase(3)
    scope.launch {
        val result = onSendMqttServer(host, port)
        setIsSendingMqttServer(false)
        result.fold(
            onSuccess = {
                setMqttServerError(null)
                setMqttServerSent(true)
                setCurrentStep(4)
            },
            onFailure = { e ->
                setMqttServerError("MQTT 服务器配置下发失败: ${e.message}")
                setMergedPhase(2)
            }
        )
    }
}

fun startMqttConnect(
    scope: CoroutineScope,
    hasSavedMqttCredential: Boolean,
    ssid: String,
    wifiPassword: String,
    isConnectingMqtt: Boolean,
    onMqttConnect: suspend () -> Result<String>,
    onMqttConnected: (String, String) -> Unit,
    setIsConnectingMqtt: (Boolean) -> Unit,
    setMqttResult: (String?) -> Unit,
    setMqttSuccess: (Boolean) -> Unit,
    setMqttClientId: (String) -> Unit,
    setMqttBrokerUrl: (String) -> Unit
) {
    if (isConnectingMqtt) return
    setIsConnectingMqtt(true)
    setMqttResult(null)
    setMqttClientId("")
    setMqttBrokerUrl("")
    scope.launch {
        try {
            setMqttResult(
                if (hasSavedMqttCredential) {
                    "MQTT 凭据已存在，正在直接连接..."
                } else {
                    "正在获取MQTT凭证..."
                }
            )
            val result = onMqttConnect()
            setIsConnectingMqtt(false)
            result.fold(
                onSuccess = { credentialInfo ->
                    setMqttSuccess(true)
                    credentialInfo.lines().forEach { line ->
                        when {
                            line.startsWith("客户端ID:") -> setMqttClientId(line.removePrefix("客户端ID:").trim())
                            line.startsWith("服务器:") -> setMqttBrokerUrl(line.removePrefix("服务器:").trim())
                        }
                    }
                    setMqttResult("配对成功，正在切换控制通道...")
                    delay(1500)
                    onMqttConnected(ssid, wifiPassword)
                },
                onFailure = { e ->
                    setMqttSuccess(false)
                    setMqttResult("MQTT 连接失败: ${e.message}")
                }
            )
        } catch (e: Exception) {
            setIsConnectingMqtt(false)
            setMqttSuccess(false)
            setMqttResult("异常: ${e.message ?: e.javaClass.simpleName}")
            Timber.e(e, "startMqttConnect caught exception")
        }
    }
}

@Composable
fun DevicePairingWizardEffects(
    currentStep: Int,
    mergedPhase: Int,
    preLoggedIn: Boolean,
    savedTotpSecret: String,
    loginPassword: String,
    loginUsername: String,
    loginSucceeded: Boolean,
    loginError: String?,
    totpCode: String,
    lockoutEndTime: Long,
    isLoggingIn: Boolean,
    authTotpSent: Boolean,
    isSendingAuthTotp: Boolean,
    savedServerHost: String,
    isSendingServer: Boolean,
    serverAutoSent: Boolean,
    totpGenerator: TotpGenerator,
    onStartLogin: () -> Unit,
    onSendAuthTotp: () -> Unit,
    onSendServerConfig: () -> Unit,
    setLoginSucceeded: (Boolean) -> Unit,
    setLoginError: (String?) -> Unit,
    setTotpCode: (String) -> Unit,
    setLockoutSecondsLeft: (Int) -> Unit,
    setLockoutEndTime: (Long) -> Unit,
    setServerAutoSent: (Boolean) -> Unit
) {
    LaunchedEffect(currentStep) {
        if (currentStep == 3 && preLoggedIn && mergedPhase == 0 && !authTotpSent && !isSendingAuthTotp && !isLoggingIn) {
            delay(300)
            if (loginPassword.isNotBlank()) {
                onStartLogin()
            } else {
                setLoginSucceeded(true)
                setLoginError(null)
            }
        }
    }

    LaunchedEffect(loginSucceeded) {
        if (currentStep == 3 && loginSucceeded && mergedPhase == 0 && !authTotpSent && !isSendingAuthTotp) {
            if (savedTotpSecret.isNotBlank() && lockoutEndTime <= 0L && totpCode.isEmpty()) {
                delay(200)
                setTotpCode(totpGenerator.generate(savedTotpSecret))
            }
            if (totpCode.length == 6 && loginUsername.isNotBlank()) {
                delay(300)
                onSendAuthTotp()
            }
        }
    }

    LaunchedEffect(lockoutEndTime) {
        if (lockoutEndTime > 0L) {
            while (System.currentTimeMillis() < lockoutEndTime) {
                setLockoutSecondsLeft(((lockoutEndTime - System.currentTimeMillis()) / 1000).toInt())
                delay(1000L)
            }
            setLockoutSecondsLeft(0)
            setLockoutEndTime(0L)
        }
    }

    LaunchedEffect(currentStep) {
        if (currentStep == 2 && savedServerHost.isNotBlank() && !isSendingServer && !serverAutoSent) {
            delay(300)
            setServerAutoSent(true)
            onSendServerConfig()
        }
    }

    LaunchedEffect(currentStep, mergedPhase) {
        if (currentStep == 3 && mergedPhase == 0 && savedTotpSecret.isNotBlank() && !isLoggingIn && loginError == null && !preLoggedIn) {
            delay(300)
            if (totpCode.isEmpty()) {
                setTotpCode(totpGenerator.generate(savedTotpSecret))
            }
        }
    }
}
