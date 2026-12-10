package com.carcontrol.app.willdo.data.model

/**
 * 重连步骤
 */
enum class ReconnectionStep {
    /** BLE 连接中 */
    BLE_CONNECTING,
    /** BLE 已连接 */
    BLE_CONNECTED,
    /** 发送网络重连指令 cTW7 */
    SENDING_CTW7,
    /** 配置 MQTT 服务器 */
    CONFIGURING_MQTT,
    /** MQTT 连接中 */
    CONNECTING_MQTT,
    /** 重连完成 */
    COMPLETED,
    /** 重连失败 */
    FAILED
}

/**
 * 重连状态
 */
data class ReconnectionState(
    val isActive: Boolean = false,
    val currentStep: ReconnectionStep = ReconnectionStep.BLE_CONNECTING,
    val errorMessage: String? = null
)
