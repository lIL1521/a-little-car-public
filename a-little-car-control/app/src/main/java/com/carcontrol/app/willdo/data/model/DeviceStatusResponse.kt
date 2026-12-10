package com.carcontrol.app.willdo.data.model

import com.squareup.moshi.Json
import com.squareup.moshi.JsonClass

@JsonClass(generateAdapter = true)
data class DeviceStatusResponse(
    // 服务器状态响应可能缺字段（旧版服务器），缺失时置空/默认，避免 Moshi 解析抛异常
    // 导致 checkDeviceOnlineFromServer 误报「服务器错误」；业务仅使用 online
    @Json(name = "ble_mac")
    val bleMac: String? = null,
    @Json(name = "mqtt_client_id")
    val mqttClientId: String? = null,
    @Json(name = "online")
    val online: Boolean = false
)
