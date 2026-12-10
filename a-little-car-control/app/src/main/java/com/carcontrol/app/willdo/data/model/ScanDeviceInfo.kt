package com.carcontrol.app.willdo.data.model

/**
 * BLE 扫描到的设备信息（UI 层使用）
 */
data class ScanDeviceInfo(
    val name: String,
    val address: String,
    val connectionState: BleConnectionState = BleConnectionState.DISCONNECTED
)
