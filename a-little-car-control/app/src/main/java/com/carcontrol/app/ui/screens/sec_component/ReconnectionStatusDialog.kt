package com.carcontrol.app.ui.screens.sec_component

import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.carcontrol.app.willdo.data.model.ReconnectionState
import com.carcontrol.app.willdo.data.model.ReconnectionStep

/**
 * 重连状态对话框
 * 实时显示 BLE 连接 → cTW7 发送 → MQTT 配置 → MQTT 连接的进度
 */
@Composable
fun ReconnectionStatusDialog(
    state: ReconnectionState
) {
    // 旋转动画
    val infiniteTransition = rememberInfiniteTransition(label = "reconnectRotate")
    val rotation by infiniteTransition.animateFloat(
        initialValue = 0f,
        targetValue = 360f,
        animationSpec = infiniteRepeatable(
            animation = tween(1200, easing = LinearEasing),
            repeatMode = RepeatMode.Restart
        ),
        label = "reconnectRotation"
    )

    DialogCard(onDismiss = { /* 不允许手动关闭 */ }) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(20.dp)
        ) {
            // 标题行
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = "设备重连",
                    style = MaterialTheme.typography.titleMedium,
                    color = MaterialTheme.colorScheme.onSurface
                )
                // 整体状态图标
                val isRunning = state.currentStep !in listOf(
                    ReconnectionStep.COMPLETED,
                    ReconnectionStep.FAILED
                )
                StatusIcon(
                    status = when (state.currentStep) {
                        ReconnectionStep.COMPLETED -> StepStatus.COMPLETED
                        ReconnectionStep.FAILED -> StepStatus.FAILED
                        else -> StepStatus.ACTIVE
                    },
                    modifier = Modifier
                        .size(24.dp)
                        .let { if (isRunning) it.rotate(rotation) else it }
                )
            }

            Spacer(modifier = Modifier.height(20.dp))

            // 步骤列表
            ReconnectionStepRow(
                step = ReconnectionStep.BLE_CONNECTING,
                label = "蓝牙连接中",
                currentStep = state.currentStep,
                rotation = rotation
            )
            ReconnectionStepRow(
                step = ReconnectionStep.BLE_CONNECTED,
                label = "蓝牙已连接",
                currentStep = state.currentStep
            )
            ReconnectionStepRow(
                step = ReconnectionStep.SENDING_CTW7,
                label = "发送网络重连指令",
                currentStep = state.currentStep,
                rotation = rotation
            )
            ReconnectionStepRow(
                step = ReconnectionStep.CONFIGURING_MQTT,
                label = "配置 MQTT 服务器",
                currentStep = state.currentStep,
                rotation = rotation
            )
            ReconnectionStepRow(
                step = ReconnectionStep.CONNECTING_MQTT,
                label = "MQTT 连接中",
                currentStep = state.currentStep,
                rotation = rotation
            )

            // 错误信息
            if (state.currentStep == ReconnectionStep.FAILED && state.errorMessage != null) {
                Spacer(modifier = Modifier.height(12.dp))
                Text(
                    text = state.errorMessage,
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.error,
                    modifier = Modifier.fillMaxWidth()
                )
            }

            // 完成提示
            if (state.currentStep == ReconnectionStep.COMPLETED) {
                Spacer(modifier = Modifier.height(12.dp))
                Text(
                    text = "重连成功，即将进入控制界面",
                    style = MaterialTheme.typography.bodySmall,
                    color = Color(0xFF4CAF50),
                    modifier = Modifier.fillMaxWidth()
                )
            }
        }
    }
}

/** 步骤状态 */
private enum class StepStatus { PENDING, ACTIVE, COMPLETED, FAILED }

/** 状态图标组件 */
@Composable
private fun StatusIcon(status: StepStatus, modifier: Modifier = Modifier) {
    val (text, color) = when (status) {
        StepStatus.COMPLETED -> "✓" to Color(0xFF4CAF50)
        StepStatus.FAILED -> "✕" to MaterialTheme.colorScheme.error
        StepStatus.ACTIVE -> "◎" to MaterialTheme.colorScheme.primary
        StepStatus.PENDING -> "○" to MaterialTheme.colorScheme.onSurface.copy(alpha = 0.25f)
    }
    Text(
        text = text,
        color = color,
        style = MaterialTheme.typography.titleMedium,
        fontWeight = FontWeight.Bold,
        modifier = modifier
    )
}

/**
 * 单步状态行
 */
@Composable
private fun ReconnectionStepRow(
    step: ReconnectionStep,
    label: String,
    currentStep: ReconnectionStep,
    rotation: Float = 0f
) {
    val isActive = currentStep == step
    val isCompleted = currentStep.ordinal > step.ordinal ||
            (currentStep == ReconnectionStep.COMPLETED)
    val isFailed = currentStep == ReconnectionStep.FAILED && isActive

    val status: StepStatus
    val textWeight: FontWeight
    val textColor: Color

    when {
        isFailed -> {
            status = StepStatus.FAILED
            textWeight = FontWeight.Normal
            textColor = MaterialTheme.colorScheme.error
        }
        isCompleted -> {
            status = StepStatus.COMPLETED
            textWeight = FontWeight.Normal
            textColor = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f)
        }
        isActive -> {
            status = StepStatus.ACTIVE
            textWeight = FontWeight.Bold
            textColor = MaterialTheme.colorScheme.onSurface
        }
        else -> {
            status = StepStatus.PENDING
            textWeight = FontWeight.Normal
            textColor = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.35f)
        }
    }

    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 6.dp),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        StatusIcon(
            status = status,
            modifier = Modifier
                .size(20.dp)
                .let { mod ->
                    if (isActive && !isFailed && step != ReconnectionStep.BLE_CONNECTED) {
                        mod.rotate(rotation)
                    } else mod
                }
        )
        Text(
            text = label,
            style = MaterialTheme.typography.bodyMedium,
            fontWeight = textWeight,
            color = textColor
        )
    }
}
