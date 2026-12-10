package com.carcontrol.app.ui.viewmodel

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.carcontrol.app.domain.usecase.ControlUseCase
import com.carcontrol.app.ui.ui_luoji.JoystickSnapController
import com.carcontrol.app.willdo.ble.BleManager
import com.carcontrol.app.willdo.data.model.BleConnectionState
import com.carcontrol.app.willdo.data.model.CarDevice
import com.carcontrol.app.willdo.data.model.CarStateMessage
import com.carcontrol.app.willdo.data.model.ChannelState
import com.carcontrol.app.willdo.domain.DualChannelController
import com.carcontrol.app.willdo.mqtt.HealthState
import com.carcontrol.app.willdo.mqtt.MqttHealthMonitor
import com.carcontrol.app.willdo.mqtt.MqttManager
import dagger.hilt.android.lifecycle.HiltViewModel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import timber.log.Timber
import javax.inject.Inject

@HiltViewModel
class ControlViewModel @Inject constructor(
    private val controlUseCase: ControlUseCase,
    private val channelController: DualChannelController,
    private val mqttManager: MqttManager,
    private val bleManager: BleManager,
    private val secureStorage: com.carcontrol.app.willdo.data.local.SecureStorage,
    private val healthMonitor: MqttHealthMonitor
) : ViewModel() {

    private val snapController = JoystickSnapController()

    /** 摇杆捕捉状态（StateFlow，随状态变化触发重组，供 UI 与定速巡航心跳使用） */
    private val _snapState = MutableStateFlow(JoystickSnapController.State.IDLE)
    val snapState: StateFlow<JoystickSnapController.State> = _snapState.asStateFlow()
    val snapLockHint: String? get() = snapController.lockedLabel?.let { "定速巡航: $it" }

    /** snap 输出坐标（控制空间），用于 UI 在 LOCKED 态将 thumb 吸附到锁定点 */
    private val _snapPosition = MutableStateFlow(Pair(0f, 0f))
    val snapPosition: StateFlow<Pair<Float, Float>> = _snapPosition.asStateFlow()

    val channelState: StateFlow<ChannelState> = channelController.channelState

    val mqttState = mqttManager.connectionState

    val bleState = bleManager.connectionState

    /** 小车实时状态（速度/电量/故障码/通道）来自 MQTT 推送 */
    val carState: StateFlow<CarStateMessage> = mqttManager.carState

    /** 当前设备信息 StateFlow，MQTT 重连后自动刷新 */
    private val _currentDevice = MutableStateFlow(currentDeviceFromStorage())
    val currentDeviceFlow: StateFlow<CarDevice?> = _currentDevice.asStateFlow()

    /** 当前设备信息（快照，供一次性读取） */
    val currentDevice: CarDevice?
        get() = _currentDevice.value

    /** 指令延迟（毫秒），来自 MqttHealthMonitor 滑动窗口均值，null 表示尚无数据 */
    val commandLatencyMs: StateFlow<Int?> = healthMonitor.commandLatencyMs

    /** 服务器 RTT（毫秒），来自 Ping 回执的滑动窗口均值 */
    val serverLatencyMs: StateFlow<Int?> = healthMonitor.serverLatencyMs

    /** 存疑/离线/本地断开提示 */
    val suspectHint = healthMonitor.suspectHint

    private fun currentDeviceFromStorage(): CarDevice? {
        val mac = secureStorage.getCurrentDeviceMac() ?: return null
        return secureStorage.getDevices().find { it.bleMac == mac }
    }

    /** 刷新当前设备信息（在 MQTT 重连成功后调用） */
    fun refreshCurrentDevice() {
        val device = currentDeviceFromStorage()
        if (device != null) {
            _currentDevice.value = device
            healthMonitor.updateBleMac(device.bleMac)
        } else {
            // storage 中找不到设备，尝试从 MqttManager 恢复
            val mac = mqttManager.currentBleMac
            if (mac.isNotBlank()) {
                // 重新保存到 storage 并重建设备对象
                secureStorage.saveCurrentDeviceMac(mac)
                val fallback = CarDevice(
                    bleMac = mac,
                    alias = mac,
                    lastConnected = System.currentTimeMillis()
                )
                secureStorage.addDevice(fallback)
                _currentDevice.value = fallback
                healthMonitor.updateBleMac(mac)
                Timber.i("refreshCurrentDevice: recovered device from MqttManager: %s", mac)
            } else {
                _currentDevice.value = null
                Timber.w("refreshCurrentDevice: no device in storage and no mac in MqttManager")
            }
        }
    }

    /** 更新指定设备的最后连接时间 */
    private fun updateLastConnected(mac: String) {
        val devices = secureStorage.getDevices().toMutableList()
        val idx = devices.indexOfFirst { it.bleMac == mac }
        if (idx >= 0) {
            devices[idx] = devices[idx].copy(lastConnected = System.currentTimeMillis())
            secureStorage.saveDevices(devices)
            _currentDevice.value = devices[idx]
        }
    }

    init {
        // 启动 MQTT 健康监测
        healthMonitor.start()
        // 传入当前设备 MAC 用于服务器设备状态查询
        currentDeviceFromStorage()?.bleMac?.let { healthMonitor.updateBleMac(it) }

        // 观察 carState 变化，通知监测器 ESP32 已回复
        viewModelScope.launch {
            // 记录上一次的 carState 用于检测变化
            var previousState = carState.value
            carState.collect { newState ->
                if (newState !== previousState) {
                    previousState = newState
                    healthMonitor.onEsp32Response()
                }
            }
        }

        // BLE 连接时更新连接时间（即使 MQTT 未连接，也能显示正确的在线时间）
        viewModelScope.launch {
            bleManager.connectionState.collect { state ->
                if (state == BleConnectionState.CONNECTED) {
                    val mac = _currentDevice.value?.bleMac
                    if (mac != null) {
                        updateLastConnected(mac)
                    }
                }
            }
        }
    }

    override fun onCleared() {
        super.onCleared()
        healthMonitor.stop()
    }

    /** @return null=已发送，非 null=阻止原因 */
    fun sendEmergencyStop(): String? {
        if (_currentDevice.value == null)
            return "当前无已配对设备，无法执行紧急停止"
        when (channelState.value) {
            is ChannelState.Offline -> return "设备当前离线，无法执行紧急停止。请检查设备连接状态"
            is ChannelState.Switching -> return "通道切换中，无法执行紧急停止。请稍后再试"
            else -> {}
        }
        // BLE 通道下 MqttHealthMonitor 不追踪 ESP32 健康状态，跳过 OFFLINE 拦截；
        // 否则切到 BLE 后遗留的 OFFLINE 状态会错误地阻止紧急停止
        if (channelState.value !is ChannelState.BleOnly &&
            healthMonitor.healthState.value == HealthState.OFFLINE
        ) {
            return "接收端离线，紧急停止指令无法送达。请检查设备电源和网络"
        }
        healthMonitor.onCommandSent()
        controlUseCase.sendStop()
        return null
    }

    fun switchToBle() {
        controlUseCase.switchToBle()
    }

    /**
     * 摇杆控制指令（含捕捉/定速巡航逻辑）
     * @param x 摇杆 X（+右 -左）
     * @param y 摇杆 Y（+前 -后）
     * @param isAtEdge 是否拉满到外圈边缘
     * @return null=已发送，非 null=阻止原因（由 UI 层弹提示）
     */
    fun sendJoystickControl(x: Float, y: Float, isAtEdge: Boolean): String? {
        if (_currentDevice.value == null)
            return "当前无已配对设备，请先在首页完成设备配对与连接"
        when (channelState.value) {
            is ChannelState.Offline -> return "设备当前离线，无法发送控制指令。请检查设备连接状态"
            is ChannelState.Switching -> return "通道切换中，请稍后再试"
            else -> {}
        }
        if (healthMonitor.healthState.value == HealthState.OFFLINE)
            return "接收端离线，指令无法送达。请检查设备电源和网络"

        val result = snapController.update(x, y, isAtEdge, System.currentTimeMillis())
        val steering = kotlin.math.abs(result.outputX)
        _snapPosition.value = Pair(result.outputX, result.outputY)
        _snapState.value = result.state
        healthMonitor.onCommandSent()
        controlUseCase.sendControl(result.outputX, result.outputY, steering)
        return null
    }

    /** 双击轮盘 → 解除定速巡航 + 归零停车 */
    fun onJoystickDoubleTap() {
        if (snapController.onDoubleTap()) {
            _snapState.value = JoystickSnapController.State.IDLE
            controlUseCase.sendControl(0f, 0f, 0f)
        }
    }

    /** 从锁定点拖离 → 解除定速巡航 */
    fun onJoystickDragAway() {
        if (snapController.onDragAway()) {
            _snapState.value = JoystickSnapController.State.IDLE
        }
    }

    /**
     * 定速巡航心跳：锁定期间由 UI 层每 ~200ms 调用一次，持续重发锁定指令。
     * 保证巡航在松手后仍以 ~5Hz 稳定维持（防 MQTT 丢包 / ESP32 指令超时）。
     */
    fun sendCruiseHeartbeat() {
        if (!snapController.isLocked) return
        when (channelState.value) {
            is ChannelState.Offline -> return
            is ChannelState.Switching -> return
            else -> {}
        }
        val pos = _snapPosition.value
        healthMonitor.onCommandSent()
        controlUseCase.sendControl(pos.first, pos.second, kotlin.math.abs(pos.first))
    }

    /**
     * 手动重连 MQTT（用户单击触发）
     * 使用已保存凭据直接重新连接
     */
    fun reconnectMqtt() {
        viewModelScope.launch {
            val currentMac = secureStorage.getCurrentDeviceMac()
            if (currentMac.isNullOrBlank()) {
                Timber.w("reconnectMqtt: no current device mac")
                return@launch
            }
            val savedCred = secureStorage.getDevices()
                .find { it.bleMac == currentMac }
                ?.mqttCredential
            if (savedCred == null) {
                Timber.w("reconnectMqtt: no saved credential for %s", currentMac)
                return@launch
            }

            // ponytail: 凭据存在时才 unblock，防止登出后无凭据还解除阻止导致无效重连
            channelController.unblockMqttAutoReconnect()
            // 手动重连 MQTT 后恢复自动通道仲裁（清除切到 BLE 时留下的 manualOverride）
            channelController.clearManualOverride()
            // 手动重连前通知 MqttReconnectManager 重置计数并取消重连循环，避免自动重连冲突
            channelController.resetReconnect()

            Timber.d("reconnectMqtt: reconnecting with saved credential")
            mqttManager.disconnect(timeoutMs = 2_000)
            val result = mqttManager.connect(savedCred, currentMac)
            if (result.isSuccess) {
                updateLastConnected(currentMac)
                Timber.i("reconnectMqtt: MQTT reconnected successfully")
            } else {
                Timber.w("reconnectMqtt: reconnect failed: %s",
                    result.exceptionOrNull()?.message)
            }
        }
    }
}
