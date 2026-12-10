package com.carcontrol.app.ui.screens.sec_component

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp

/**
 * 紧凑数据面板 — 显示三个指标（速度/电量/延迟）
 * 从 ControlScreen 提取
 *
 * @param speed 小车实时速度 (0~100)
 * @param battery 电量百分比 (0~100)
 * @param latencyMs 指令延迟毫秒数（null 时不显示）
 * @param serverLatencyMs 服务器 RTT 毫秒数（null 时不显示）
 */
@Composable
fun CompactDataPanel(
    modifier: Modifier = Modifier,
    onClick: () -> Unit = {},
    speed: Int = 0,
    battery: Int = 0,
    latencyMs: Int? = null,
    serverLatencyMs: Int? = null
) {
    Card(
        modifier = modifier
            .fillMaxWidth()
            .clickable(onClick = onClick),
        shape = RoundedCornerShape(12.dp),
        colors = CardDefaults.cardColors(
            containerColor = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.4f)
        )
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp, vertical = 12.dp),
            horizontalArrangement = Arrangement.SpaceEvenly
        ) {
            CompactMetric(label = "速度", value = speed.toString(), unit = "", color = MaterialTheme.colorScheme.primary)
            CompactMetric(label = "电量", value = battery.toString(), unit = "%", color = MaterialTheme.colorScheme.tertiary)
            CompactMetric(
                label = "指令延迟",
                value = latencyMs?.toString() ?: "--",
                unit = latencyMs?.let { "ms" } ?: "",
                color = MaterialTheme.colorScheme.secondary
            )
            CompactMetric(
                label = "服务器延迟",
                value = serverLatencyMs?.toString() ?: "--",
                unit = serverLatencyMs?.let { "ms" } ?: "",
                color = MaterialTheme.colorScheme.secondary
            )
        }
    }
}

/**
 * 紧凑指标项 — 单行 Label + Value + Unit
 */
@Composable
fun CompactMetric(
    label: String,
    value: String,
    unit: String,
    color: Color,
    modifier: Modifier = Modifier
) {
    Column(
        modifier = modifier,
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f)
        )
        Row(verticalAlignment = Alignment.Bottom) {
            Text(
                text = value,
                style = MaterialTheme.typography.titleLarge,
                color = color
            )
            if (unit.isNotEmpty()) {
                Text(
                    text = unit,
                    style = MaterialTheme.typography.labelSmall,
                    color = color.copy(alpha = 0.7f),
                    modifier = Modifier.padding(bottom = 4.dp)
                )
            }
        }
    }
}
