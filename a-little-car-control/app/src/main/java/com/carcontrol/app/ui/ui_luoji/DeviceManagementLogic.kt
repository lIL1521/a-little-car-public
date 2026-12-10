package com.carcontrol.app.ui.ui_luoji

/**
 * 设备管理业务逻辑
 * 处理设备状态颜色映射、确认消息等
 */
object DeviceManagementLogic {

    /**
     * 设备状态颜色映射
     */
    val statusColors: Map<String, Long> = mapOf(
        "MQTT" to 0xFF4CAF50,
        "BLE" to 0xFF2196F3,
        "离线" to 0xFF9E9E9E
    )

    /**
     * 获取解绑确认消息
     */
    fun getUnbindMessage(deviceAlias: String): String {
        return "确定要解除与「${deviceAlias}」的绑定吗？"
    }

    /**
     * 获取重置网络确认消息
     */
    fun getResetNetworkMessage(deviceAlias: String): String {
        return "确定要重置「${deviceAlias}」的网络配置吗？\n此操作将清除所有网络设置。"
    }
}
