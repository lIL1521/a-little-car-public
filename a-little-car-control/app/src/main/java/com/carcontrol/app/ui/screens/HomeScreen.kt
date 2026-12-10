package com.carcontrol.app.ui.screens

import android.bluetooth.BluetoothAdapter
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.unit.dp
import androidx.hilt.navigation.compose.hiltViewModel
import com.carcontrol.app.R
import com.carcontrol.app.ui.screens.sec_component.BluetoothSearchDialog
import com.carcontrol.app.ui.screens.sec_component.ConfigSectionItem
import com.carcontrol.app.ui.screens.sec_component.HomeBluetoothEnableDialog
import com.carcontrol.app.ui.screens.sec_component.HomeDeviceListSection
import com.carcontrol.app.ui.screens.sec_component.HomePermissionGuideDialog
import com.carcontrol.app.ui.screens.sec_component.HomeReconnectConfirmDialog
import com.carcontrol.app.ui.screens.sec_component.HomeRepairConfirmDialog
import com.carcontrol.app.ui.screens.sec_component.ReconnectionStatusDialog
import com.carcontrol.app.ui.ui_luoji.buildBoundDevices
import com.carcontrol.app.ui.ui_luoji.ensureBluetoothReadyForConnect
import com.carcontrol.app.ui.ui_luoji.executePendingConnect
import com.carcontrol.app.ui.ui_luoji.findDeviceNameByAddress
import com.carcontrol.app.ui.ui_luoji.requiredHomePermissions
import com.carcontrol.app.ui.ui_luoji.startBleScan
import com.carcontrol.app.ui.viewmodel.HomeViewModel
import com.carcontrol.app.willdo.data.model.BleConnectionState
import com.carcontrol.app.willdo.data.model.ReconnectionStep
import kotlinx.coroutines.launch
import timber.log.Timber

@Composable
fun HomeScreen(onNavigateToControl: () -> Unit = {}) {
    val homeViewModel: HomeViewModel = hiltViewModel()
    val context = LocalContext.current
    val devices by homeViewModel.devices.collectAsState()
    val scanResults by homeViewModel.scanResults.collectAsState()
    val isScanning by homeViewModel.isScanning.collectAsState()
    var showAppInfoDialog by remember { mutableStateOf(false) }
    var showPairingWizard by remember { mutableStateOf(false) }
    var showDeviceManagement by remember { mutableStateOf(false) }
    var showBluetoothSearchDialog by remember { mutableStateOf(false) }
    var showBluetoothEnablePrompt by remember { mutableStateOf(false) }
    var showPermissionGuide by remember { mutableStateOf(false) }
    var pendingPairingDeviceAddress by remember { mutableStateOf<String?>(null) }
    var pendingConnectAddress by remember { mutableStateOf<String?>(null) }
    /** 标记 pendingConnectAddress 延迟操作是重连(true)还是配网(false) */
    var pendingConnectIsReconnection by remember { mutableStateOf(false) }
    val bleConnectionState by homeViewModel.bleConnectionState.collectAsState()
    val connectingAddress by homeViewModel.connectingAddress.collectAsState()
    val connectedAddress by homeViewModel.connectedAddress.collectAsState()
    val reconnectionState by homeViewModel.reconnectionState.collectAsState()
    val scope = rememberCoroutineScope()

    val requiredPermissions = remember { requiredHomePermissions() }

    // 蓝牙权限请求（Android 12+ 需要 BLUETOOTH_SCAN + ACCESS_FINE_LOCATION）
    val bluetoothPermissionLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.RequestMultiplePermissions()
    ) { grantedMap ->
        val allGranted = grantedMap.values.all { it }
        if (allGranted) {
            val addr = pendingConnectAddress
            pendingConnectAddress = null
            val isReconn = pendingConnectIsReconnection
            pendingConnectIsReconnection = false
            executePendingConnect(homeViewModel, addr, isReconn) { mac ->
                pendingPairingDeviceAddress = mac
            }
        }
    }

    // 蓝牙启用请求（弹出系统原生蓝牙开启对话框）
    val bluetoothEnableLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.StartActivityForResult()
    ) { result ->
        if (result.resultCode == android.app.Activity.RESULT_OK) {
            val addr = pendingConnectAddress
            pendingConnectAddress = null
            val isReconn = pendingConnectIsReconnection
            pendingConnectIsReconnection = false
            executePendingConnect(homeViewModel, addr, isReconn) { mac ->
                pendingPairingDeviceAddress = mac
            }
        }
    }

    // 将 BLE 扫描结果转换为 UI 层信息
    val scanDeviceInfos = remember(scanResults, connectingAddress, connectedAddress) {
        homeViewModel.buildScanDeviceInfos()
    }

    // 将 CarDevice 转换为 BoundDevice
    val boundDevices = remember(devices) { buildBoundDevices(devices) }

    LaunchedEffect(bleConnectionState, connectedAddress, pendingPairingDeviceAddress) {
        val pendingAddress = pendingPairingDeviceAddress
        if (pendingAddress != null &&
            bleConnectionState == BleConnectionState.CONNECTED &&
            connectedAddress == pendingAddress
        ) {
            showBluetoothSearchDialog = false
            homeViewModel.stopScan()
            // 进入配网向导前清除重连状态，防止重连弹窗与配网向导叠加
            homeViewModel.resetReconnectionState()
            showPairingWizard = true
            pendingPairingDeviceAddress = null
        }
    }

    // 标记配网是否成功完成（用于决定关闭向导时是否断开 BLE）
    var provisionSucceeded by remember { mutableStateOf(false) }

    // 已配网设备重连：跳过配网向导
    var skipWizardForAddress by remember { mutableStateOf<String?>(null) }

    LaunchedEffect(bleConnectionState, connectedAddress, skipWizardForAddress) {
        val skipAddr = skipWizardForAddress
        if (skipAddr != null &&
            bleConnectionState == BleConnectionState.CONNECTED &&
            connectedAddress == skipAddr
        ) {
            // 已配网设备直接连接成功，关闭搜索弹窗，不弹向导
            showBluetoothSearchDialog = false
            homeViewModel.stopScan()
            skipWizardForAddress = null
        }
    }

    // ── 已配网设备：单击确认后 → BLE 重连 + 发送 cTW7 ──
    var showReconnectConfirm by remember { mutableStateOf(false) }
    var reconnectTargetMac by remember { mutableStateOf<String?>(null) }

    // 已配网设备重连：BLE 连接后触发完整重连序列
    LaunchedEffect(bleConnectionState, connectedAddress, reconnectTargetMac) {
        val currentTarget = reconnectTargetMac
        if (currentTarget != null &&
            bleConnectionState == BleConnectionState.CONNECTED &&
            connectedAddress == currentTarget
        ) {
            reconnectTargetMac = null
            homeViewModel.startReconnection(currentTarget)
        }
    }

    // 重连完成后自动导航到控制界面
    LaunchedEffect(reconnectionState) {
        when (reconnectionState.currentStep) {
            ReconnectionStep.COMPLETED -> {
                // 延迟一小段时间让用户看到完成状态
                kotlinx.coroutines.delay(800)
                homeViewModel.resetReconnectionState()
                onNavigateToControl()
            }
            ReconnectionStep.FAILED -> {
                // 失败后清除重连目标，避免残留状态导致后续流程冲突
                reconnectTargetMac = null
                // 失败后延迟自动关闭
                kotlinx.coroutines.delay(6000)
                homeViewModel.resetReconnectionState()
            }
            else -> Unit
        }
    }

    // ── 长按设备列表项：重新配对（二次确认） ──
    var repairDeviceAddress by remember { mutableStateOf<String?>(null) }
    var showRepairConfirm by remember { mutableStateOf(false) }

    if (showPairingWizard) {
        DevicePairingWizard(
            onDismiss = {
                showPairingWizard = false
                if (!provisionSucceeded) {
                    homeViewModel.disconnectDevice()
                }
                provisionSucceeded = false
            },
            onMqttConnected = { ssid, wifiPwd ->
                // 保存设备到持久化列表
                val mac = connectedAddress ?: ""
                if (mac.isNotBlank()) {
                    // 从扫描结果中查找 BLE 设备名
                    val bleName = findDeviceNameByAddress(scanResults, mac) ?: mac
                    homeViewModel.saveDeviceAfterProvision(
                        bleMac = mac,
                        name = bleName,
                        ssid = ssid,
                        password = wifiPwd
                    )
                }
                showPairingWizard = false
                provisionSucceeded = true
                onNavigateToControl()
            },
            savedUsername = homeViewModel.savedUsername,
            savedPassword = homeViewModel.savedPassword,
            preLoggedIn = homeViewModel.isLoggedIn,
            savedTotpSecret = homeViewModel.savedTotpSecret,
            savedServerHost = homeViewModel.savedServerHost,
            savedServerPort = homeViewModel.savedServerPort,
            savedMqttHost = homeViewModel.savedMqttHost,
            savedMqttPort = homeViewModel.savedMqttPort,
            onSendWiFi = { ssid, password ->
                Timber.d("HomeScreen.onSendWiFi: ssidLen=%d pwdLen=%d", ssid.length, password.length)
                val result = homeViewModel.provisionDevice(ssid, password)
                Timber.d("HomeScreen.onSendWiFi result: success=%s", result.isSuccess)
                if (result.isSuccess) provisionSucceeded = true
                result
            },
            onSendServerUrl = { host, port ->
                Timber.d("HomeScreen.onSendServerUrl: host=%s port=%s", host, port)
                homeViewModel.sendServerUrl(host, port)
            },
            onLogin = { username, password ->
                homeViewModel.login(username, password)
            },
            onSendAuthTotp = { account, totp ->
                homeViewModel.sendAuthTotp(account, totp)
            },
            onSendMqttServer = { host, port ->
                homeViewModel.sendMqttServer(host, port)
            },
            onMqttConnect = {
                homeViewModel.connectMqtt(connectedAddress ?: "")
            },
            hasSavedMqttCredential = homeViewModel.hasSavedMqttCredential(connectedAddress ?: ""),
            onCheckServerReachable = { homeViewModel.checkServerReachable() }
        )
    }

    Box(modifier = Modifier.fillMaxSize()) {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .windowInsetsPadding(WindowInsets.statusBars)
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 16.dp, vertical = 12.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            // Title Row with App Info button
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = "仪表盘",
                    style = MaterialTheme.typography.headlineSmall,
                    color = MaterialTheme.colorScheme.onBackground
                )
                IconButton(onClick = { showAppInfoDialog = true }) {
                    Icon(
                        painter = painterResource(id = R.drawable.settings_5_line),
                        contentDescription = "关于",
                        tint = MaterialTheme.colorScheme.primary
                    )
                }
            }

            // Device List Section
            HomeDeviceListSection(
                onSearchClick = { showBluetoothSearchDialog = true },
                homeViewModel = homeViewModel,
                onDeviceClick = { mac ->
                    // 单击：弹出二次确认
                    val device = devices.find { it.bleMac == mac }
                    if (device?.wifiSsid != null) {
                        // 已配网设备
                        if (connectedAddress == mac) {
                            // 已经 BLE 连接，阻止自动重连 MQTT，直接导航
                            homeViewModel.blockMqttAutoReconnect()
                            android.widget.Toast.makeText(
                                context,
                                "设备已连接",
                                android.widget.Toast.LENGTH_SHORT
                            ).show()
                            onNavigateToControl()
                        } else {
                            // 未连接，询问是否重新连接
                            reconnectTargetMac = mac
                            showReconnectConfirm = true
                            // 清除配对状态，避免与重连流程冲突
                            pendingPairingDeviceAddress = null
                        }
                    } else {
                        // 未配网：先确保蓝牙就绪，再 BLE 连接后弹向导（配网场景不触发重连弹窗）
                        ensureBluetoothReadyForConnect(
                            requiredPermissions = requiredPermissions,
                            context = context,
                            address = mac,
                            isReconnection = false,
                            onShowPermissionGuide = { addr, isReconn ->
                                showPermissionGuide = true
                                pendingConnectAddress = addr
                                pendingConnectIsReconnection = isReconn
                            },
                            onBluetoothDisabled = { addr, isReconn ->
                                showBluetoothEnablePrompt = true
                                pendingConnectAddress = addr
                                pendingConnectIsReconnection = isReconn
                            },
                            onReady = {
                                homeViewModel.connectForPairing(mac)
                                pendingPairingDeviceAddress = mac
                            }
                        )
                    }
                },
                onDeviceLongClick = { mac ->
                    // 长按：弹出重新配对确认
                    repairDeviceAddress = mac
                    showRepairConfirm = true
                }
            )

            if (showDeviceManagement) {
                DeviceManagementPanel(
                    onDismiss = { showDeviceManagement = false },
                    onNavigateToPairing = {
                        showPairingWizard = true
                    },
                    devices = boundDevices
                )
            } else {
                ConfigSectionItem(
                    icon = R.drawable.bluetooth_connect_fill,
                    title = "设备管理",
                    summary = "管理已绑定设备",
                    onClick = { showDeviceManagement = true }
                )
            }


        }

        // 重新连接确认对话框
        if (showReconnectConfirm && reconnectTargetMac != null) {
            val target = reconnectTargetMac!!
            HomeReconnectConfirmDialog(
                deviceName = homeViewModel.getDeviceDisplayName(target),
                onConfirm = {
                    showReconnectConfirm = false
                    // 先确保蓝牙就绪，再 BLE 重连（重连场景使用 connectToDevice 触发进度对话框）
                    ensureBluetoothReadyForConnect(
                        requiredPermissions = requiredPermissions,
                        context = context,
                        address = target,
                        isReconnection = true,
                        onShowPermissionGuide = { addr, isReconn ->
                            showPermissionGuide = true
                            pendingConnectAddress = addr
                            pendingConnectIsReconnection = isReconn
                        },
                        onBluetoothDisabled = { addr, isReconn ->
                            showBluetoothEnablePrompt = true
                            pendingConnectAddress = addr
                            pendingConnectIsReconnection = isReconn
                        },
                        onReady = {
                            homeViewModel.connectToDevice(target)
                            reconnectTargetMac = target
                        }
                    )
                },
                onDismiss = {
                    showReconnectConfirm = false
                    reconnectTargetMac = null
                }
            )
        }

        // 重新配对确认对话框
        if (showRepairConfirm && repairDeviceAddress != null) {
            val repairMac = repairDeviceAddress!!
            HomeRepairConfirmDialog(
                deviceName = homeViewModel.getDeviceDisplayName(repairMac),
                onConfirm = {
                    showRepairConfirm = false
                    // 清除所有可能冲突的重连/跳过向导/连接状态，避免与重新配对流程冲突
                    reconnectTargetMac = null
                    skipWizardForAddress = null
                    showReconnectConfirm = false
                    pendingConnectAddress = null
                    pendingConnectIsReconnection = false
                    scope.launch {
                        // 先执行解绑逻辑（MQTT断开+服务端解绑+BLE终止指令+本地清除）
                        val result = homeViewModel.clearDeviceForRepair(repairMac)
                        if (result.isFailure) {
                            Toast.makeText(
                                context,
                                "解除配对失败：${result.exceptionOrNull()?.message ?: "未知错误"}",
                                Toast.LENGTH_SHORT
                            ).show()
                            return@launch
                        }
                        // 再断开 BLE 连接
                        homeViewModel.disconnectDevice()
                        homeViewModel.resetReconnectionState()
                        pendingPairingDeviceAddress = repairMac
                        showBluetoothSearchDialog = true
                    }
                    repairDeviceAddress = null
                },
                onDismiss = {
                    showRepairConfirm = false
                    repairDeviceAddress = null
                }
            )
        }

        // App Info Dialog
        if (showAppInfoDialog) {
            AppInfoDialog(onDismiss = { showAppInfoDialog = false })
        }

        // Bluetooth Device Search Dialog
        if (showBluetoothSearchDialog) {
            // 对话框弹出时自动启动扫描（使用 showBluetoothSearchDialog 作为 key，确保每次打开都重新触发）
            LaunchedEffect(showBluetoothSearchDialog) {
                if (showBluetoothSearchDialog) {
                    startBleScan(
                        homeViewModel = homeViewModel,
                        requiredPermissions = requiredPermissions,
                        context = context,
                        onBluetoothDisabled = { showBluetoothEnablePrompt = true },
                        showPermissionGuide = { showPermissionGuide = true }
                    )
                }
            }

            BluetoothSearchDialog(
                onDismiss = {
                    showBluetoothSearchDialog = false
                    homeViewModel.stopScan()
                    pendingPairingDeviceAddress = null
                    reconnectTargetMac = null
                    pendingConnectAddress = null
                    pendingConnectIsReconnection = false
                },
                scanResults = scanDeviceInfos,
                isSearching = isScanning,
                connectingAddress = connectingAddress,
                onDeviceConnect = { device ->
                    ensureBluetoothReadyForConnect(
                        requiredPermissions = requiredPermissions,
                        context = context,
                        address = device.address,
                        isReconnection = false,
                        onShowPermissionGuide = { addr, isReconn ->
                            showPermissionGuide = true
                            pendingConnectAddress = addr
                            pendingConnectIsReconnection = isReconn
                        },
                        onBluetoothDisabled = { addr, isReconn ->
                            showBluetoothEnablePrompt = true
                            pendingConnectAddress = addr
                            pendingConnectIsReconnection = isReconn
                        },
                        onReady = {
                            homeViewModel.connectForPairing(device.address)
                            pendingPairingDeviceAddress = device.address
                        }
                    )
                }
            )
        }

        // 重连状态对话框
        if (reconnectionState.isActive) {
            ReconnectionStatusDialog(state = reconnectionState)
        }

        if (showPermissionGuide) {
            HomePermissionGuideDialog(
                onRequestPermission = {
                    showPermissionGuide = false
                    bluetoothPermissionLauncher.launch(requiredPermissions.toTypedArray())
                },
                onDismiss = { showPermissionGuide = false }
            )
        }

        if (showBluetoothEnablePrompt) {
            HomeBluetoothEnableDialog(
                onEnable = {
                    showBluetoothEnablePrompt = false
                    val intent = android.content.Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE)
                    bluetoothEnableLauncher.launch(intent)
                },
                onDismiss = { showBluetoothEnablePrompt = false }
            )
        }
    }
}
