package com.carcontrol.app.ui.viewmodel

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.carcontrol.app.domain.usecase.AuthSessionUseCase
import com.carcontrol.app.domain.usecase.LoginUseCase
import com.carcontrol.app.domain.usecase.LogoutUseCase
import com.carcontrol.app.domain.usecase.SettingsUseCase
import com.carcontrol.app.willdo.ble.BleManager
import com.carcontrol.app.willdo.data.model.ChannelState
import com.carcontrol.app.willdo.data.model.MqttConnectionState
import com.carcontrol.app.willdo.domain.DualChannelController
import com.carcontrol.app.willdo.mqtt.MqttManager
import dagger.hilt.android.lifecycle.HiltViewModel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.launch
import timber.log.Timber
import javax.inject.Inject

/**
 * 登录状态
 */
sealed class LoginUiState {
    data object Idle : LoginUiState()
    data object Loading : LoginUiState()
    data class Success(val username: String) : LoginUiState()
    data class Error(val message: String) : LoginUiState()
}

@HiltViewModel
class SettingsViewModel @Inject constructor(
    private val authSessionUseCase: AuthSessionUseCase,
    private val loginUseCase: LoginUseCase,
    private val logoutUseCase: LogoutUseCase,
    private val settingsUseCase: SettingsUseCase,
    private val mqttManager: MqttManager,
    private val channelController: DualChannelController,
    private val bleManager: BleManager
) : ViewModel() {

    private val _isLoggedIn = MutableStateFlow(authSessionUseCase.isLoggedIn())
    val isLoggedIn: StateFlow<Boolean> = _isLoggedIn.asStateFlow()

    private val _displayName = MutableStateFlow(resolveDisplayName())
    val displayName: StateFlow<String> = _displayName.asStateFlow()

    private val _loginState = MutableStateFlow<LoginUiState>(LoginUiState.Idle)
    val loginState: StateFlow<LoginUiState> = _loginState.asStateFlow()

    private val _mqttKeepAlive = MutableStateFlow(settingsUseCase.getMqttKeepAlive())
    val mqttKeepAlive: StateFlow<Int> = _mqttKeepAlive.asStateFlow()

    private val _bleSpeedLimit = MutableStateFlow(settingsUseCase.getBleSpeedLimit())
    val bleSpeedLimit: StateFlow<Int> = _bleSpeedLimit.asStateFlow()

    /** MQTT 或 BLE 任一通道已连接（可观察的 StateFlow） */
    val isMqttOrBleConnected: StateFlow<Boolean> = combine(
        mqttManager.connectionState,
        channelController.channelState
    ) { mqtt, channel ->
        mqtt == MqttConnectionState.CONNECTED || channel !is ChannelState.Offline
    }.stateIn(viewModelScope, SharingStarted.Eagerly, false)

    /** 登出结果一次性事件（UI 层收集后弹 Toast） */
    private val _logoutResult = MutableStateFlow<String?>(null)
    val logoutResult: StateFlow<String?> = _logoutResult.asStateFlow()

    private val _speechApi = MutableStateFlow(settingsUseCase.getSpeechApi())
    private val _llmApi = MutableStateFlow(settingsUseCase.getLlmApi())
    private val _llmPrompt = MutableStateFlow(settingsUseCase.getLlmPrompt())

    val isVoiceConfigured: StateFlow<Boolean> = _speechApi
        .map { it.isNotBlank() }
        .stateIn(viewModelScope, SharingStarted.Eagerly, _speechApi.value.isNotBlank())

    val isLlmConfigured: StateFlow<Boolean> = combine(_llmApi, _llmPrompt) { api, prompt ->
        api.isNotBlank() && prompt.isNotBlank()
    }.stateIn(
        viewModelScope,
        SharingStarted.Eagerly,
        _llmApi.value.isNotBlank() && _llmPrompt.value.isNotBlank()
    )

    fun login(username: String, password: String) {
        if (_loginState.value is LoginUiState.Loading) return
        _loginState.value = LoginUiState.Loading
        viewModelScope.launch {
            val result = loginUseCase(username, password)
            result.fold(
                onSuccess = {
                    refreshAuthState()
                    _loginState.value = LoginUiState.Success(username)
                },
                onFailure = { error ->
                    _loginState.value = LoginUiState.Error(error.message ?: "登录失败，请重试")
                }
            )
        }
    }

    fun resetLoginState() {
        _loginState.value = LoginUiState.Idle
    }

    fun logout() {
        // ponytail: 立即更新 UI，对话框关闭后不会短暂显示陈旧登录态
        _isLoggedIn.value = false
        _displayName.value = "未登录"
        viewModelScope.launch {
            try {
                // ponytail: 先阻止自动重连，再断开连接
                // 防止 MqttReconnectManager 在 MQTT 断开时抢先使用旧凭据重连
                channelController.blockMqttAutoReconnect()
                channelController.resetReconnect()
                // 清除手动通道覆盖（如曾切到 BLE），使通道状态恢复真实值，登出后不再显示已连接
                channelController.clearManualOverride()
                // 1. 发布 MQTT 登出通知（尽力发送，不阻塞后续流程）
                if (mqttManager.connectionState.value == MqttConnectionState.CONNECTED) {
                    mqttManager.publishLogout()
                }
                // 2. 断开 MQTT
                mqttManager.disconnect(timeoutMs = 3_000)
                // 3. 断开 BLE
                bleManager.disconnect()
                // 4. 清除登录凭证（JWT + 用户名密码 + 设备 MQTT 凭据）
                logoutUseCase()
                // 5. 二次确认 UI 状态
                refreshAuthState()
                _logoutResult.value = "已退出登录，连接已断开，凭证已清除"
                Timber.i("Logout complete: MQTT+BLE disconnected, credentials cleared")
            } catch (e: Exception) {
                // 即使某些步骤失败也尽可能清除本地凭证
                logoutUseCase()
                refreshAuthState()
                _logoutResult.value = "已退出登录（部分清理失败：${e.message}）"
                Timber.e(e, "Logout partial failure")
            }
        }
    }

    /** 消费登出结果（UI 层读取后重置，避免重复弹 Toast） */
    fun consumeLogoutResult() {
        _logoutResult.value = null
    }

    fun updateMqttKeepAlive(seconds: Int) {
        settingsUseCase.setMqttKeepAlive(seconds)
        _mqttKeepAlive.value = seconds
    }

    fun updateBleSpeedLimit(percent: Int) {
        settingsUseCase.setBleSpeedLimit(percent)
        _bleSpeedLimit.value = percent
    }

    /**
     * 从持久化存储重新加载语音/大模型配置
     * 供 ControlScreen 进入时调用，使 AppInfoDialog 的修改立即生效
     */
    fun refreshSpeechConfig() {
        _speechApi.value = settingsUseCase.getSpeechApi()
        _llmApi.value = settingsUseCase.getLlmApi()
        _llmPrompt.value = settingsUseCase.getLlmPrompt()
    }

    // ── 危险操作 ──────────────────────────────────────

    /**
     * 重置网络配置：清除 MQTT broker、设备列表、当前设备等信息
     */
    fun resetNetworkConfig() {
        settingsUseCase.clearNetworkConfig()
    }

    /**
     * 清除所有本地数据：清空所有持久化存储
     */
    fun clearAllData() {
        settingsUseCase.clearAll()
        _isLoggedIn.value = false
        _displayName.value = "未登录"
        _speechApi.value = ""
        _llmApi.value = ""
        _llmPrompt.value = ""
        _mqttKeepAlive.value = settingsUseCase.getMqttKeepAlive()
        _bleSpeedLimit.value = settingsUseCase.getBleSpeedLimit()
    }

    /**
     * 重置 OTP 密钥
     */
    fun resetOtp() {
        settingsUseCase.clearTotpSecret()
    }

    fun formatKeepAliveDisplay(seconds: Float): String = "${seconds.toInt()}秒"

    fun formatSpeedDisplay(percent: Float): String = "${percent.toInt()}%"

    val mqttKeepAliveRange: ClosedFloatingPointRange<Float> = 10f..120f

    val bleEmergencySpeedRange: ClosedFloatingPointRange<Float> = 10f..30f

    private fun refreshAuthState() {
        _isLoggedIn.value = authSessionUseCase.isLoggedIn()
        _displayName.value = resolveDisplayName()
    }

    private fun resolveDisplayName(): String {
        val username = authSessionUseCase.username()
        return when {
            username.isNullOrBlank() && authSessionUseCase.isLoggedIn() -> "已登录"
            username.isNullOrBlank() -> "未登录"
            else -> username
        }
    }
}
