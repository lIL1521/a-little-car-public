package com.carcontrol.app.willdo.data.model

sealed class ChannelState {
    data object MqttOnly : ChannelState()
    data object BleOnly : ChannelState()
    data object Switching : ChannelState()
    data object Offline : ChannelState()

    val label: String
        get() = when (this) {
            is MqttOnly -> "MQTT"
            is BleOnly -> "BLE"
            is Switching -> "切换中"
            is Offline -> "离线"
        }
}

enum class MqttConnectionState {
    CONNECTED, DISCONNECTED, RECONNECTING
}

enum class BleConnectionState {
    CONNECTED, DISCONNECTED, CONNECTING
}