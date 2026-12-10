package com.carcontrol.app.ui.viewmodel

import android.content.Context
import com.carcontrol.app.willdo.ble.BleCommandSender
import com.carcontrol.app.willdo.data.local.SecureStorage
import com.carcontrol.app.willdo.data.local.ServerUrlProvider
import com.carcontrol.app.willdo.data.model.CarDevice
import com.carcontrol.app.willdo.data.repository.AuthRepository
import okhttp3.HttpUrl.Companion.toHttpUrl
import timber.log.Timber

class HomeDeviceCoordinator(
    private val secureStorage: SecureStorage,
    private val authRepository: AuthRepository,
    private val bleCommandSender: BleCommandSender,
    private val serverUrlProvider: ServerUrlProvider,
    context: Context,
    private val onDevicesChanged: () -> Unit,
) {
    private val appConfigPrefs = context.getSharedPreferences("app_config", Context.MODE_PRIVATE)

    val savedUsername: String get() = secureStorage.getUsername() ?: ""
    val savedPassword: String get() = secureStorage.getPassword() ?: ""
    val isLoggedIn: Boolean get() = secureStorage.getJwtToken() != null
    val savedTotpSecret: String get() = secureStorage.getTotpSecret() ?: ""

    val savedServerHost: String get() {
        val parsed = runCatching { serverUrlProvider.getRaw().toHttpUrl() }.getOrNull()
        return parsed?.host ?: ""
    }

    val savedServerPort: Int get() {
        val parsed = runCatching { serverUrlProvider.getRaw().toHttpUrl() }.getOrNull()
        return parsed?.port ?: 443
    }

    val savedMqttHost: String get() {
        val raw = appConfigPrefs.getString("mqtt_address", "") ?: ""
        return raw.replace("^mqtts?://".toRegex(), "")
    }

    val savedMqttPort: Int get() {
        val portStr = appConfigPrefs.getString("mqtt_port", "") ?: ""
        return portStr.toIntOrNull() ?: 1883
    }

    suspend fun login(username: String, password: String): Result<Unit> {
        return authRepository.login(username, password).map { }
    }

    suspend fun provisionDevice(ssid: String, password: String): Result<Unit> {
        Timber.d("HomeDeviceCoordinator.provisionDevice: ssidLen=%d pwdLen=%d", ssid.length, password.length)
        return bleCommandSender.configureWifi(ssid, password)
    }

    suspend fun sendServerUrl(host: String, port: String): Result<Unit> {
        val portNum = port.toIntOrNull() ?: 8080
        Timber.d("HomeDeviceCoordinator.sendServerUrl: host=%s port=%s", host, port)
        val result = bleCommandSender.configureServerUrl(host, portNum)
        if (result.isSuccess) {
            serverUrlProvider.update(host, port)
            serverUrlProvider.tlsFallbackToHttp = false
            serverUrlProvider.reload()
        }
        return result
    }

    suspend fun sendAuthTotp(account: String, totp: String): Result<Unit> {
        Timber.d("HomeDeviceCoordinator.sendAuthTotp: account=%s totpLen=%d", account, totp.length)
        return bleCommandSender.sendAuthTotp(account, totp)
    }

    suspend fun sendMqttServer(host: String, port: String): Result<Unit> {
        val portNum = port.toIntOrNull() ?: 8080
        Timber.d("HomeDeviceCoordinator.sendMqttServer: host=%s port=%d", host, portNum)
        return bleCommandSender.sendMqttServer(host, portNum)
    }

    fun saveDeviceAfterProvision(bleMac: String, name: String, ssid: String, password: String) {
        val existingCredential = secureStorage.getDevices()
            .find { it.bleMac == bleMac }
            ?.mqttCredential
        val device = CarDevice(
            bleMac = bleMac,
            alias = name.ifBlank { bleMac },
            wifiSsid = ssid,
            wifiPassword = password,
            mqttCredential = existingCredential,
            lastConnected = System.currentTimeMillis()
        )
        secureStorage.addDevice(device)
        secureStorage.saveCurrentDeviceMac(bleMac)
        onDevicesChanged()
        Timber.d(
            "Device saved after provision: mac=%s name=%s mqttCredential=%s",
            bleMac,
            name,
            if (existingCredential != null) "present" else "null"
        )
    }

    fun getDeviceWifiCredential(bleMac: String): Pair<String, String>? {
        val device = secureStorage.getDevices().find { it.bleMac == bleMac }
        val ssid = device?.wifiSsid
        val password = device?.wifiPassword
        return if (ssid != null && password != null) ssid to password else null
    }

    fun hasSavedMqttCredential(bleMac: String): Boolean {
        if (bleMac.isBlank()) return false
        return secureStorage.getDevices().find { it.bleMac == bleMac }?.mqttCredential != null
    }

    suspend fun clearDeviceForRepair(bleMac: String, isBleConnected: Boolean): Result<Unit> {
        // 1. 通知服务端解除配对关系
        val result = authRepository.unpairDevice(bleMac)
        if (result.isFailure) {
            Timber.w("Device unpair API failed: mac=%s err=%s", bleMac, result.exceptionOrNull()?.message)
            return Result.failure(result.exceptionOrNull() ?: Exception("解除配对失败"))
        }

        // 2. BLE 已连接时，向设备发送终止配对指令（当前预留，暂不实际发送）
        if (isBleConnected) {
            bleCommandSender.sendUnpair()
        }

        // 3. 清除本地存储
        secureStorage.removeDevice(bleMac)
        if (secureStorage.getCurrentDeviceMac() == bleMac) {
            secureStorage.saveCurrentDeviceMac("")
        }
        onDevicesChanged()
        Timber.d("Device cleared for repair: mac=%s bleConnected=%s", bleMac, isBleConnected)
        return Result.success(Unit)
    }
}