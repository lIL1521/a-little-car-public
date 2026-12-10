package com.carcontrol.app.domain.usecase

import com.carcontrol.app.willdo.ble.BleManager
import javax.inject.Inject

class BleScanUseCase @Inject constructor(
    private val bleManager: BleManager
) {
    val isScanning = bleManager.isScanning
    val scanResults = bleManager.scanResults

    fun startScan() {
        bleManager.startScan()
    }

    fun stopScan() {
        bleManager.stopScan()
    }
}
