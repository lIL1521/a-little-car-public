package com.carcontrol.app.ui.theme

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.graphics.Color

// ── Primary - Car Orange ──
val CarOrange = Color(0xFFFF8A65)
val CarOrangeDark = Color(0xFFCC6B4E)

// ── Secondary - Steel Blue ──
val SteelBlue = Color(0xFFB0CCFF)
val SteelBlueDark = Color(0xFF8DAAE0)

// ── Tertiary - Green for battery/data ──
val DataGreen = Color(0xFF7DDA87)
val DataGreenDark = Color(0xFF5CB866)

// ── Dark Theme Background & Surface ──
val DarkBackground = Color(0xFF1A1C1E)
val DarkSurface = Color(0xFF1A1C1E)
val DarkSurfaceVariant = Color(0xFF43474C)
val DarkOutline = Color(0xFF54585D)

// ── Light Theme Background & Surface ──
val LightBackground = Color(0xFFFFFBFE)
val LightSurface = Color(0xFFFFFBFE)
val LightSurfaceVariant = Color(0xFFE7E0EC)
val LightOutline = Color(0xFF79747E)

// ── Error ──
val ErrorRed = Color(0xFFFFB4AB)
val ErrorRedDark = Color(0xFF93000A)
val LightErrorRed = Color(0xFFB3261E)

// ── Semantic Colors ──
val EmergencyRed = Color(0xFFFF1744)
val MqttGreen = Color(0xFF00E676)
val BleAmber = Color(0xFFFFD600)
val OfflineGray = Color(0xFF757575)

// ── Joystick Colors ──
val JoystickBackground = Color(0xFF2A2D31)
val JoystickThumb = Color(0xFFFF8A65)
val JoystickBorder = Color(0xFF546E7A)

// ── On-colors (Dark) ──
val OnDarkBackground = Color(0xFFE3E2E6)
val OnDarkSurface = Color(0xFFE3E2E6)
val OnDarkSurfaceVariant = Color(0xFFC4C7CB)

// ── On-colors (Light) ──
val OnLightBackground = Color(0xFF1C1B1F)
val OnLightSurface = Color(0xFF1C1B1F)
val OnLightSurfaceVariant = Color(0xFF49454F)

/**
 * 运行时颜色覆盖状态，用于 UI 色彩调整功能。
 * 用户可在设置中调整主色/次要色/强调色以及深色背景色，实时生效。
 */
class ColorOverridesState {
    // ── Accent colors ──
    var primary by mutableStateOf(CarOrange)
    var secondary by mutableStateOf(SteelBlue)
    var tertiary by mutableStateOf(DataGreen)

    // ── Dark theme colors ──
    var darkBackground by mutableStateOf(DarkBackground)
    var darkSurface by mutableStateOf(DarkSurface)
    var darkSurfaceVariant by mutableStateOf(DarkSurfaceVariant)
    var darkOutline by mutableStateOf(DarkOutline)

    // ── Switches ──
    var autoDarkMode by mutableStateOf(false)
    var useSystemColors by mutableStateOf(false)
    var isDarkTheme by mutableStateOf(true)

    /** 重置全部为默认值 */
    fun reset() {
        primary = CarOrange
        secondary = SteelBlue
        tertiary = DataGreen
        darkBackground = DarkBackground
        darkSurface = DarkSurface
        darkSurfaceVariant = DarkSurfaceVariant
        darkOutline = DarkOutline
        autoDarkMode = false
        useSystemColors = false
        isDarkTheme = true
    }
}
