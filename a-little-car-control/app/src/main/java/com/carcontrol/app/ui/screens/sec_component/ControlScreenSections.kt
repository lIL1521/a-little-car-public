package com.carcontrol.app.ui.screens.sec_component

import android.Manifest
import android.content.pm.PackageManager
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.unit.dp
import com.carcontrol.app.R
import com.carcontrol.app.ui.screens.VoiceControlSheet
import com.carcontrol.app.ui.ui_luoji.DebugModeState
import com.carcontrol.app.willdo.data.model.BleConnectionState
import com.carcontrol.app.willdo.data.model.ChannelState
import com.carcontrol.app.willdo.data.model.MqttConnectionState

@Composable
fun ChannelStatusRow(
    channelState: ChannelState,
    mqttState: MqttConnectionState = MqttConnectionState.DISCONNECTED,
    bleState: BleConnectionState = BleConnectionState.DISCONNECTED,
    onMqttReconnect: () -> Unit = {}
) {
    val mqttSelected = channelState is ChannelState.MqttOnly
    val bleSelected = channelState is ChannelState.BleOnly

    val mqttColor = when (mqttState) {
        MqttConnectionState.CONNECTED -> MaterialTheme.colorScheme.tertiary
        MqttConnectionState.RECONNECTING -> MaterialTheme.colorScheme.error
        MqttConnectionState.DISCONNECTED -> MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.4f)
    }
    val bleColor = when (bleState) {
        BleConnectionState.CONNECTED -> MaterialTheme.colorScheme.primary
        BleConnectionState.CONNECTING -> MaterialTheme.colorScheme.error
        BleConnectionState.DISCONNECTED -> MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.4f)
    }
    val mqttLabel = when (mqttState) {
        MqttConnectionState.CONNECTED -> "MQTT"
        MqttConnectionState.RECONNECTING -> "MQTT (重连)"
        MqttConnectionState.DISCONNECTED -> "MQTT (离线)"
    }
    val bleLabel = when (bleState) {
        BleConnectionState.CONNECTED -> "BLE"
        BleConnectionState.CONNECTING -> "BLE (连接中)"
        BleConnectionState.DISCONNECTED -> "BLE (离线)"
    }

    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        FilterChip(
            selected = mqttSelected,
            onClick = {
                if (mqttState != MqttConnectionState.CONNECTED) onMqttReconnect()
            },
            label = {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box(
                        modifier = Modifier
                            .size(8.dp)
                            .background(mqttColor, shape = CircleShape)
                    )
                    Spacer(modifier = Modifier.width(8.dp))
                    Text(mqttLabel, style = MaterialTheme.typography.labelSmall)
                }
            },
            colors = FilterChipDefaults.filterChipColors(
                containerColor = if (mqttState == MqttConnectionState.CONNECTED)
                    MaterialTheme.colorScheme.tertiary.copy(alpha = 0.15f)
                else MaterialTheme.colorScheme.surface
            )
        )
        FilterChip(
            selected = bleSelected,
            onClick = { },
            label = {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box(
                        modifier = Modifier
                            .size(8.dp)
                            .background(bleColor, shape = CircleShape)
                    )
                    Spacer(modifier = Modifier.width(8.dp))
                    Text(bleLabel, style = MaterialTheme.typography.labelSmall)
                }
            },
            colors = FilterChipDefaults.filterChipColors(
                containerColor = if (bleState == BleConnectionState.CONNECTED)
                    MaterialTheme.colorScheme.primary.copy(alpha = 0.15f)
                else MaterialTheme.colorScheme.surface
            )
        )
    }
}

@Composable
fun ControlActionBar(
    showVoiceSheet: Boolean,
    onShowVoiceSheetChange: (Boolean) -> Unit,
    isVoiceConfigured: Boolean,
    isLlmConfigured: Boolean,
    onConfigNotReady: () -> Unit,
    onEmergencyStop: () -> Unit,
    onSwitchChannel: () -> Unit,
    onVoiceTextResult: (String) -> Unit,
    modifier: Modifier = Modifier
) {
    val voiceCtx = LocalContext.current
    val isDebugOn = DebugModeState.isEnabled.value
    val bypassActive = DebugModeState.voiceBypassConfigCheck.value

    val micPermissionLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.RequestPermission()
    ) { granted ->
        if (granted) {
            if (isDebugOn && bypassActive) {
                onShowVoiceSheetChange(true)
            } else if (isVoiceConfigured && isLlmConfigured) {
                onShowVoiceSheetChange(true)
            } else {
                onConfigNotReady()
            }
        } else {
            Toast.makeText(voiceCtx, "需要麦克风权限才能使用语音控制", Toast.LENGTH_SHORT).show()
        }
    }

    Row(
        modifier = modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        OutlinedButton(
            onClick = onSwitchChannel,
            modifier = Modifier
                .height(48.dp)
                .weight(1f),
            shape = RoundedCornerShape(12.dp)
        ) {
            Icon(
                painter = painterResource(R.drawable.ic_account_box),
                contentDescription = null,
                modifier = Modifier.size(20.dp)
            )
            Spacer(modifier = Modifier.width(8.dp))
            Text("切换通道")
        }

        Box(
            modifier = Modifier
                .height(48.dp)
                .weight(1f)
                .padding(horizontal = 4.dp)
                .combinedClickable(
                    onClick = {
                        val micGranted = androidx.core.content.ContextCompat.checkSelfPermission(
                            voiceCtx, Manifest.permission.RECORD_AUDIO
                        ) == PackageManager.PERMISSION_GRANTED
                        if (!micGranted) {
                            micPermissionLauncher.launch(Manifest.permission.RECORD_AUDIO)
                        } else if (isDebugOn && bypassActive) {
                            onShowVoiceSheetChange(true)
                        } else if (isVoiceConfigured && isLlmConfigured) {
                            onShowVoiceSheetChange(true)
                        } else {
                            onConfigNotReady()
                        }
                    },
                    onLongClick = {
                        if (isDebugOn) {
                            DebugModeState.toggleVoiceBypass()
                            val msg = if (DebugModeState.voiceBypassConfigCheck.value)
                                "语音输入将不再检查配置"
                            else
                                "语音输入已恢复正常模式"
                            Toast.makeText(voiceCtx, msg, Toast.LENGTH_SHORT).show()
                        }
                    }
                )
        ) {
            Surface(
                modifier = Modifier.fillMaxSize(),
                shape = RoundedCornerShape(12.dp),
                color = if (isDebugOn && bypassActive)
                    MaterialTheme.colorScheme.tertiary
                else
                    MaterialTheme.colorScheme.primary,
                contentColor = MaterialTheme.colorScheme.onPrimary
            ) {
                Row(
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(horizontal = 12.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.Center
                ) {
                    Icon(
                        painter = painterResource(R.drawable.microphone_outline),
                        contentDescription = "语音控制",
                        modifier = Modifier.size(20.dp)
                    )
                    Spacer(modifier = Modifier.width(6.dp))
                    Text(text = if (isDebugOn && bypassActive) "语音(D)" else "语音")
                }
            }
        }

        Button(
            onClick = onEmergencyStop,
            modifier = Modifier
                .height(48.dp)
                .weight(1f),
            shape = RoundedCornerShape(12.dp),
            colors = ButtonDefaults.buttonColors(containerColor = MaterialTheme.colorScheme.error)
        ) {
            Icon(
                painter = painterResource(R.drawable.ic_favorite),
                contentDescription = null,
                modifier = Modifier.size(20.dp)
            )
            Spacer(modifier = Modifier.width(8.dp))
            Text("紧急停止")
        }
    }

    VoiceControlSheet(
        visible = showVoiceSheet,
        onDismiss = { onShowVoiceSheetChange(false) },
        onTextResult = onVoiceTextResult
    )
}
