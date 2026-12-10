package com.carcontrol.app.ui.ui_luoji

import android.Manifest
import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.PackageManager
import androidx.core.content.ContextCompat
import com.carcontrol.app.ui.viewmodel.HomeViewModel
import com.carcontrol.app.willdo.data.model.CarDevice

data class BoundDevice(
    val id: String,
    val alias: String,
    val mac: String,
    val status: String
)

/**
 * 按 MAC 地址从扫描结果中查找 BLE 设备名（配网完成后用于持久化显示名）
 * 调用方需确保 BLE 扫描权限已授予
 */
@SuppressLint("MissingPermission")
fun findDeviceNameByAddress(
    scanResults: List<android.bluetooth.le.ScanResult>,
    mac: String
): String? {
    return scanResults.firstOrNull { result ->
        try { result.device?.address == mac } catch (_: Exception) { false }
    }?.device?.name?.takeIf { it.isNotBlank() }
}

fun buildBoundDevices(devices: List<CarDevice>): List<BoundDevice> {
    return devices.mapIndexed { index, device ->
        BoundDevice(
            id = device.bleMac.ifEmpty { index.toString() },
            alias = device.alias.ifBlank { device.bleMac },
            mac = device.bleMac,
            status = if (device.mqttCredential != null) "MQTT" else "离线"
        )
    }
}

fun startBleScan(
    homeViewModel: HomeViewModel,
    requiredPermissions: List<String>,
    context: Context,
    onBluetoothDisabled: (() -> Unit)? = null,
    showPermissionGuide: (() -> Unit)? = null
) {
    val allGranted = requiredPermissions.all {
        ContextCompat.checkSelfPermission(context, it) == PackageManager.PERMISSION_GRANTED
    }
    if (!allGranted) {
        showPermissionGuide?.invoke()
        return
    }

    val bm = context.getSystemService(Context.BLUETOOTH_SERVICE) as? android.bluetooth.BluetoothManager
    val btAdapter = bm?.adapter
    if (btAdapter?.isEnabled != true) {
        onBluetoothDisabled?.invoke()
        return
    }

    homeViewModel.startScan()
}

/**
 * 检查蓝牙相关权限和蓝牙开关是否就绪。
 * 若权限未授予则调用 [showPermissionGuide]；
 * 若蓝牙未开启则调用 [onBluetoothDisabled]；
 * 全部通过后调用 [onReady]。
 */
fun ensureBluetoothReady(
    requiredPermissions: List<String>,
    context: Context,
    showPermissionGuide: () -> Unit,
    onBluetoothDisabled: () -> Unit,
    onReady: () -> Unit
) {
    val allGranted = requiredPermissions.all {
        ContextCompat.checkSelfPermission(context, it) == PackageManager.PERMISSION_GRANTED
    }
    if (!allGranted) {
        showPermissionGuide()
        return
    }

    val bm = context.getSystemService(Context.BLUETOOTH_SERVICE) as? android.bluetooth.BluetoothManager
    val btAdapter = bm?.adapter
    if (btAdapter?.isEnabled != true) {
        onBluetoothDisabled()
        return
    }

    onReady()
}

/**
 * 获取设备显示名称（优先使用别名，回退到 MAC 地址）
 */
fun deviceDisplayName(devices: List<CarDevice>, mac: String): String =
    devices.find { it.bleMac == mac }?.alias?.ifBlank { mac } ?: mac

fun requiredHomePermissions(): List<String> {
    return buildList {
        add(Manifest.permission.BLUETOOTH_SCAN)
        add(Manifest.permission.BLUETOOTH_CONNECT)
        add(Manifest.permission.ACCESS_FINE_LOCATION)
        if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.TIRAMISU) {
            add(Manifest.permission.NEARBY_WIFI_DEVICES)
        }
    }
}
