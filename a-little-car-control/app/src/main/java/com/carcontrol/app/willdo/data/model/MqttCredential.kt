package com.carcontrol.app.willdo.data.model

import com.google.gson.annotations.SerializedName

data class MqttCredential(
    @SerializedName("client_id")
    val clientId: String,
    @SerializedName("password")
    val password: String,
    @SerializedName("broker_url")
    val brokerUrl: String
)