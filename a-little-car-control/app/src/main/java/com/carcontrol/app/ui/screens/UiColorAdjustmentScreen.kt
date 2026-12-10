package com.carcontrol.app.ui.screens

import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import com.carcontrol.app.R
import com.carcontrol.app.ui.screens.sec_component.ColorAdjustSection
import com.carcontrol.app.ui.screens.sec_component.ColorSwatch
import com.carcontrol.app.ui.screens.sec_component.SectionDivider
import com.carcontrol.app.ui.screens.sec_component.SettingsSwitchRow
import com.carcontrol.app.ui.theme.CarControlTheme
import com.carcontrol.app.ui.theme.ColorOverridesState

/**
 * UI 色彩调整界面
 *
 * 允许用户实时调整 主色/次要色/强调色 以及深色背景色的 RGB 分量，
 * 并支持自动深色模式跟随、系统配色一键切换。
 */
@Composable
fun UiColorAdjustmentScreen(
    colorOverrides: ColorOverridesState,
    onBack: () -> Unit,
    onSave: () -> Unit = {}
) {
    // 颜色变化时自动持久化到 DataStore
    LaunchedEffect(
        colorOverrides.primary,
        colorOverrides.secondary,
        colorOverrides.tertiary,
        colorOverrides.darkBackground,
        colorOverrides.darkSurface,
        colorOverrides.darkSurfaceVariant,
        colorOverrides.darkOutline,
        colorOverrides.autoDarkMode,
        colorOverrides.useSystemColors,
        colorOverrides.isDarkTheme
    ) {
        onSave()
    }

    BackHandler(onBack = onBack)

    val scrollState = rememberScrollState()
    val isDark = colorOverrides.isDarkTheme
    val useSystemColors = colorOverrides.useSystemColors
    val autoDark = colorOverrides.autoDarkMode

    // Show dark adjustment only in dark mode (or autoDark + currently dark)
    val showDarkAdjustment = !autoDark && isDark

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(MaterialTheme.colorScheme.background)
            .windowInsetsPadding(WindowInsets.statusBars)
            .verticalScroll(scrollState)
            .padding(horizontal = 16.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        // ── Top bar ──
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(
                text = "‹ 返回",
                style = MaterialTheme.typography.titleMedium,
                color = MaterialTheme.colorScheme.primary,
                modifier = Modifier
                    .clip(RoundedCornerShape(8.dp))
                    .clickable(onClick = onBack)
                    .padding(vertical = 4.dp, horizontal = 2.dp)
            )
            Spacer(modifier = Modifier.width(12.dp))
            Text(
                text = "UI 色彩调整",
                style = MaterialTheme.typography.headlineSmall,
                color = MaterialTheme.colorScheme.onBackground
            )
        }

        // ── Live preview card ──
        ColorPreviewCard(
            primary = colorOverrides.primary,
            secondary = colorOverrides.secondary,
            tertiary = colorOverrides.tertiary
        )

        SectionDivider()

        // ── Auto Dark Mode switch ──
        SettingsSwitchRow(
            icon = R.drawable.settings_5_line,
            title = "自动深色模式",
            summary = if (autoDark) "跟随系统深色模式" else "手动控制",
            checked = autoDark,
            onCheckedChange = { colorOverrides.autoDarkMode = it }
        )

        // ── System Color Scheme switch ──
        SettingsSwitchRow(
            icon = R.drawable.settings_5_line,
            title = "系统配色",
            summary = if (useSystemColors) "使用系统默认配色" else "使用自定义配色",
            checked = useSystemColors,
            onCheckedChange = { colorOverrides.useSystemColors = it }
        )

        if (useSystemColors) {
            // ── Hint when system colors are active ──
            Card(
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = CardDefaults.cardColors(
                    containerColor = MaterialTheme.colorScheme.primary.copy(alpha = 0.1f)
                )
            ) {
                Text(
                    text = "系统配色已启用，色彩调整项已自动隐藏。\n关闭「系统配色」开关后可恢复自定义调整。",
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.padding(16.dp)
                )
            }
        }

        // ── Accent color adjustments (hidden when useSystemColors) ──
        AnimatedVisibility(
            visible = !useSystemColors,
            enter = fadeIn(),
            exit = fadeOut()
        ) {
            Column(verticalArrangement = Arrangement.spacedBy(0.dp)) {
                ColorAdjustSection(
                    title = "主色调",
                    color = colorOverrides.primary,
                    onColorChange = { colorOverrides.primary = it }
                )

                SectionDivider()

                ColorAdjustSection(
                    title = "次要色",
                    color = colorOverrides.secondary,
                    onColorChange = { colorOverrides.secondary = it }
                )

                SectionDivider()

                ColorAdjustSection(
                    title = "强调色",
                    color = colorOverrides.tertiary,
                    onColorChange = { colorOverrides.tertiary = it }
                )

                // ── Dark color adjustments (only in dark mode) ──
                AnimatedVisibility(
                    visible = showDarkAdjustment,
                    enter = fadeIn(),
                    exit = fadeOut()
                ) {
                    Column(verticalArrangement = Arrangement.spacedBy(0.dp)) {
                        SectionDivider()
                        Text(
                            text = "深色背景调整",
                            style = MaterialTheme.typography.titleSmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                            modifier = Modifier.padding(vertical = 4.dp)
                        )

                        ColorAdjustSection(
                            title = "背景色",
                            color = colorOverrides.darkBackground,
                            onColorChange = { colorOverrides.darkBackground = it }
                        )

                        SectionDivider()

                        ColorAdjustSection(
                            title = "面板色",
                            color = colorOverrides.darkSurface,
                            onColorChange = { colorOverrides.darkSurface = it }
                        )

                        SectionDivider()

                        ColorAdjustSection(
                            title = "面板变体色",
                            color = colorOverrides.darkSurfaceVariant,
                            onColorChange = { colorOverrides.darkSurfaceVariant = it }
                        )

                        SectionDivider()

                        ColorAdjustSection(
                            title = "轮廓色",
                            color = colorOverrides.darkOutline,
                            onColorChange = { colorOverrides.darkOutline = it }
                        )
                    }
                }

                // ── Hint when dark adjustment is hidden due to auto-dark in light mode ──
                if (autoDark && !isDark) {
                    Card(
                        modifier = Modifier.fillMaxWidth(),
                        shape = RoundedCornerShape(12.dp),
                        colors = CardDefaults.cardColors(
                            containerColor = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.3f)
                        )
                    ) {
                        Text(
                            text = "当前为浅色模式，深色背景调节项已隐藏。\n切换至系统深色模式后可调整深色配色。",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                            modifier = Modifier.padding(16.dp)
                        )
                    }
                }
            }
        }

        Spacer(modifier = Modifier.height(8.dp))

        // ── Reset button ──
        Button(
            onClick = { colorOverrides.reset() },
            modifier = Modifier.fillMaxWidth(),
            shape = RoundedCornerShape(12.dp),
            colors = ButtonDefaults.buttonColors(
                containerColor = MaterialTheme.colorScheme.error
            )
        ) {
            Text(
                text = "重置为默认值",
                style = MaterialTheme.typography.titleMedium,
                modifier = Modifier.padding(vertical = 4.dp)
            )
        }

        Spacer(modifier = Modifier.height(16.dp))
    }
}

/**
 * 实时颜色预览卡片 — 显示三个色块及应用后的示意效果
 */
@Composable
private fun ColorPreviewCard(
    primary: Color,
    secondary: Color,
    tertiary: Color
) {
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
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Text(
                text = "实时预览",
                style = MaterialTheme.typography.titleSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )

            // Color swatches row
            Row(
                horizontalArrangement = Arrangement.spacedBy(12.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                ColorSwatch(label = "主色", color = primary)
                ColorSwatch(label = "次要", color = secondary)
                ColorSwatch(label = "强调", color = tertiary)
            }

            // Simulated UI element preview
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(40.dp)
                    .clip(RoundedCornerShape(8.dp))
                    .background(primary.copy(alpha = 0.2f)),
                contentAlignment = Alignment.Center
            ) {
                Text(
                    text = "按钮 / 滑块",
                    style = MaterialTheme.typography.bodyMedium,
                    color = primary
                )
            }

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .height(32.dp)
                        .clip(RoundedCornerShape(8.dp))
                        .background(secondary.copy(alpha = 0.2f)),
                    contentAlignment = Alignment.Center
                ) {
                    Text(
                        text = "次要",
                        style = MaterialTheme.typography.labelSmall,
                        color = secondary
                    )
                }
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .height(32.dp)
                        .clip(RoundedCornerShape(8.dp))
                        .background(tertiary.copy(alpha = 0.2f)),
                    contentAlignment = Alignment.Center
                ) {
                    Text(
                        text = "强调",
                        style = MaterialTheme.typography.labelSmall,
                        color = tertiary
                    )
                }
            }
        }
    }
}

@Preview(showBackground = true, showSystemUi = true)
@Composable
fun UiColorAdjustmentScreenPreview() {
    val sampleOverrides = ColorOverridesState()
    CarControlTheme {
        UiColorAdjustmentScreen(colorOverrides = sampleOverrides, onBack = {})
    }
}
