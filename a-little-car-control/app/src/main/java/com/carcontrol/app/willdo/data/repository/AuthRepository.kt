package com.carcontrol.app.willdo.data.repository

import com.carcontrol.app.willdo.data.local.SecureStorage
import com.carcontrol.app.willdo.data.local.ServerConfigDao
import com.carcontrol.app.willdo.data.model.LoginRequest
import com.carcontrol.app.willdo.data.model.LoginResponse
import com.carcontrol.app.willdo.data.model.MqttCredential
import com.carcontrol.app.willdo.data.remote.ApiService
import timber.log.Timber
import javax.inject.Inject
import javax.inject.Singleton

@Singleton
class AuthRepository @Inject constructor(
    private val api: ApiService,
    private val storage: SecureStorage,
    private val deviceRepository: DeviceRepository,
    private val serverConfigDao: ServerConfigDao
) {

    val isLoggedIn: Boolean
        get() = storage.getJwtToken() != null

    val username: String?
        get() = storage.getUsername()

    /**
     * 登录：返回 JWT token 和默认 MQTT Broker
     */
    suspend fun login(username: String, password: String): Result<LoginResponse> {
        return try {
            val response = api.login(LoginRequest(username, password))
            if (response.isSuccessful) {
                val body = response.body()!!
                storage.saveJwtToken(body.token)
                storage.saveUsername(username)
                storage.savePassword(password)  // 保存密码用于自动重新登录
                body.mqttBroker?.let { storage.saveDefaultMqttBroker(it) }
                Timber.i("Login successful for user: ${sanitized(username)}")
                Result.success(body)
            } else {
                val errorMsg = when (response.code()) {
                    429 -> "多次失败，请稍后再试"
                    401 -> "用户名或密码错误"
                    else -> "登录失败 (${response.code()})"
                }
                Timber.w("Login failed: $errorMsg")
                Result.failure(Exception(errorMsg))
            }
        } catch (e: Exception) {
            Timber.e(e, "Login network error")
            Result.failure(Exception("网络错误: ${e.localizedMessage}"))
        }
    }

    /**
     * 获取 MQTT 独立凭证
     */
    suspend fun getMqttCredential(forceRefresh: Boolean = false): Result<MqttCredential> {
        return try {
            // 非强制刷新时，尝试使用缓存
            if (!forceRefresh) {
                val devices = storage.getDevices()
                val currentMac = storage.getCurrentDeviceMac()
                val currentDevice = devices.find { it.bleMac == currentMac }
                currentDevice?.mqttCredential?.let {
                    Timber.d("getMqttCredential: using cached credential for mac=%s", currentMac)
                    return Result.success(it)
                }
            }

            // 检查 JWT 是否存在，不存在则引导重新登录
            if (storage.getJwtToken() == null) {
                Timber.w("getMqttCredential: JWT token is null, cannot fetch credential")
                return Result.failure(Exception("登录已过期，请重新登录"))
            }

            Timber.d("getMqttCredential: fetching from API (forceRefresh=%s)", forceRefresh)
            val response = api.getMqttCredential()

            if (response.isSuccessful) {
                val body = response.body()
                if (body == null) {
                    Timber.e("getMqttCredential: response body is null")
                    return Result.failure(Exception("服务器返回为空"))
                }
                val credential = MqttCredential(
                    clientId = body.clientId,
                    password = body.password,
                    brokerUrl = body.brokerUrl
                )
                // 持久化到当前设备，下次可直接使用缓存
                val currentMac = storage.getCurrentDeviceMac()
                if (!currentMac.isNullOrBlank()) {
                    deviceRepository.updateDeviceCredential(currentMac, credential)
                }
                Timber.i("MQTT credential obtained: client=${sanitized(body.clientId)}")
                Result.success(credential)
            } else {
                val code = response.code()
                Timber.w("getMqttCredential: HTTP %d", code)
                if (code == 401) {
                    // JWT 已失效，清除后提示重新登录
                    storage.clearJwtToken()
                    Result.failure(Exception("登录已过期，请重新登录"))
                } else {
                    Result.failure(Exception("获取凭证失败 ($code)"))
                }
            }
        } catch (e: Exception) {
            Timber.e(e, "Get MQTT credential error")
            Result.failure(Exception("网络错误: ${e.localizedMessage}"))
        }
    }

    /**
     * 登出：清除凭证并通知服务端
     */
    suspend fun logout(): Result<Unit> {
        return try {
            // 尝试使服务端凭证失效
            runCatching { api.deleteMqttCredential() }
            // 清除所有认证凭证，防止自动重连/自动重新登录
            storage.clearJwtToken()
            storage.clearUsername()
            storage.clearPassword()
            // 清除所有设备的 MQTT 凭据，防止 MqttReconnectManager 使用旧凭据重连
            val devices = storage.getDevices().map { it.copy(mqttCredential = null) }
            storage.saveDevices(devices)
            // 清空 Room 服务器配置表（登出后旧配置不应残留）
            serverConfigDao.deleteAll()
            // ponytail: TOTP 密钥是设备配对凭证，不应随登出清除，用户可通过设置页单独重置
            Timber.i("Logout successful")
            Result.success(Unit)
        } catch (e: Exception) {
            // 即使服务端调用失败，也清除本地凭证
            storage.clearJwtToken()
            storage.clearUsername()
            storage.clearPassword()
            val devices = storage.getDevices().map { it.copy(mqttCredential = null) }
            storage.saveDevices(devices)
            Result.success(Unit)
        }
    }

    /**
     * 解除设备配对：通知服务端删除设备绑定关系
     */
    suspend fun unpairDevice(bleMac: String): Result<Unit> {
        return try {
            val response = api.unpairDevice(bleMac)
            if (response.isSuccessful) {
                Timber.i("Device unpaired on server: mac=%s", sanitized(bleMac))
                Result.success(Unit)
            } else {
                Timber.w("Unpair device HTTP %d: mac=%s", response.code(), sanitized(bleMac))
                Result.failure(Exception("解除配对失败 (${response.code()})"))
            }
        } catch (e: Exception) {
            Timber.e(e, "Unpair device network error")
            Result.failure(Exception("网络错误: ${e.localizedMessage}"))
        }
    }

    private fun sanitized(text: String): String {
        return if (text.length <= 3) "***" else text.take(2) + "***"
    }
}