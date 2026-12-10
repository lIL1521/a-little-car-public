package com.carcontrol.app.ui.viewmodel

import android.content.Context
import com.carcontrol.app.willdo.ble.BleCommandSender
import com.carcontrol.app.willdo.ble.BleManager
import com.carcontrol.app.willdo.data.local.SecureStorage
import com.carcontrol.app.willdo.data.model.BleConnectionState
import com.carcontrol.app.willdo.data.model.CarDevice
import com.carcontrol.app.willdo.data.model.MqttConnectionState
import com.carcontrol.app.willdo.data.model.MqttCredential
import com.carcontrol.app.willdo.data.model.ReconnectionStep
import com.carcontrol.app.willdo.data.repository.AuthRepository
import com.carcontrol.app.willdo.mqtt.MqttManager
import kotlinx.coroutines.TimeoutCancellationException
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.withTimeout
import kotlinx.coroutines.withTimeoutOrNull
import timber.log.Timber

class HomeMqttCoordinator(
    private val secureStorage: SecureStorage,
    private val authRepository: AuthRepository,
    private val mqttManager: MqttManager,
    private val bleManager: BleManager,
    private val bleCommandSender: BleCommandSender,
    context: Context,
    private val getSavedMqttHost: () -> String,
    private val getSavedMqttPort: () -> Int,
    private val onDevicesChanged: () -> Unit,
) {
    private val appConfigPrefs = context.getSharedPreferences("app_config", Context.MODE_PRIVATE)

    suspend fun connectMqtt(bleMac: String = ""): Result<String> {
        Timber.d("connectMqtt: starting")
        val effectiveBleMac = if (bleMac.isNotBlank()) bleMac else (secureStorage.getCurrentDeviceMac() ?: "")

        val rawHost = appConfigPrefs.getString("mqtt_address", "")?.trim() ?: ""
        val localHost = rawHost.replace("^mqtts?://".toRegex(), "")
        val localPort = (appConfigPrefs.getString("mqtt_port", "")?.trim() ?: "").toIntOrNull()

        return try {
            val savedCred = if (effectiveBleMac.isNotBlank()) {
                secureStorage.getDevices().find { it.bleMac == effectiveBleMac }?.mqttCredential
            } else null

            val cred: MqttCredential
            val fromSaved: Boolean

            if (savedCred != null) {
                cred = savedCred
                fromSaved = true
                Timber.d(
                    "connectMqtt: using SAVED credential for %s (clientId=%s)",
                    effectiveBleMac,
                    cred.clientId
                )
            } else {
                if (secureStorage.getJwtToken() == null) {
                    val savedUsername = secureStorage.getUsername()
                    val savedPassword = secureStorage.getPassword()
                    if (!savedUsername.isNullOrBlank() && !savedPassword.isNullOrBlank()) {
                        Timber.d("connectMqtt: JWT missing, trying auto-relogin for %s", savedUsername)
                        val loginResult = authRepository.login(savedUsername, savedPassword)
                        if (loginResult.isFailure) {
                            Timber.w(
                                "connectMqtt: auto-relogin failed: %s",
                                loginResult.exceptionOrNull()?.message
                            )
                            return Result.failure(Exception("登录已过期，请重新登录"))
                        }
                        Timber.d("connectMqtt: auto-relogin successful")
                    } else {
                        Timber.w("connectMqtt: no JWT and no saved credentials for auto-relogin")
                        return Result.failure(Exception("登录已过期，请重新登录"))
                    }
                }

                var credResult = authRepository.getMqttCredential()
                if (credResult.isFailure) {
                    val errorMsg = credResult.exceptionOrNull()?.message ?: ""
                    if (errorMsg.contains("登录已过期")) {
                        val savedUsername = secureStorage.getUsername()
                        val savedPassword = secureStorage.getPassword()
                        if (!savedUsername.isNullOrBlank() && !savedPassword.isNullOrBlank()) {
                            Timber.d("connectMqtt: JWT expired, retrying with auto-relogin")
                            val loginResult = authRepository.login(savedUsername, savedPassword)
                            if (loginResult.isSuccess) {
                                credResult = authRepository.getMqttCredential()
                            }
                        }
                    }
                }
                if (credResult.isFailure) {
                    Timber.w(
                        "connectMqtt: getMqttCredential failed: %s",
                        credResult.exceptionOrNull()?.message
                    )
                    return Result.failure(credResult.exceptionOrNull() ?: Exception("获取 MQTT 凭证失败"))
                }
                cred = credResult.getOrThrow()
                fromSaved = false
                Timber.d("connectMqtt: obtained NEW credential from API (clientId=%s)", cred.clientId)
            }

            val finalBrokerUrl = if (localHost.isNotBlank() && localPort != null) {
                "mqtt://$localHost:$localPort"
            } else {
                cred.brokerUrl
            }
            val effectiveCred = cred.copy(brokerUrl = finalBrokerUrl)

            val connectResult = mqttManager.connect(effectiveCred, effectiveBleMac)
            if (connectResult.isSuccess) {
                if (effectiveBleMac.isNotBlank()) {
                    val devices = secureStorage.getDevices().toMutableList()
                    val idx = devices.indexOfFirst { it.bleMac == effectiveBleMac }
                    val now = System.currentTimeMillis()
                    if (idx >= 0) {
                        devices[idx] = devices[idx].copy(
                            mqttCredential = effectiveCred,
                            lastConnected = now
                        )
                    } else {
                        devices.add(
                            CarDevice(
                                bleMac = effectiveBleMac,
                                alias = effectiveBleMac,
                                mqttCredential = effectiveCred,
                                lastConnected = now
                            )
                        )
                    }
                    secureStorage.saveDevices(devices)
                    secureStorage.saveCurrentDeviceMac(effectiveBleMac)
                    onDevicesChanged()
                    Timber.i(
                        "connectMqtt: saved mqttCredential and updated lastConnected for %s (fromSaved=%s)",
                        effectiveBleMac,
                        fromSaved
                    )
                }
                Timber.i("connectMqtt: MQTT connected successfully")
                Result.success(
                    buildString {
                        appendLine("客户端ID: ${cred.clientId}")
                        appendLine("服务器: $finalBrokerUrl")
                        if (fromSaved) appendLine("来源: 已保存的凭据")
                        else appendLine("来源: 新申请的凭据")
                    }
                )
            } else {
                val err = connectResult.exceptionOrNull()
                if (fromSaved && effectiveBleMac.isNotBlank()) {
                    val devices = secureStorage.getDevices().toMutableList()
                    val idx = devices.indexOfFirst { it.bleMac == effectiveBleMac }
                    if (idx >= 0) {
                        devices[idx] = devices[idx].copy(mqttCredential = null)
                        secureStorage.saveDevices(devices)
                        onDevicesChanged()
                        Timber.w("connectMqtt: saved credential expired/invalid, cleared for %s", effectiveBleMac)
                    }
                }
                Timber.w("connectMqtt: MQTT connect failed: %s", err?.message)
                Result.failure(err ?: Exception("MQTT 连接失败"))
            }
        } catch (e: Exception) {
            Timber.e(e, "connectMqtt unexpected exception")
            Result.failure(Exception("MQTT 连接异常: ${e.localizedMessage ?: e.javaClass.simpleName}"))
        }
    }

    suspend fun reconnectDevice(
        bleMac: String,
        getDeviceWifiCredential: (String) -> Pair<String, String>?,
        forceFullReconnection: Boolean = false,
        onStep: ((ReconnectionStep, String?) -> Unit)? = null,
        overallTimeoutMs: Long = 60_000
    ) {
        // ponytail: 登出后不允许重连，即使 BLE 意外重连也跳过
        if (secureStorage.getJwtToken() == null) {
            Timber.w("reconnectDevice: not logged in, skipping reconnection for %s", bleMac)
            onStep?.invoke(ReconnectionStep.FAILED, "已退出登录")
            return
        }
        if (!forceFullReconnection) {
            if (mqttManager.connectionState.value == MqttConnectionState.CONNECTED) {
                Timber.i("startReconnection: MQTT already connected, skipping")
                return
            }
            if (bleManager.connectionState.value == BleConnectionState.CONNECTED) {
                Timber.i("startReconnection: BLE connected but MQTT lost, reconnecting MQTT only")
                reconnectMqttOnly(bleMac)
                return
            }
        }

        Timber.i("startReconnection: full reconnection sequence")
        onStep?.invoke(ReconnectionStep.BLE_CONNECTED, null)
        val ssidPwd = getDeviceWifiCredential(bleMac)
        if (ssidPwd == null) {
            Timber.w("startReconnection: no WiFi credential for %s", bleMac)
            onStep?.invoke(ReconnectionStep.FAILED, "未找到 WiFi 凭证")
            return
        }
        val (ssid, password) = ssidPwd
        try {
            withTimeout(overallTimeoutMs) {
                reconnectDeviceAndSendCtw7(bleMac, ssid, password, onStep)
            }
        } catch (_: TimeoutCancellationException) {
            Timber.w("startReconnection: overall timeout after %dms", overallTimeoutMs)
            onStep?.invoke(ReconnectionStep.FAILED, "重连超时（${overallTimeoutMs / 1000}秒）")
        }
    }

    private suspend fun reconnectMqttOnly(bleMac: String) {
        Timber.d("reconnectMqttOnly: mac=%s", bleMac)
        val savedMqtt = secureStorage.getDevices().find { it.bleMac == bleMac }?.mqttCredential
        if (savedMqtt == null) {
            Timber.w("reconnectMqttOnly: no saved credential, trying connectMqtt")
            connectMqtt(bleMac)
            return
        }
        Timber.d("reconnectMqttOnly: using saved credential")
        mqttManager.disconnect(timeoutMs = 2_000)
        val result = mqttManager.connect(savedMqtt, bleMac)
        if (result.isSuccess) {
            val devices = secureStorage.getDevices().toMutableList()
            val idx = devices.indexOfFirst { it.bleMac == bleMac }
            if (idx >= 0) {
                devices[idx] = devices[idx].copy(lastConnected = System.currentTimeMillis())
                secureStorage.saveDevices(devices)
            }
            secureStorage.saveCurrentDeviceMac(bleMac)
            onDevicesChanged()
            Timber.i("reconnectMqttOnly: MQTT reconnected successfully")
        } else {
            Timber.w("reconnectMqttOnly: failed: %s", result.exceptionOrNull()?.message)
            connectMqtt(bleMac)
        }
    }

    private suspend fun reconnectDeviceAndSendCtw7(
        bleMac: String,
        ssid: String,
        password: String,
        onStep: ((ReconnectionStep, String?) -> Unit)? = null
    ) {
        Timber.d("reconnectDeviceAndSendCtw7: mac=%s ssidLen=%d", bleMac, ssid.length)
        // 先检查是否有已保存的 MQTT 凭据
        val savedMqtt = secureStorage.getDevices().find { it.bleMac == bleMac }?.mqttCredential
        val hasSavedMqtt = savedMqtt != null

        if (!bleCommandSender.waitForBleReady()) {
            Timber.w("reconnectDeviceAndSendCtw7: BLE not ready, will try MQTT only")
            onStep?.invoke(ReconnectionStep.FAILED, "BLE 未就绪")
        } else {
            // 步骤1: 发送 cTW7（WiFi 重连 + MQTT 重连触发）
            onStep?.invoke(ReconnectionStep.SENDING_CTW7, null)
            Timber.d("reconnectDeviceAndSendCtw7: sending cTW7 (ssid=%s)", ssid)
            val ctw7Result = bleCommandSender.sendNetworkReconnect(ssid, password)
            if (ctw7Result.isFailure) {
                val errMsg = ctw7Result.exceptionOrNull()?.message ?: "设备未回复"
                Timber.w("reconnectDeviceAndSendCtw7: cTW7 failed: %s", errMsg)
                onStep?.invoke(ReconnectionStep.FAILED, "网络重连指令发送失败: $errMsg")
                return
            }

            // 步骤2: 仅在无已保存 MQTT 凭据时才下发 MQTT 服务器配置（cTW5）
            // 重连时设备已有 MQTT 服务器信息，cTW7 已触发 MQTT 重连，无需重复下发
            if (!hasSavedMqtt) {
                onStep?.invoke(ReconnectionStep.CONFIGURING_MQTT, null)
                val mqttHost = getSavedMqttHost()
                val mqttPort = getSavedMqttPort()
                if (mqttHost.isNotBlank()) {
                    Timber.d("reconnectDeviceAndSendCtw7: sending MQTT server %s:%d", mqttHost, mqttPort)
                    val mqttCfgResult = bleCommandSender.sendMqttServer(mqttHost, mqttPort)
                    if (mqttCfgResult.isFailure) {
                        Timber.w(
                            "reconnectDeviceAndSendCtw7: MQTT server config failed (continuing): %s",
                            mqttCfgResult.exceptionOrNull()?.message
                        )
                    }
                } else {
                    Timber.w("reconnectDeviceAndSendCtw7: MQTT host not configured, skipping")
                }
            } else {
                Timber.d("reconnectDeviceAndSendCtw7: saved MQTT credential exists, skipping MQTT server config")
            }
        }

        onStep?.invoke(ReconnectionStep.CONNECTING_MQTT, null)
        Timber.d("reconnectDeviceAndSendCtw7: establishing Android MQTT connection for %s", bleMac)
        Timber.d(
            "reconnectDeviceAndSendCtw7: saved mqttCredential=%s",
            if (savedMqtt != null) "exists" else "null"
        )

        // MQTT 已连接时不断开，避免不必要的通道切换
        if (mqttManager.connectionState.value != MqttConnectionState.CONNECTED) {
            mqttManager.disconnect(timeoutMs = 3_000)
        }

        // ponytail: MQTT 连接重试循环，由 reconnectDevice() 的 withTimeout(60s) 控制总限时
        var attempt = 0
        var lastErr: String? = null
        while (true) {
            attempt++
            val result = if (savedMqtt != null && attempt == 1) {
                Timber.d("reconnectDeviceAndSendCtw7: attempt %d using saved credential", attempt)
                mqttManager.connect(savedMqtt, bleMac).map { }
            } else {
                Timber.d("reconnectDeviceAndSendCtw7: attempt %d using connectMqtt flow", attempt)
                connectMqtt(bleMac).map { }
            }
            if (result.isSuccess) {
                if (savedMqtt != null && attempt == 1) {
                    secureStorage.saveCurrentDeviceMac(bleMac)
                    Timber.i("reconnectDeviceAndSendCtw7: Android MQTT connected via saved credential")
                }
                // 等待设备上报 online（最长 10 秒），确保 ESP32 已恢复 MQTT
                onStep?.invoke(ReconnectionStep.CONNECTING_MQTT, "等待设备上线")
                val online = withTimeoutOrNull(10_000L) {
                    mqttManager.deviceOnline.first { it }
                }
                if (online != true) {
                    Timber.w("reconnectDeviceAndSendCtw7: device did not come online within 10s")
                    onStep?.invoke(ReconnectionStep.FAILED, "设备上线超时（10秒）")
                    return
                }
                Timber.i("reconnectDeviceAndSendCtw7: device is online")
                onStep?.invoke(ReconnectionStep.COMPLETED, null)
                break
            }
            lastErr = result.exceptionOrNull()?.message ?: "未知错误"
            Timber.w("reconnectDeviceAndSendCtw7: MQTT attempt %d failed: %s, retrying in 5s", attempt, lastErr)
            onStep?.invoke(ReconnectionStep.CONNECTING_MQTT, "第${attempt}次失败: $lastErr")
            delay(5_000)
        }
    }
}