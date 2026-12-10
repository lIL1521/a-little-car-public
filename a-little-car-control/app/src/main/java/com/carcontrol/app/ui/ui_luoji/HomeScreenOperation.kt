package com.carcontrol.app.ui.ui_luoji

import android.content.Context
import com.carcontrol.app.ui.viewmodel.HomeViewModel

/**
 * ──────────────────────────────────────────────
 * HomeScreen 操作层
 *
 * 职责：封装 HomeScreen 中 UI 与 ViewModel 之间的协调逻辑，
 * 包括蓝牙就绪检查、pending 连接分发等"操作流程"。
 * 底层 BLE/MQTT 调用由 HomeViewModel 完成，本文件仅做流程编排。
 * ──────────────────────────────────────────────
 */

/**
 * 执行蓝牙就绪检查，通过后将地址和设备名称传给 [onReady]。
 * 封装了权限引导、蓝牙启用的处理流程，调用方只需提供地址和就绪回调。
 *
 * @param address          目标设备地址
 * @param isReconnection   是否为重连场景（影响后续弹窗行为）
 * @param onShowPermissionGuide 权限不足时回调，(address, isReconnection)
 * @param onBluetoothDisabled   蓝牙未开启时回调，(address, isReconnection)
 * @param onReady           权限和蓝牙均就绪后回调
 */
fun ensureBluetoothReadyForConnect(
    requiredPermissions: List<String>,
    context: Context,
    address: String,
    isReconnection: Boolean,
    onShowPermissionGuide: (String, Boolean) -> Unit,
    onBluetoothDisabled: (String, Boolean) -> Unit,
    onReady: () -> Unit
) {
    ensureBluetoothReady(
        requiredPermissions = requiredPermissions,
        context = context,
        showPermissionGuide = { onShowPermissionGuide(address, isReconnection) },
        onBluetoothDisabled = { onBluetoothDisabled(address, isReconnection) },
        onReady = onReady
    )
}

/**
 * 执行挂起的蓝牙连接操作。
 *
 * 在蓝牙权限/启用授权回调中调用，根据 pending 信息分发到正确的操作：
 * - [pendingAddress] != null → 连接设备（重连走 connectToDevice，配网走 connectForPairing）
 * - [pendingAddress] == null → 启动 BLE 扫描
 *
 * @param homeViewModel    ViewModel 实例
 * @param pendingAddress   挂起的设备地址（null 表示仅启动扫描）
 * @param isReconnection   是否为重连场景
 * @param onPairingSetup   配网场景回调，用于 UI 层设置 pendingPairingDeviceAddress
 */
fun executePendingConnect(
    homeViewModel: HomeViewModel,
    pendingAddress: String?,
    isReconnection: Boolean,
    onPairingSetup: (String) -> Unit = {}
) {
    if (pendingAddress != null) {
        if (isReconnection) {
            homeViewModel.connectToDevice(pendingAddress)
        } else {
            homeViewModel.connectForPairing(pendingAddress)
            onPairingSetup(pendingAddress)
        }
    } else {
        homeViewModel.startScan()
    }
}
