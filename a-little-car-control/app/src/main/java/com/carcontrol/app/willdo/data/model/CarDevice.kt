package com.carcontrol.app.willdo.data.model

import com.google.gson.annotations.SerializedName

data class CarDevice(
    @SerializedName("ble_mac")
    val bleMac: String,
    @SerializedName("alias")
    val alias: String,
    @SerializedName("wifi_ssid")
    val wifiSsid: String? = null,
    @SerializedName("wifi_password")
    val wifiPassword: String? = null,
    @SerializedName("mqtt_credential")
    val mqttCredential: MqttCredential? = null,
    @SerializedName("last_connected")
    val lastConnected: Long = System.currentTimeMillis()
)