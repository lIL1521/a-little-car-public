package com.carcontrol.app.domain.usecase

import com.carcontrol.app.willdo.data.local.SecureStorage
import javax.inject.Inject

class SettingsUseCase @Inject constructor(
    private val storage: SecureStorage
) {
    fun getMqttKeepAlive(): Int = storage.getMqttKeepalive()

    fun setMqttKeepAlive(seconds: Int) {
        storage.saveMqttKeepalive(seconds)
    }

    fun getBleSpeedLimit(): Int = storage.getBleSpeedLimit()

    fun setBleSpeedLimit(percent: Int) {
        storage.saveBleSpeedLimit(percent)
    }

    fun getSpeechApi(): String = storage.getSpeechApi().orEmpty()

    fun getLlmApi(): String = storage.getLlmApi().orEmpty()

    fun getLlmPrompt(): String = storage.getLlmPrompt().orEmpty()

    // ── 危险操作 ──

    fun clearNetworkConfig() {
        storage.clearNetworkConfig()
    }

    fun clearAll() {
        storage.clearAll()
    }

    fun clearTotpSecret() {
        storage.clearTotpSecret()
    }
}
