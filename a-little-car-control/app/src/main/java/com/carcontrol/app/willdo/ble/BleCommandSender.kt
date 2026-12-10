package com.carcontrol.app.willdo.ble

import com.carcontrol.app.willdo.data.model.BleProtocol
import kotlinx.coroutines.delay
import timber.log.Timber
import javax.inject.Inject
import javax.inject.Singleton

@Singleton
class BleCommandSender @Inject constructor(
    private val bleManager: BleManager
) {
    /**
     * 等待 BLE 就绪（已连接 + GATT 服务已发现，最多等 connectTimeoutMs 毫秒）
     */
    suspend fun waitForBleReady(connectTimeoutMs: Long = 10_000): Boolean {
        val start = System.currentTimeMillis()
        while (!bleManager.isReady()) {
            if (System.currentTimeMillis() - start > connectTimeoutMs) {
                Timber.w("waitForBleReady: timeout after ${connectTimeoutMs}ms (state=%s)",
                    bleManager.connectionState.value)
                return false
            }
            delay(200)
        }
        Timber.d("waitForBleReady: BLE ready after ${System.currentTimeMillis() - start}ms")
        return true
    }

    /**
     * 发送 WiFi 配置到 ESP32（发送即返回，不等待响应）
     */
    suspend fun configureWifi(
        ssid: String,
        password: String,
        maxRetries: Int = 3
    ): Result<Unit> {
        Timber.d("configureWifi start: ssidLen=%d pwdLen=%d", ssid.length, password.length)
        if (!waitForBleReady()) {
            return Result.failure(Exception("BLE 未连接，请先连接设备"))
        }
        repeat(maxRetries) { attempt ->
            Timber.d("configureWifi attempt ${attempt + 1}: sending")
            val sent = bleManager.sendWifiConfig(ssid, password)
            if (sent) {
                Timber.i("WiFi config sent (attempt ${attempt + 1})")
                return Result.success(Unit)
            }
            Timber.w("WiFi config attempt ${attempt + 1}: send failed")
            if (attempt < maxRetries - 1) delay(500)
        }
        return Result.failure(Exception("WiFi 配置发送失败"))
    }

    /**
     * 发送服务器地址到 ESP32，等待设备确认后返回
     * 超时或失败后自动断开 BLE 连接
     */
    suspend fun configureServerUrl(
        host: String,
        port: Int,
        maxRetries: Int = 3,
        timeoutMs: Long = 15_000
    ): Result<Unit> {
        Timber.d("configureServerUrl start: host=%s port=%d", host, port)
        if (!waitForBleReady()) {
            return Result.failure(Exception("BLE 未连接，请先连接设备"))
        }
        repeat(maxRetries) { attempt ->
            try {
                Timber.d("configureServerUrl attempt ${attempt + 1}: sending")
                val sent = bleManager.sendServerUrl(host, port)
                if (!sent) {
                    Timber.w("configureServerUrl attempt ${attempt + 1}: send failed")
                    if (attempt < maxRetries - 1) delay(500)
                    return@repeat
                }
                Timber.i("Server URL sent, waiting for ESP32 response...")
                // 等待 ESP32 回复确认（最长 timeoutMs 毫秒）
                bleManager.awaitNextResponse(timeoutMs)
                Timber.i("Server URL acknowledged by ESP32 (attempt ${attempt + 1})")
                return Result.success(Unit)
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Exception) {
                Timber.w("configureServerUrl attempt ${attempt + 1} failed: ${e.message}")
            }
            if (attempt < maxRetries - 1) delay(1000L * (attempt + 1))
        }
        // 所有重试均失败，自动断开 BLE 连接
        Timber.w("configureServerUrl: all $maxRetries attempts failed, disconnecting BLE")
        bleManager.disconnect()
        return Result.failure(Exception("服务器地址发送失败（设备未回复 cTW-received），BLE 已断开。请确保设备在配网模式并重试"))
    }

    /**
     * 发送 cTW5 认证+TOTP，等待设备回复 cTW-received
     * 超时或失败后自动断开 BLE 连接
     */
    suspend fun sendAuthTotp(
        account: String,
        totp: String,
        maxRetries: Int = 3,
        timeoutMs: Long = 15_000
    ): Result<Unit> {
        Timber.d("sendAuthTotp start: account=%s totpLen=%d", account, totp.length)
        if (!waitForBleReady()) {
            return Result.failure(Exception("BLE 未连接，请先连接设备"))
        }
        repeat(maxRetries) { attempt ->
            try {
                val sent = bleManager.sendAuthTotp(account, totp)
                if (!sent) {
                    Timber.w("sendAuthTotp attempt ${attempt + 1}: send failed")
                    if (attempt < maxRetries - 1) delay(500)
                    return@repeat
                }
                Timber.i("cTW5 sent, waiting for cTW-received (attempt ${attempt + 1})")
                // 等待设备回复 cTW-received（最长 timeoutMs 毫秒）
                bleManager.awaitNextResponse(timeoutMs)
                Timber.i("cTW-received acknowledged (attempt ${attempt + 1})")
                return Result.success(Unit)
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Exception) {
                Timber.w("sendAuthTotp attempt ${attempt + 1} failed: ${e.message}")
            }
            if (attempt < maxRetries - 1) delay(1000L * (attempt + 1))
        }
        // 所有重试均失败，自动断开 BLE 连接
        Timber.w("sendAuthTotp: all $maxRetries attempts failed, disconnecting BLE")
        bleManager.disconnect()
        return Result.failure(Exception("cTW5 认证下发失败（设备未回复 cTW-received），BLE 已断开"))
    }

    /**
     * 发送 MQTT 服务器配置，等待设备回复 cTW-received
     * 超时或失败后自动断开 BLE 连接
     */
    suspend fun sendMqttServer(
        host: String,
        port: Int,
        maxRetries: Int = 1,
        timeoutMs: Long = 15_000
    ): Result<Unit> {
        Timber.d("sendMqttServer start: host=%s port=%d", host, port)
        if (!waitForBleReady()) {
            return Result.failure(Exception("BLE 未连接，请先连接设备"))
        }
        repeat(maxRetries) { attempt ->
            try {
                val sent = bleManager.sendMqttServer(host, port)
                if (!sent) {
                    Timber.w("sendMqttServer attempt ${attempt + 1}: send failed")
                    if (attempt < maxRetries - 1) delay(500)
                    return@repeat
                }
                Timber.i("MQTT server config sent, waiting for cTW-received (attempt ${attempt + 1})")
                bleManager.awaitNextResponse(timeoutMs)
                Timber.i("cTW-received for MQTT config acknowledged (attempt ${attempt + 1})")
                return Result.success(Unit)
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Exception) {
                Timber.w("sendMqttServer attempt ${attempt + 1} failed: ${e.message}")
            }
            if (attempt < maxRetries - 1) delay(1000L * (attempt + 1))
        }
        // 所有重试均失败，自动断开 BLE 连接
        Timber.w("sendMqttServer: all $maxRetries attempts failed, disconnecting BLE")
        bleManager.disconnect()
        return Result.failure(Exception("MQTT 服务器配置下发失败（设备未回复 cTW-received），BLE 已断开"))
    }

    /**
     * 发送网络重连指令（cTW7），触发 ESP32 使用已有凭证连接 WiFi 并恢复 MQTT
     * 发送后等待设备回复 cTW-received 确认
     */
    suspend fun sendNetworkReconnect(
        ssid: String,
        password: String,
        maxRetries: Int = 3,
        timeoutMs: Long = 15_000
    ): Result<Unit> {
        Timber.d("sendNetworkReconnect start: ssidLen=%d", ssid.length)
        if (!waitForBleReady()) {
            return Result.failure(Exception("BLE 未连接，请先连接设备"))
        }
        repeat(maxRetries) { attempt ->
            try {
                val sent = bleManager.sendNetworkReconnect(ssid, password)
                if (!sent) {
                    Timber.w("sendNetworkReconnect attempt ${attempt + 1}: send failed")
                    if (attempt < maxRetries - 1) delay(500)
                    return@repeat
                }
                Timber.i("cTW7 sent, waiting for cTW-received (attempt ${attempt + 1})")
                bleManager.awaitNextResponse(timeoutMs)
                Timber.i("cTW-received for network reconnect acknowledged (attempt ${attempt + 1})")
                return Result.success(Unit)
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Exception) {
                if (e is java.util.concurrent.TimeoutException) {
                    Timber.w("sendNetworkReconnect attempt ${attempt + 1}: timeout waiting for response")
                } else {
                    Timber.w("sendNetworkReconnect attempt ${attempt + 1} failed: ${e.message}")
                }
            }
            if (attempt < maxRetries - 1) delay(1000L * (attempt + 1))
        }
        // 所有重试均失败，断开 BLE 让下次重连走完整重新扫描的流程
        Timber.w("sendNetworkReconnect: all $maxRetries attempts failed, disconnecting BLE")
        bleManager.disconnect()
        return Result.failure(Exception("网络重连指令发送失败（设备未回复），BLE 已断开"))
    }

    /**
     * 配对指令
     * @param maxRetries 最大重试次数（默认 3）
     * @param timeoutMs 单次超时（默认 30 秒）
     */
    suspend fun pairDevice(
        username: String,
        otp: String,
        maxRetries: Int = 3,
        timeoutMs: Long = 30_000
    ): Result<Unit> {
        repeat(maxRetries) { attempt ->
            try {
                val sent = bleManager.sendPair(username, otp)
                if (!sent) return@repeat

                // 等待配对响应 (0x81) 并解析错误码
                val response = bleManager.awaitNextResponse(timeoutMs)
                val respType = response.getOrNull(0) ?: 0
                if (respType == BleProtocol.RESP_PAIR_RESULT.toInt().toByte()) {
                    val errorCode = response.getOrNull(2) ?: 0
                    if (errorCode == 0.toByte()) {
                        Timber.i("Pair successful (attempt ${attempt + 1})")
                        return Result.success(Unit)
                    }
                    val errorMsg = BleProtocol.pairErrorCodeToString(errorCode)
                    Timber.w("Pair attempt ${attempt + 1} failed: $errorMsg")
                    return Result.failure(Exception(errorMsg))
                }
                Timber.w("Pair attempt ${attempt + 1}: unexpected response type 0x%02x", respType)
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Exception) {
                Timber.w("Pair attempt ${attempt + 1} failed: ${e.message}")
            }
            if (attempt < maxRetries - 1) delay(1000L * (attempt + 1))
        }
        return Result.failure(Exception("配对失败，已重试 $maxRetries 次"))
    }

    /**
     * 发送终止配对指令（预留，当前暂不通过 BLE 发送任何内容）
     * ponytail: 待 ESP32 固件支持 CMD_UNPAIR 后启用实际发送逻辑
     */
    fun sendUnpair() {
        Timber.d("sendUnpair: stub — BLE unpair command not yet implemented")
        // 后续启用时:
        // if (!waitForBleReady()) return
        // val sent = bleManager.sendUnpair()
        // Timber.i("Unpair command sent: %s", if (sent) "ok" else "fail")
    }
}