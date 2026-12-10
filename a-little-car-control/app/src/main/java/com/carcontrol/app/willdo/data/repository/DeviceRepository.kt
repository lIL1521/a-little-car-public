package com.carcontrol.app.willdo.data.repository

import com.carcontrol.app.willdo.data.local.SecureStorage
import com.carcontrol.app.willdo.data.model.CarDevice
import com.carcontrol.app.willdo.data.model.MqttCredential
import javax.inject.Inject
import javax.inject.Singleton

@Singleton
class DeviceRepository @Inject constructor(
    private val storage: SecureStorage
) {

    fun getDevices(): List<CarDevice> = storage.getDevices()

    fun getCurrentDevice(): CarDevice? {
        val mac = storage.getCurrentDeviceMac() ?: return null
        return storage.getDevices().find { it.bleMac == mac }
    }

    fun addDevice(device: CarDevice) {
        storage.addDevice(device)
    }

    fun removeDevice(bleMac: String) {
        storage.removeDevice(bleMac)
        if (storage.getCurrentDeviceMac() == bleMac) {
            storage.saveCurrentDeviceMac("")
        }
    }

    fun setCurrentDevice(bleMac: String) {
        storage.saveCurrentDeviceMac(bleMac)
    }

    fun updateDeviceCredential(bleMac: String, credential: MqttCredential) {
        val devices = storage.getDevices().toMutableList()
        val idx = devices.indexOfFirst { it.bleMac == bleMac }
        if (idx >= 0) {
            devices[idx] = devices[idx].copy(mqttCredential = credential)
            storage.saveDevices(devices)
        }
    }

    /** 更新设备 WiFi 凭据（安全存储） */
    fun updateDeviceWifi(bleMac: String, ssid: String, password: String) {
        val devices = storage.getDevices().toMutableList()
        val idx = devices.indexOfFirst { it.bleMac == bleMac }
        if (idx >= 0) {
            devices[idx] = devices[idx].copy(wifiSsid = ssid, wifiPassword = password)
            storage.saveDevices(devices)
        }
    }
}