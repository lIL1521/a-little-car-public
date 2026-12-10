package com.carcontrol.app.ui.screens.sec_component

import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.res.painterResource
import com.carcontrol.app.R

@Composable
fun HomeReconnectConfirmDialog(
    deviceName: String,
    onConfirm: () -> Unit,
    onDismiss: () -> Unit
) {
    AlertDialog(
        onDismissRequest = onDismiss,
        icon = {
            Icon(
                painter = painterResource(R.drawable.bluetooth_fill),
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary
            )
        },
        title = { Text("设备重连") },
        text = { Text("当前连接已断开，是否需要重新连接「$deviceName」？\n\n将自动通过蓝牙连接设备并触发网络恢复。") },
        confirmButton = {
            TextButton(onClick = onConfirm) { Text("重新连接") }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) { Text("取消") }
        }
    )
}

@Composable
fun HomeRepairConfirmDialog(
    deviceName: String,
    onConfirm: () -> Unit,
    onDismiss: () -> Unit
) {
    AlertDialog(
        onDismissRequest = onDismiss,
        icon = {
            Icon(
                painter = painterResource(R.drawable.bluetooth_fill),
                contentDescription = null,
                tint = MaterialTheme.colorScheme.error
            )
        },
        title = { Text("重新配对设备") },
        text = { Text("确定要重新配对「$deviceName」吗？\n\n重新配对将清除该设备的当前配置，需要重新完成配网引导的四个步骤。") },
        confirmButton = {
            TextButton(onClick = onConfirm) { Text("确定重新配对", color = MaterialTheme.colorScheme.error) }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) { Text("取消") }
        }
    )
}

@Composable
fun HomePermissionGuideDialog(
    onRequestPermission: () -> Unit,
    onDismiss: () -> Unit
) {
    AlertDialog(
        onDismissRequest = onDismiss,
        icon = {
            Icon(
                painter = painterResource(R.drawable.bluetooth_fill),
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary
            )
        },
        title = { Text("需要位置与蓝牙权限") },
        text = {
            Text("搜索和连接附近的蓝牙小车设备需要以下权限：\n\n• 附近设备权限 — 扫描蓝牙 LE 设备\n• 位置权限 — Android 12+ 要求蓝牙扫描需要位置权限\n• WiFi 设备权限 — 自动获取当前 WiFi 信息\n\n这些权限仅用于发现和连接小车，不会收集其他位置信息。")
        },
        confirmButton = {
            TextButton(onClick = onRequestPermission) { Text("去授权") }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) { Text("取消") }
        }
    )
}

@Composable
fun HomeBluetoothEnableDialog(
    onEnable: () -> Unit,
    onDismiss: () -> Unit
) {
    AlertDialog(
        onDismissRequest = onDismiss,
        icon = {
            Icon(
                painter = painterResource(R.drawable.bluetooth_fill),
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary
            )
        },
        title = { Text("需要开启蓝牙") },
        text = { Text("搜索蓝牙设备需要开启蓝牙功能，是否开启？") },
        confirmButton = { TextButton(onClick = onEnable) { Text("去开启") } },
        dismissButton = { TextButton(onClick = onDismiss) { Text("取消") } }
    )
}
