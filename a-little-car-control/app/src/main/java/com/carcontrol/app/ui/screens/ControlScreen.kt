package com.carcontrol.app.ui.screens

import android.app.Activity
import android.view.WindowManager
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.hilt.navigation.compose.hiltViewModel
import com.carcontrol.app.ui.screens.sec_component.ChannelStatusRow
import com.carcontrol.app.ui.screens.sec_component.CompactDataPanel
import com.carcontrol.app.ui.screens.sec_component.ConfirmDialog
import com.carcontrol.app.ui.screens.sec_component.ControlActionBar
import com.carcontrol.app.ui.screens.sec_component.JoystickControl
import com.carcontrol.app.ui.theme.CarControlTheme
import com.carcontrol.app.ui.viewmodel.ControlViewModel
import com.carcontrol.app.ui.viewmodel.SettingsViewModel
import com.carcontrol.app.willdo.data.model.BleConnectionState
import com.carcontrol.app.willdo.data.model.MqttConnectionState
import kotlinx.coroutines.delay
import timber.log.Timber
import kotlin.time.Duration.Companion.milliseconds

@Composable
fun ControlScreen() {
    val controlViewModel: ControlViewModel = hiltViewModel()
    val settingsViewModel: SettingsViewModel = hiltViewModel()
    val channelState by controlViewModel.channelState.collectAsState()
    val carState by controlViewModel.carState.collectAsState()
    val mqttState by controlViewModel.mqttState.collectAsState()
    val bleState by controlViewModel.bleState.collectAsState()
    val commandLatencyMs by controlViewModel.commandLatencyMs.collectAsState()
    val serverLatencyMs by controlViewModel.serverLatencyMs.collectAsState()
    val suspectHint by controlViewModel.suspectHint.collectAsState()
    val snapState by controlViewModel.snapState.collectAsState()
    val isVoiceConfigured by settingsViewModel.isVoiceConfigured.collectAsState()
    val isLlmConfigured by settingsViewModel.isLlmConfigured.collectAsState()
    val bleSpeedLimit by settingsViewModel.bleSpeedLimit.collectAsState()

    LaunchedEffect(Unit) {
        settingsViewModel.refreshSpeechConfig()
        // 每次进入控制界面刷新当前设备信息（重连后 MAC 可能已变更）
        controlViewModel.refreshCurrentDevice()
    }

    // 屏幕常亮：避免驾驶过程中自动熄屏（竖屏已在 AndroidManifest 全局锁定，无需动态切换）
    val context = LocalContext.current
    DisposableEffect(Unit) {
        val activity = context as? Activity
        activity?.window?.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        onDispose {
            activity?.window?.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        }
    }

    var showVoiceSheet by remember { mutableStateOf(false) }
    var showDeviceDetail by remember { mutableStateOf(false) }
    var showEmergencyConfirm by remember { mutableStateOf(false) }
    var showChannelSwitchConfirm by remember { mutableStateOf(false) }
    var showConfigNotReady by remember { mutableStateOf(false) }
    var showMqttReconnectConfirm by remember { mutableStateOf(false) }
    var showSwitchSuccess by remember { mutableStateOf(false) }
    var joystickHint by remember { mutableStateOf<String?>(null) }
    var lastJoystickHint by remember { mutableStateOf<String?>(null) }

    // 拦截系统返回键：有弹窗时优先关闭弹窗，避免直接退出应用
    BackHandler(enabled = showDeviceDetail || showEmergencyConfirm || showChannelSwitchConfirm ||
        showConfigNotReady || showMqttReconnectConfirm || showSwitchSuccess || joystickHint != null) {
        when {
            joystickHint != null -> joystickHint = null
            showDeviceDetail -> showDeviceDetail = false
            showEmergencyConfirm -> showEmergencyConfirm = false
            showChannelSwitchConfirm -> showChannelSwitchConfirm = false
            showConfigNotReady -> showConfigNotReady = false
            showSwitchSuccess -> showSwitchSuccess = false
            showMqttReconnectConfirm -> showMqttReconnectConfirm = false
        }
    }

    // 定速巡航心跳：锁定期间以 ~5Hz 持续重发锁定指令（松手后仍维持巡航）
    LaunchedEffect(snapState) {
        if (snapState == com.carcontrol.app.ui.ui_luoji.JoystickSnapController.State.LOCKED) {
            while (true) {
                controlViewModel.sendCruiseHeartbeat()
                delay(200.milliseconds)
            }
        }
    }

    if (showDeviceDetail) {
        val detailDevice by controlViewModel.currentDeviceFlow.collectAsState()
        DeviceDetailDialog(
            onDismiss = { showDeviceDetail = false },
            currentDevice = detailDevice,
            mqttState = mqttState,
            bleState = bleState,
            carState = carState,
            latencyMs = commandLatencyMs,
            serverLatencyMs = serverLatencyMs
        )
    }

    if (showEmergencyConfirm) {
        ConfirmDialog(
            title = "紧急停止",
            message = "确定要执行紧急停止操作吗？\n此操作将立即切断所有控制信号，并使小车停机。",
            confirmText = "确认停止",
            onDismiss = { showEmergencyConfirm = false },
            onConfirm = {
                showEmergencyConfirm = false
                val err = controlViewModel.sendEmergencyStop()
                if (err != null) joystickHint = err
            }
        )
    }

    if (showChannelSwitchConfirm) {
        if (bleState != BleConnectionState.CONNECTED) {
            // BLE 离线，切换失败
            ConfirmDialog(
                title = "切换失败",
                message = "BLE 当前离线，无法切换通道。\n请确保设备处于配网模式且 BLE 已连接。",
                confirmText = "知道了",
                onDismiss = { showChannelSwitchConfirm = false },
                onConfirm = { showChannelSwitchConfirm = false }
            )
        } else {
            ConfirmDialog(
                title = "切换通道",
                message = "车辆将立刻降低到${bleSpeedLimit}%的速度，是否继续？",
                confirmText = "确认切换",
                onDismiss = { showChannelSwitchConfirm = false },
                onConfirm = {
                    showChannelSwitchConfirm = false
                    controlViewModel.switchToBle()
                    showSwitchSuccess = true
                }
            )
        }
    }

    if (showSwitchSuccess) {
        ConfirmDialog(
            title = "切换成功",
            message = "已切换至 BLE 通道，MQTT 已断开。\n\n车辆当前已降速，如需恢复 MQTT 控制，请点击顶部 MQTT 重连。",
            confirmText = "知道了",
            onDismiss = { showSwitchSuccess = false },
            onConfirm = { showSwitchSuccess = false }
        )
    }

    if (showMqttReconnectConfirm) {
        if (controlViewModel.currentDevice == null) {
            // 无配对设备
            ConfirmDialog(
                title = "无配对设备",
                message = "当前没有已配对的设备，无法连接 MQTT。\n请先在首页完成设备配对。",
                confirmText = "知道了",
                onDismiss = { showMqttReconnectConfirm = false },
                onConfirm = { showMqttReconnectConfirm = false }
            )
        } else {
            val device = controlViewModel.currentDevice
            val bleAddr = device?.bleMac ?: "未知"
            val deviceName = device?.alias?.takeIf { it.isNotBlank() } ?: bleAddr
            ConfirmDialog(
                title = "MQTT 重连",
                message = "将要连接到设备「$deviceName」\nBLE 地址: $bleAddr\n\n请确保设备 Wi-Fi 已连接，否则会无法控制设备。",
                confirmText = "开始连接",
                onDismiss = { showMqttReconnectConfirm = false },
                onConfirm = {
                    showMqttReconnectConfirm = false
                    controlViewModel.reconnectMqtt()
                }
            )
        }
    }

    if (showConfigNotReady) {
        ConfirmDialog(
            title = "配置未就绪",
            message = "请先在「设置」中完成语音识别参数与大模型配置，再使用语音控制功能。",
            confirmText = "知道了",
            onDismiss = { showConfigNotReady = false },
            onConfirm = { showConfigNotReady = false }
        )
    }

    if (joystickHint != null) {
        ConfirmDialog(
            title = "提示",
            message = joystickHint!!,
            confirmText = "知道了",
            onDismiss = { joystickHint = null },
            onConfirm = { joystickHint = null }
        )
    }

    Box(modifier = Modifier.fillMaxSize()) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .windowInsetsPadding(androidx.compose.foundation.layout.WindowInsets.statusBars)
        ) {
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .verticalScroll(rememberScrollState())
                    .padding(start = 16.dp, end = 16.dp, top = 12.dp, bottom = 80.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                ChannelStatusRow(
                    channelState = channelState,
                    mqttState = mqttState,
                    bleState = bleState,
                    onMqttReconnect = {
                        if (mqttState != MqttConnectionState.CONNECTED) {
                            showMqttReconnectConfirm = true
                        }
                    }
                )

                CompactDataPanel(
                    onClick = { showDeviceDetail = true },
                    speed = carState.speed,
                    battery = carState.battery,
                    latencyMs = commandLatencyMs,
                    serverLatencyMs = serverLatencyMs
                )

                // 连接状态提示（存疑/离线/本地断开）+ 定速巡航锁定状态
                val hint = suspectHint
                val lockHint = controlViewModel.snapLockHint
                if (hint != null || lockHint != null) {
                    Row(
                        modifier = Modifier.fillMaxWidth().padding(horizontal = 4.dp),
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        if (hint != null) {
                            Text(
                                text = hint,
                                style = MaterialTheme.typography.bodySmall,
                                color = if (hint == "接收端离线") MaterialTheme.colorScheme.error
                                        else MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f)
                            )
                        } else {
                            Spacer(modifier = Modifier.width(1.dp))
                        }
                        if (lockHint != null) {
                            Text(
                                text = lockHint,
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.primary
                            )
                        }
                    }
                }

                val snapPosition by controlViewModel.snapPosition.collectAsState()
                JoystickControl(
                    onControlChange = { x, y, isAtEdge ->
                        val hint = controlViewModel.sendJoystickControl(x, y, isAtEdge)
                        if (hint != null) {
                            if (hint != lastJoystickHint) {
                                joystickHint = hint
                                lastJoystickHint = hint
                            }
                        } else {
                            lastJoystickHint = null
                        }
                    },
                    onDoubleTap = {
                        controlViewModel.onJoystickDoubleTap()
                    },
                    onDragAwayLock = {
                        controlViewModel.onJoystickDragAway()
                    },
                    isLocked = snapState == com.carcontrol.app.ui.ui_luoji.JoystickSnapController.State.LOCKED,
                    lockedX = snapPosition.first,
                    lockedY = snapPosition.second
                )
            }

            ControlActionBar(
                modifier = Modifier.align(Alignment.BottomCenter),
                showVoiceSheet = showVoiceSheet,
                onShowVoiceSheetChange = { showVoiceSheet = it },
                isVoiceConfigured = isVoiceConfigured,
                isLlmConfigured = isLlmConfigured,
                onConfigNotReady = { showConfigNotReady = true },
                onEmergencyStop = { showEmergencyConfirm = true },
                onSwitchChannel = { showChannelSwitchConfirm = true },
                onVoiceTextResult = { text -> Timber.i("VoiceCtrl: Recognized: %s", text) }
            )
        }
    }
}

@Preview(showBackground = true, showSystemUi = true)
@Composable
private fun ControlScreenPreview() {
    CarControlTheme {
        Text("ControlScreen preview")
    }
}
