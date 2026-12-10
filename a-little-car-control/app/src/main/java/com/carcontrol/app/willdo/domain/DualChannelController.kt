package com.carcontrol.app.willdo.domain

import com.carcontrol.app.willdo.ble.BleManager
import com.carcontrol.app.willdo.data.local.SecureStorage
import com.carcontrol.app.willdo.data.model.BleConnectionState
import com.carcontrol.app.willdo.data.model.ChannelState
import com.carcontrol.app.willdo.data.model.MqttConnectionState
import com.carcontrol.app.willdo.mqtt.MqttManager
import com.carcontrol.app.willdo.mqtt.MqttReconnectManager
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.launch
import timber.log.Timber
import javax.inject.Inject
import javax.inject.Singleton

@Singleton
class DualChannelController @Inject constructor(
    private val mqttManager: MqttManager,
    private val bleManager: BleManager,
    private val storage: SecureStorage
) {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)

    private val _channelState = MutableStateFlow<ChannelState>(ChannelState.Offline)
    val channelState: StateFlow<ChannelState> = _channelState.asStateFlow()

    private var manualOverride: ChannelState? = null

    /** 标记是否阻止 MQTT 自动重连（从设备列表进入控制页/切到 BLE/登出时设置） */
    private var _mqttReconnectBlocked = false

    /** 设置阻止 MQTT 自动重连（用户从设备列表单击"已连接"进入时调用） */
    fun blockMqttAutoReconnect() {
        _mqttReconnectBlocked = true
        Timber.d("MQTT auto reconnect blocked")
    }

    /** 清除阻止标记（用户手动单击 MQTT 重连时调用） */
    fun unblockMqttAutoReconnect() {
        _mqttReconnectBlocked = false
        Timber.d("MQTT auto reconnect unblocked")
    }

    /** MQTT 自动重连管理器（限制重连次数，防止风暴） */
    private val mqttReconnectManager = MqttReconnectManager(
        mqttManager = mqttManager,
        maxRetries = 5,
        retryDelayMs = 5_000
    )

    init {
        // 监听 MQTT 和 BLE 连接状态，自动触发通道切换
        scope.launch {
            combine(
                mqttManager.connectionState,
                bleManager.connectionState
            ) { mqtt, ble ->
                decideChannelState(mqtt, ble)
            }.collect { newState ->
                val targetState = manualOverride ?: newState
                if (targetState != _channelState.value) {
                    Timber.i("Channel state: ${_channelState.value} -> $targetState")
                    _channelState.value = ChannelState.Switching
                    notifyCarChannelSwitch(targetState)
                    _channelState.value = targetState
                }
            }
        }

        // 自动重连：通过 MqttReconnectManager 限制重连次数，避免手机休眠后反复无效重连
        mqttReconnectManager.start(scope) {
            autoReconnectMqtt()
        }
    }

    /**
     * 使用已保存凭据自动重连 MQTT
     * 注意：调用前必须先检查 MQTT 确已断开，避免与手动重连冲突
     * @return true 重连成功，false 重连失败或跳过
     */
    private suspend fun autoReconnectMqtt(): Boolean {
        // 用户从设备列表进入控制页/手动切到 BLE/登出时阻止自动重连，避免矛盾
        if (_mqttReconnectBlocked) {
            Timber.d("autoReconnectMqtt: skipped, blocked by navigation/BLE-switch/logout")
            return false
        }

        val currentMac = storage.getCurrentDeviceMac()
        if (currentMac.isNullOrBlank()) {
            Timber.w("autoReconnectMqtt: no current device mac")
            return false
        }
        val savedCred = storage.getDevices()
            .find { it.bleMac == currentMac }
            ?.mqttCredential
        if (savedCred == null) {
            Timber.w("autoReconnectMqtt: no saved mqtt credential for %s", currentMac)
            return false
        }

        // 再次确认 MQTT 仍处于断开状态（有可能已被手动重连）
        if (mqttManager.connectionState.value == MqttConnectionState.CONNECTED) {
            Timber.d("autoReconnectMqtt: already connected by other path, skipping")
            return true
        }

        Timber.d("autoReconnectMqtt: reconnecting with saved credential for %s", currentMac)
        mqttManager.disconnect(timeoutMs = 2_000)
        val result = mqttManager.connect(savedCred, currentMac)
        if (result.isSuccess) {
            // 更新连接时间
            val devices = storage.getDevices().toMutableList()
            val idx = devices.indexOfFirst { it.bleMac == currentMac }
            if (idx >= 0) {
                devices[idx] = devices[idx].copy(lastConnected = System.currentTimeMillis())
                storage.saveDevices(devices)
            }
            Timber.i("autoReconnectMqtt: MQTT reconnected successfully")
            return true
        } else {
            Timber.w("autoReconnectMqtt: reconnect failed: %s",
                result.exceptionOrNull()?.message)
            return false
        }
    }

    /**
     * 根据两个通道的连接状态自动决策
     */
    private fun decideChannelState(
        mqtt: MqttConnectionState,
        ble: BleConnectionState
    ): ChannelState {
        val mqttOk = mqtt == MqttConnectionState.CONNECTED
        val bleOk = ble == BleConnectionState.CONNECTED

        return when {
            mqttOk -> ChannelState.MqttOnly
            bleOk -> ChannelState.BleOnly
            else -> ChannelState.Offline
        }
    }

    /**
     * 发送控制指令（根据当前通道自动路由）
     * @param speedX 左右分量 -1..1（+右 -左）
     * @param speedY 前后分量 -1..1（+前 -后）
     * @param steering 转向角度比 0..1
     */
    fun sendControl(speedX: Float, speedY: Float, steering: Float) {
        when (_channelState.value) {
            is ChannelState.MqttOnly -> {
                scope.launch { mqttManager.publishControl("move", speedX, speedY, steering) }
            }
            is ChannelState.BleOnly -> {
                val limit = storage.getBleSpeedLimit()
                val speed = (kotlin.math.abs(speedY) * limit / 100).toInt()
                val turn = (speedX * 100).toInt()
                bleManager.sendControl(speed, turn)
            }
            else -> {
                Timber.w("Cannot send control in state: ${_channelState.value}")
            }
        }
    }

    /**
     * 发送停止指令
     * @return true 已实际发送，false 当前通道不可用
     */
    fun sendStop(): Boolean {
        return when (_channelState.value) {
            is ChannelState.MqttOnly -> { scope.launch { mqttManager.publishStop() }; true }
            is ChannelState.BleOnly -> { bleManager.sendControl(0, 0); true }
            else -> { Timber.w("Cannot send stop in state: ${_channelState.value}"); false }
        }
    }

    /**
     * 手动切换通道
     * 切换至 BLE 后 MQTT 将被断开且不再响应重连
     */
    fun switchToChannel(target: ChannelState) {
        val mqttOk = mqttManager.connectionState.value == MqttConnectionState.CONNECTED
        val bleOk = bleManager.connectionState.value == BleConnectionState.CONNECTED

        // 检查目标通道是否可用
        val available = when (target) {
            is ChannelState.MqttOnly -> mqttOk
            is ChannelState.BleOnly -> bleOk
            else -> false
        }

        if (!available) {
            Timber.w("Target channel $target is not available")
            return
        }

        manualOverride = target
        Timber.i("Manual override set to: $target")

        if (target is ChannelState.BleOnly) {
            // 切至 BLE 后主动断开 MQTT，并阻止 MQTT 自动重连（避免自动重连把通道拉回 MQTT）
            // 用户可随时通过手动 MQTT 重连恢复（不再有"单向切换锁"）
            blockMqttAutoReconnect()
            scope.launch {
                mqttManager.disconnect(timeoutMs = 2_000)
                Timber.i("MQTT disconnected after switching to BLE channel")
            }
        }

        // 立即触发状态更新
        scope.launch {
            _channelState.value = ChannelState.Switching
            notifyCarChannelSwitch(target)
            _channelState.value = target
        }
    }

    /**
     * 清除手动覆盖，恢复自动切换
     */
    fun clearManualOverride() {
        manualOverride = null
        Timber.i("Manual override cleared, resuming auto-switch")
    }

    /**
     * 重置 MQTT 自动重连计数。
     * 当外部（如用户手动重连）成功连接 MQTT 后调用，
     * 避免自动重连管理器与手动操作冲突。
     */
    fun resetReconnect() {
        mqttReconnectManager.reset()
    }

    /**
     * 通知小车当前使用的通道
     */
    private fun notifyCarChannelSwitch(state: ChannelState) {        when (state) {
            is ChannelState.MqttOnly -> {
                // BLE 二进制控制帧（CMD_CHANNEL_SWITCH）暂未在 ESP32 固件中实现，
                // 直接通过 MQTT 发送通道通知
                scope.launch { mqttManager.publishControl("channel_mqtt") }
            }
            is ChannelState.BleOnly -> {
                // 注释 BLE 通道切换通知，改用 MQTT 发送
                // bleManager.sendChannelSwitch(true)
                scope.launch { mqttManager.publishControl("channel_ble") }
            }
            else -> { /* Switching / Offline 不需要通知 */ }
        }
    }
}