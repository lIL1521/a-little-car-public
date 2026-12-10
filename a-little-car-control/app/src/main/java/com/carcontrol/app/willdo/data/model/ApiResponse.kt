package com.carcontrol.app.willdo.data.model

import com.squareup.moshi.Json
import com.squareup.moshi.JsonClass

@JsonClass(generateAdapter = true)
data class LoginRequest(
    @Json(name = "username") val username: String,
    @Json(name = "password") val password: String
)

@JsonClass(generateAdapter = true)
data class LoginResponse(
    @Json(name = "token") val token: String,
    // 旧版服务器登录响应可能不带 mqtt_broker，缺失时置空，避免 Moshi 解析抛异常导致 token 刷新失败
    @Json(name = "mqtt_broker") val mqttBroker: String? = null
)

@JsonClass(generateAdapter = true)
data class MqttCredentialResponse(
    @Json(name = "mqtt_client_id") val clientId: String,
    @Json(name = "mqtt_password") val password: String,
    @Json(name = "mqtt_broker") val brokerUrl: String
)

@JsonClass(generateAdapter = true)
data class CarStateMessage(
    @Json(name = "speed") val speed: Int = 0,
    @Json(name = "battery") val battery: Int = 0,
    @Json(name = "fault_code") val faultCode: Int = 0,
    @Json(name = "channel") val channel: String = "mqtt",
    @Json(name = "ts") val timestamp: Long = 0L
)

@JsonClass(generateAdapter = true)
data class CarControlMessage(
    @Json(name = "action") val action: String,
    @Json(name = "speed_x") val speedX: Float = 0f,
    @Json(name = "speed_y") val speedY: Float = 0f,
    @Json(name = "steering") val steering: Float = 0f,
    @Json(name = "speed") val speed: Int = 0,
    @Json(name = "duration_ms") val durationMs: Long = 0,
    @Json(name = "ts") val timestamp: Long = System.currentTimeMillis()
)

@JsonClass(generateAdapter = true)
data class DeviceResponse(
    @Json(name = "ble_mac") val bleMac: String,
    @Json(name = "alias") val alias: String = "",
    @Json(name = "mqtt_client_id") val mqttClientId: String? = null,
    @Json(name = "wifi_ssid") val wifiSsid: String? = null
)