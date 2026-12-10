package com.carcontrol.app.ui.screens.sec_component

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp

/**
 * 单个颜色的 RGB 调节区 — 标题行(色点+名称+Hex值) + R/G/B 三个滑块。
 * 用于 UI 色彩调整界面中主色/次要色/强调色/深色背景色的调节。
 *
 * @param title 颜色名称（如 "主色调"）
 * @param color 当前颜色值
 * @param onColorChange 颜色变更回调
 * @param visible 是否可见（用于开关控制隐藏）
 */
@Composable
fun ColorAdjustSection(
    title: String,
    color: Color,
    onColorChange: (Color) -> Unit,
    visible: Boolean = true
) {
    if (!visible) return

    val r = (color.red * 255).toInt().coerceIn(0, 255)
    val g = (color.green * 255).toInt().coerceIn(0, 255)
    val b = (color.blue * 255).toInt().coerceIn(0, 255)

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 8.dp),
        verticalArrangement = androidx.compose.foundation.layout.Arrangement.spacedBy(8.dp)
    ) {
        // Title row with color preview dot and hex value
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(
                modifier = Modifier
                    .size(20.dp)
                    .clip(CircleShape)
                    .background(color)
            )
            Spacer(modifier = Modifier.width(10.dp))
            Text(
                text = title,
                style = MaterialTheme.typography.titleMedium,
                color = MaterialTheme.colorScheme.onBackground
            )
            Spacer(modifier = Modifier.weight(1f))
            Text(
                text = "#${Integer.toHexString(color.toArgb()).substring(2).uppercase()}",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                fontWeight = FontWeight.Medium
            )
        }

        // Red slider
        RgbSliderRow(
            label = "R",
            value = r.toFloat(),
            onValueChange = { v -> onColorChange(Color(v / 255f, color.green, color.blue)) },
            color = Color.Red
        )

        // Green slider
        RgbSliderRow(
            label = "G",
            value = g.toFloat(),
            onValueChange = { v -> onColorChange(Color(color.red, v / 255f, color.blue)) },
            color = Color(0xFF4CAF50)
        )

        // Blue slider
        RgbSliderRow(
            label = "B",
            value = b.toFloat(),
            onValueChange = { v -> onColorChange(Color(color.red, color.green, v / 255f)) },
            color = Color(0xFF42A5F5)
        )
    }
}
