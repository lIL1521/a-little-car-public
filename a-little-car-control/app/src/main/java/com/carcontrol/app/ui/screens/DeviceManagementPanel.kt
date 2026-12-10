package com.carcontrol.app.ui.screens

import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import com.carcontrol.app.ui.screens.sec_component.SecondConfirmDialog
import com.carcontrol.app.ui.screens.sec_component.SectionDivider
import com.carcontrol.app.ui.theme.CarControlTheme
import com.carcontrol.app.ui.ui_luoji.BoundDevice
import com.carcontrol.app.ui.ui_luoji.DeviceManagementLogic

private val BoundDevice.statusColor: Color
    get() {
        val colorLong = DeviceManagementLogic.statusColors[status] ?: 0xFF9E9E9E
        return Color(colorLong)
    }

@OptIn(ExperimentalFoundationApi::class)
@Composable
fun DeviceManagementPanel(
    onDismiss: () -> Unit,
    onNavigateToPairing: () -> Unit,
    devices: List<BoundDevice> = emptyList()
) {
    var selectedDeviceId by remember { mutableStateOf(devices.firstOrNull()?.id) }
    var showActionForDevice by remember { mutableStateOf<String?>(null) }
    var showSecondConfirmFor by remember { mutableStateOf<Triple<String, String, String>?>(null) }
    // Triple: (actionType="reset"|"unbind", deviceId, deviceAlias)

    // Second confirmation (warning step before final confirm)
    if (showSecondConfirmFor != null) {
        val (actionType, deviceId, deviceAlias) = showSecondConfirmFor!!
        val title = if (actionType == "reset") "重置网络配置" else "解除绑定"
        val message = if (actionType == "reset") {
            DeviceManagementLogic.getResetNetworkMessage(deviceAlias)
        } else {
            DeviceManagementLogic.getUnbindMessage(deviceAlias)
        }
        SecondConfirmDialog(
            title = title,
            message = message,
            onDismiss = { showSecondConfirmFor = null },
            onConfirm = {
                showSecondConfirmFor = null
                if (actionType == "reset") {
                    onNavigateToPairing()
                }
            }
        )
    }

    // Long-press action dialog
    if (showActionForDevice != null) {
        val device = devices.find { it.id == showActionForDevice }
        DeviceActionDialog(
            deviceAlias = device?.alias ?: "",
            onDismiss = { showActionForDevice = null },
            onResetNetwork = {
                val id = device?.id ?: ""
                val alias = device?.alias ?: ""
                showActionForDevice = null
                showSecondConfirmFor = Triple("reset", id, alias)
            },
            onUnbind = {
                val id = device?.id ?: ""
                val alias = device?.alias ?: ""
                showActionForDevice = null
                showSecondConfirmFor = Triple("unbind", id, alias)
            }
        )
    }

    Card(
        modifier = Modifier.fillMaxWidth(),
        shape = RoundedCornerShape(12.dp),
        colors = CardDefaults.cardColors(
            containerColor = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.3f)
        )
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(16.dp)
        ) {
            // Header
            com.carcontrol.app.ui.screens.sec_component.DialogHeader(
                title = "设备管理",
                onDismiss = onDismiss
            )

            SectionDivider()

            Spacer(modifier = Modifier.height(8.dp))

            // Device list
            LazyColumn(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(240.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                items(devices) { device ->
                    val isSelected = device.id == selectedDeviceId

                    DeviceItem(
                        device = device,
                        isSelected = isSelected,
                        onClick = { selectedDeviceId = device.id },
                        onLongClick = {
                            if (devices.isNotEmpty()) {
                                showActionForDevice = device.id
                            }
                        }
                    )
                }
            }

            Spacer(modifier = Modifier.height(8.dp))

            // Hint text
            if (devices.isNotEmpty()) {
                Text(
                    text = "点击切换主控设备 · 长按更多操作",
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.6f)
                )
            }
        }
    }
}

@Composable
private fun DeviceActionDialog(
    deviceAlias: String,
    onDismiss: () -> Unit,
    onResetNetwork: () -> Unit,
    onUnbind: () -> Unit
) {
    AlertDialog(
        onDismissRequest = onDismiss,
        title = {
            Text(
                text = deviceAlias,
                style = MaterialTheme.typography.titleMedium
            )
        },
        text = {
            Column(
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Text(
                    text = "请选择操作：",
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )

                OutlinedButton(
                    onClick = onResetNetwork,
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(10.dp)
                ) {
                    Text("重置网络配置")
                }

                OutlinedButton(
                    onClick = onUnbind,
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(10.dp),
                    colors = ButtonDefaults.outlinedButtonColors(
                        contentColor = MaterialTheme.colorScheme.error
                    )
                ) {
                    Text("解除绑定")
                }
            }
        },
        confirmButton = {},
        dismissButton = {
            TextButton(onClick = onDismiss) {
                Text("取消")
            }
        }
    )
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun DeviceItem(
    device: BoundDevice,
    isSelected: Boolean,
    onClick: () -> Unit,
    onLongClick: () -> Unit
) {
    val statusColor = device.statusColor

    Card(
        modifier = Modifier
            .fillMaxWidth()
            .combinedClickable(
                onClick = onClick,
                onLongClick = onLongClick
            ),
        shape = RoundedCornerShape(10.dp),
        colors = CardDefaults.cardColors(
            containerColor = if (isSelected)
                MaterialTheme.colorScheme.primary.copy(alpha = 0.12f)
            else
                MaterialTheme.colorScheme.surface
        ),
        elevation = CardDefaults.cardElevation(
            defaultElevation = if (isSelected) 2.dp else 0.dp
        )
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(12.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            // Status indicator dot
            Box(
                modifier = Modifier
                    .size(10.dp)
                    .clip(CircleShape)
                    .background(statusColor)
            )

            Spacer(modifier = Modifier.width(12.dp))

            // Device info
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = device.alias,
                    style = MaterialTheme.typography.bodyLarge,
                    fontWeight = if (isSelected) FontWeight.Bold else FontWeight.Normal,
                    color = MaterialTheme.colorScheme.onSurface
                )
                Text(
                    text = device.mac,
                    style = MaterialTheme.typography.bodySmall,
                    fontFamily = androidx.compose.ui.text.font.FontFamily.Monospace,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }

            // Status badge
            Card(
                shape = RoundedCornerShape(6.dp),
                colors = CardDefaults.cardColors(
                    containerColor = statusColor.copy(alpha = 0.15f)
                )
            ) {
                Text(
                    text = device.status,
                    style = MaterialTheme.typography.labelSmall,
                    color = statusColor,
                    modifier = Modifier.padding(horizontal = 8.dp, vertical = 2.dp)
                )
            }
        }
    }
}

@Preview(showBackground = true, showSystemUi = true)
@Composable
private fun DeviceManagementPanelPreview() {
    CarControlTheme {
        DeviceManagementPanel(
            onDismiss = {},
            onNavigateToPairing = {},
            devices = emptyList()
        )
    }
}
