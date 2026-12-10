package com.carcontrol.app.ui.theme

import android.app.Activity
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.platform.LocalView
import androidx.core.view.WindowCompat

/**
 * 深色 ColorScheme — 使用 [overrides] 中的自定义深色背景色。
 */
private fun buildDarkColorScheme(overrides: ColorOverridesState?) = darkColorScheme(
    primary = overrides?.primary ?: CarOrange,
    onPrimary = overrides?.darkBackground ?: DarkBackground,
    primaryContainer = overrides?.primary?.let { it.copy(alpha = 0.8f) } ?: CarOrangeDark,
    secondary = overrides?.secondary ?: SteelBlue,
    onSecondary = overrides?.darkBackground ?: DarkBackground,
    secondaryContainer = overrides?.secondary?.let { it.copy(alpha = 0.8f) } ?: SteelBlueDark,
    tertiary = overrides?.tertiary ?: DataGreen,
    onTertiary = overrides?.darkBackground ?: DarkBackground,
    tertiaryContainer = overrides?.tertiary?.let { it.copy(alpha = 0.8f) } ?: DataGreenDark,
    background = overrides?.darkBackground ?: DarkBackground,
    onBackground = OnDarkBackground,
    surface = overrides?.darkSurface ?: DarkSurface,
    onSurface = OnDarkSurface,
    surfaceVariant = overrides?.darkSurfaceVariant ?: DarkSurfaceVariant,
    onSurfaceVariant = OnDarkSurfaceVariant,
    outline = overrides?.darkOutline ?: DarkOutline,
    error = ErrorRed,
    onError = overrides?.darkBackground ?: DarkBackground,
    errorContainer = ErrorRedDark,
)

/**
 * 浅色 ColorScheme — 固定使用 LightBackground/LightSurface 等。
 */
private fun buildLightColorScheme(overrides: ColorOverridesState?) = lightColorScheme(
    primary = overrides?.primary ?: CarOrange,
    onPrimary = Color.White,
    primaryContainer = overrides?.primary?.let { it.copy(alpha = 0.7f) } ?: CarOrangeDark,
    secondary = overrides?.secondary ?: SteelBlue,
    onSecondary = Color.White,
    secondaryContainer = overrides?.secondary?.let { it.copy(alpha = 0.7f) } ?: SteelBlueDark,
    tertiary = overrides?.tertiary ?: DataGreen,
    onTertiary = Color.White,
    tertiaryContainer = overrides?.tertiary?.let { it.copy(alpha = 0.7f) } ?: DataGreenDark,
    background = LightBackground,
    onBackground = OnLightBackground,
    surface = LightSurface,
    onSurface = OnLightSurface,
    surfaceVariant = LightSurfaceVariant,
    onSurfaceVariant = OnLightSurfaceVariant,
    outline = LightOutline,
    error = LightErrorRed,
    onError = Color.White,
    errorContainer = ErrorRed,
)

/**
 * 使用 Material3 默认配色的深色方案（当 [useSystemColors] = true 时）。
 */
private val DefaultDarkScheme = darkColorScheme()

/**
 * 使用 Material3 默认配色的浅色方案（当 [useSystemColors] = true 时）。
 */
private val DefaultLightScheme = lightColorScheme()

/**
 * CarControl 主题。
 *
 * @param colorOverrides 运行时颜色覆盖状态（来自 UI 色彩调整界面）
 * @param content 子组件
 */
@Composable
fun CarControlTheme(
    colorOverrides: ColorOverridesState? = null,
    content: @Composable () -> Unit
) {
    val useSystemColors = colorOverrides?.useSystemColors == true
    val isDark = colorOverrides?.let {
        if (it.autoDarkMode) isSystemInDarkTheme() else it.isDarkTheme
    } ?: isSystemInDarkTheme()

    val colorScheme = when {
        useSystemColors && isDark -> DefaultDarkScheme
        useSystemColors && !isDark -> DefaultLightScheme
        isDark -> buildDarkColorScheme(colorOverrides)
        else -> buildLightColorScheme(colorOverrides)
    }

    val backgroundColor = colorScheme.background

    val view = LocalView.current
    if (!view.isInEditMode) {
        SideEffect {
            val window = (view.context as Activity).window
            window.statusBarColor = backgroundColor.toArgb()
            WindowCompat.getInsetsController(window, view).isAppearanceLightStatusBars = !isDark
        }
    }

    MaterialTheme(
        colorScheme = colorScheme,
        typography = Typography,
        content = content
    )
}
