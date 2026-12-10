// @file:Suppress("DEPRECATION"): androidx.security.crypto 将 EncryptedSharedPreferences/MasterKey
// 标为弃用但无就地替代（官方建议迁移 DataStore，属独立改造项）；本项目有意使用，压制告警。
@file:Suppress("DEPRECATION")

package com.carcontrol.app.willdo.data.local

import android.content.Context
import android.content.SharedPreferences
import androidx.core.content.edit
import androidx.security.crypto.EncryptedSharedPreferences
import androidx.security.crypto.MasterKey
import com.carcontrol.app.willdo.data.model.CarDevice
import com.google.gson.Gson
import com.google.gson.reflect.TypeToken
import dagger.hilt.android.qualifiers.ApplicationContext
import javax.inject.Inject
import javax.inject.Singleton

@Singleton
class SecureStorage @Inject constructor(
    @param:ApplicationContext private val context: Context
) {
    private val masterKey = MasterKey.Builder(context)
        .setKeyScheme(MasterKey.KeyScheme.AES256_GCM)
        .build()

    private val prefs: SharedPreferences = EncryptedSharedPreferences.create(
        context,
        "car_control_secure_prefs",
        masterKey,
        EncryptedSharedPreferences.PrefKeyEncryptionScheme.AES256_SIV,
        EncryptedSharedPreferences.PrefValueEncryptionScheme.AES256_GCM
    )

    private val gson = Gson()

    // ── JWT ──────────────────────────────────────────────

    fun saveJwtToken(token: String) {
        prefs.edit { putString(KEY_JWT, token) }
    }

    fun getJwtToken(): String? = prefs.getString(KEY_JWT, null)

    fun clearJwtToken() {
        prefs.edit { remove(KEY_JWT) }
    }

    // ── 用户名 ──────────────────────────────────────────

    fun saveUsername(username: String) {
        prefs.edit { putString(KEY_USERNAME, username) }
    }

    fun getUsername(): String? = prefs.getString(KEY_USERNAME, null)

    fun clearUsername() {
        prefs.edit { remove(KEY_USERNAME) }
    }

    // ── 密码（安全存储，用于自动重新登录） ──────────

    fun savePassword(password: String) {
        prefs.edit { putString(KEY_PASSWORD, password) }
    }

    fun getPassword(): String? = prefs.getString(KEY_PASSWORD, null)

    fun clearPassword() {
        prefs.edit { remove(KEY_PASSWORD) }
    }

    // ── TOTP Secret ────────────────────────────────────

    fun getTotpSecret(): String? = prefs.getString(KEY_TOTP_SECRET, null)

    fun clearTotpSecret() {
        prefs.edit { remove(KEY_TOTP_SECRET) }
    }

    // ── MQTT Broker（登录时返回） ──────────────────────

    fun saveDefaultMqttBroker(broker: String) {
        prefs.edit { putString(KEY_DEFAULT_BROKER, broker) }
    }

    // ── 设备列表 ───────────────────────────────────────

    fun saveDevices(devices: List<CarDevice>) {
        prefs.edit { putString(KEY_DEVICES, gson.toJson(devices)) }
    }

    fun getDevices(): List<CarDevice> {
        val json = prefs.getString(KEY_DEVICES, null) ?: return emptyList()
        val type = object : TypeToken<List<CarDevice>>() {}.type
        return try {
            gson.fromJson(json, type)
        } catch (_: Exception) {
            emptyList()
        }
    }

    fun addDevice(device: CarDevice) {
        val devices = getDevices().toMutableList()
        val idx = devices.indexOfFirst { it.bleMac == device.bleMac }
        if (idx >= 0) devices[idx] = device else devices.add(device)
        saveDevices(devices)
    }

    fun removeDevice(bleMac: String) {
        val devices = getDevices().filter { it.bleMac != bleMac }
        saveDevices(devices)
    }

    // ── 当前设备 ───────────────────────────────────────

    fun saveCurrentDeviceMac(mac: String) {
        prefs.edit { putString(KEY_CURRENT_DEVICE, mac) }
    }

    fun getCurrentDeviceMac(): String? = prefs.getString(KEY_CURRENT_DEVICE, null)

    // ── 设置 ───────────────────────────────────────────

    fun saveMqttKeepalive(seconds: Int) {
        prefs.edit { putInt(KEY_KEEPALIVE, seconds) }
    }

    fun getMqttKeepalive(): Int = prefs.getInt(KEY_KEEPALIVE, 20)

    fun saveBleSpeedLimit(percent: Int) {
        prefs.edit { putInt(KEY_BLE_LIMIT, percent) }
    }

    fun getBleSpeedLimit(): Int = prefs.getInt(KEY_BLE_LIMIT, 30)

    fun getSpeechApi(): String? = prefs.getString(KEY_SPEECH_API, null)

    fun getLlmApi(): String? = prefs.getString(KEY_LLM_API, null)

    fun getLlmPrompt(): String? = prefs.getString(KEY_LLM_PROMPT, null)

    fun clearNetworkConfig() {
        prefs.edit {
            remove(KEY_DEFAULT_BROKER)
            remove(KEY_DEVICES)
            remove(KEY_CURRENT_DEVICE)
        }
    }

    // ── 清除全部 ──────────────────────────────────────

    fun clearAll() {
        prefs.edit { clear() }
    }

    companion object {
        private const val KEY_JWT = "jwt_token"
        private const val KEY_USERNAME = "username"
        private const val KEY_PASSWORD = "password"
        private const val KEY_TOTP_SECRET = "totp_secret"
        private const val KEY_DEFAULT_BROKER = "default_mqtt_broker"
        private const val KEY_DEVICES = "devices"
        private const val KEY_CURRENT_DEVICE = "current_device_mac"
        private const val KEY_KEEPALIVE = "mqtt_keepalive"
        private const val KEY_BLE_LIMIT = "ble_speed_limit"
        private const val KEY_SPEECH_API = "speech_api"
        private const val KEY_LLM_API = "llm_api"
        private const val KEY_LLM_PROMPT = "llm_prompt"
    }
}