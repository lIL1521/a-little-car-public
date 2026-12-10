package com.carcontrol.app.ui.screens

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import com.carcontrol.app.ui.screens.sec_component.DialogCard
import com.carcontrol.app.ui.screens.sec_component.DialogHeader
import com.carcontrol.app.ui.screens.sec_component.InfoRow
import com.carcontrol.app.ui.screens.sec_component.SectionDivider
import com.carcontrol.app.willdo.data.model.BleConnectionState
import com.carcontrol.app.willdo.data.model.CarDevice
import com.carcontrol.app.willdo.data.model.CarStateMessage
import com.carcontrol.app.willdo.data.model.MqttConnectionState

@Composable
fun DeviceDetailDialog(
    onDismiss: () -> Unit,
    currentDevice: CarDevice? = null,
    mqttState: MqttConnectionState = MqttConnectionState.DISCONNECTED,
    bleState: BleConnectionState = BleConnectionState.DISCONNECTED,
    carState: CarStateMessage = CarStateMessage(),
    latencyMs: Int? = null,
    serverLatencyMs: Int? = null
) {
    val ip = "--" // 需第三方配合
    val latency = latencyMs?.let { "${it}ms" } ?: "--"
    val serverLatency = serverLatencyMs?.let { "${it}ms" } ?: "--"
    val deviceName = currentDevice?.alias?.ifBlank { currentDevice.bleMac } ?: "--"
    val bleAddress = currentDevice?.bleMac?.ifBlank { "--" } ?: "--"
    val wifiSsid = currentDevice?.wifiSsid?.ifBlank { "--" } ?: "--"
    val mqttBroker = currentDevice?.mqttCredential?.brokerUrl?.ifBlank { "--" } ?: "--"
    val mqttClientId = currentDevice?.mqttCredential?.clientId?.ifBlank { "--" } ?: "--"

    val connectionTime = if (currentDevice != null) {
        val ts = currentDevice.lastConnected
        if (ts > 0) {
            java.text.SimpleDateFormat("yyyy-MM-dd HH:mm:ss", java.util.Locale.getDefault())
                .format(java.util.Date(ts))
        } else "--"
    } else "--"

    // 在线状态
    val onlineStatus = when {
        mqttState == MqttConnectionState.CONNECTED -> "MQTT 在线"
        bleState == BleConnectionState.CONNECTED -> "BLE 在线"
        mqttState == MqttConnectionState.RECONNECTING -> "MQTT 重连中"
        currentDevice != null -> "离线"
        else -> "--"
    }
    val onlineColor = when {
        mqttState == MqttConnectionState.CONNECTED -> Color(0xFF4CAF50)
        bleState == BleConnectionState.CONNECTED -> Color(0xFF2196F3)
        mqttState == MqttConnectionState.RECONNECTING -> Color(0xFFFF9800)
        currentDevice != null -> Color(0xFF9E9E9E)
        else -> Color(0xFF9E9E9E)
    }

    // 通道状态
    val channelLabel = when {
        mqttState == MqttConnectionState.CONNECTED -> "MQTT"
        bleState == BleConnectionState.CONNECTED -> "BLE"
        else -> "离线"
    }

    // 速度/电量
    val speed = "${carState.speed}%"
    val battery = "${carState.battery}%"
    val faultCode = if (carState.faultCode != 0) "故障码: ${carState.faultCode}" else "无"

    DialogCard(onDismiss = onDismiss) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(20.dp),
            verticalArrangement = androidx.compose.foundation.layout.Arrangement.spacedBy(16.dp)
        ) {
            DialogHeader(
                title = "设备详细信息",
                onDismiss = onDismiss
            )

            SectionDivider()

            // 基本信息
            InfoRow(label = "设备名称", value = deviceName)
            InfoRow(label = "小车 BLE 地址", value = bleAddress)
            InfoRow(label = "连接 WiFi", value = wifiSsid)
           // InfoRow(label = "小车 IP 地址", value = ip)
            InfoRow(label = "连接时间", value = connectionTime)

            SectionDivider()

            // 连接状态
            InfoRow(label = "在线状态", value = onlineStatus, valueColor = onlineColor)
            InfoRow(label = "当前通道", value = channelLabel)
            InfoRow(label = "指令延迟", value = latency)
            InfoRow(label = "服务器延迟", value = serverLatency)

            SectionDivider()

            // MQTT 信息
            InfoRow(label = "MQTT 服务器", value = mqttBroker)
            InfoRow(label = "MQTT 客户端 ID", value = mqttClientId)

            SectionDivider()

            // 小车状态
            InfoRow(label = "当前速度", value = speed)
            InfoRow(label = "电池电量", value = battery)
            InfoRow(label = "故障信息", value = faultCode)

            SectionDivider()

            OutlinedButton(
                onClick = onDismiss,
                modifier = Modifier
                    .fillMaxWidth()
                    .height(48.dp),
                shape = RoundedCornerShape(12.dp),
                colors = ButtonDefaults.outlinedButtonColors(
                    contentColor = MaterialTheme.colorScheme.primary
                )
            ) {
                Text("关闭")
            }
        }
    }
}

@Preview(showBackground = true, showSystemUi = true)
@Composable
private fun DeviceDetailDialogPreview() {
    DeviceDetailDialog(onDismiss = {}, currentDevice = null)
}
