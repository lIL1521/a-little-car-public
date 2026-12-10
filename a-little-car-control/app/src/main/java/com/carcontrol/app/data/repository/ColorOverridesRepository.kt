package com.carcontrol.app.data.repository

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.toArgb
import com.carcontrol.app.data.datastore.UserPreferencesStore
import com.carcontrol.app.ui.theme.CarOrange
import com.carcontrol.app.ui.theme.ColorOverridesState
import com.carcontrol.app.ui.theme.DarkBackground
import com.carcontrol.app.ui.theme.DarkOutline
import com.carcontrol.app.ui.theme.DarkSurface
import com.carcontrol.app.ui.theme.DarkSurfaceVariant
import com.carcontrol.app.ui.theme.DataGreen
import com.carcontrol.app.ui.theme.SteelBlue
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import javax.inject.Inject
import javax.inject.Singleton

/**
 * ColorOverridesState 的持久化仓库
 * 将 DataStore 中存储的用户颜色偏好同步到 Compose State
 *
 * 注意：颜色通过 toArgb() / Color(Int) 序列化/反序列化，
 * 不要使用 Color.value（内部编码格式），否则会颜色错乱。
 */
@Singleton
class ColorOverridesRepository @Inject constructor(
    private val preferencesStore: UserPreferencesStore
) {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)

    /** Long → Color（先 toInt 得到 ARGB，再创建 sRGB Color） */
    private fun decodeColor(value: Long): Color = Color(value.toInt())

    /** Color → Long（先 toArgb 得到 ARGB Int，再扩展为 Long） */
    private fun encodeColor(color: Color): Long = color.toArgb().toLong()

    /**
     * 从 DataStore 加载颜色偏好到 ColorOverridesState
     * DataStore 读取在 IO 线程，状态写入切换到 Main 线程
     */
    fun loadInto(state: ColorOverridesState) {
        scope.launch {
            val primary = decodeColor(preferencesStore.primaryColor.first())
            val secondary = decodeColor(preferencesStore.secondaryColor.first())
            val tertiary = decodeColor(preferencesStore.tertiaryColor.first())
            val darkBg = decodeColor(preferencesStore.darkBgColor.first())
            val darkSurface = decodeColor(preferencesStore.darkSurfaceColor.first())
            val darkSurfaceVariant = decodeColor(preferencesStore.darkSurfaceVariantColor.first())
            val darkOutline = decodeColor(preferencesStore.darkOutlineColor.first())
            val autoDark = preferencesStore.autoDarkMode.first()
            val useSystem = preferencesStore.useSystemColors.first()
            val isDark = preferencesStore.isDarkTheme.first()

            // 切换到主线程写入 Compose State
            withContext(Dispatchers.Main) {
                state.primary = primary
                state.secondary = secondary
                state.tertiary = tertiary
                state.darkBackground = darkBg
                state.darkSurface = darkSurface
                state.darkSurfaceVariant = darkSurfaceVariant
                state.darkOutline = darkOutline
                state.autoDarkMode = autoDark
                state.useSystemColors = useSystem
                state.isDarkTheme = isDark
            }
        }
    }

    /**
     * 持久化当前颜色覆盖状态
     */
    fun saveFrom(state: ColorOverridesState) {
        scope.launch {
            preferencesStore.savePrimaryColor(encodeColor(state.primary))
            preferencesStore.saveSecondaryColor(encodeColor(state.secondary))
            preferencesStore.saveTertiaryColor(encodeColor(state.tertiary))
            preferencesStore.saveDarkBackground(encodeColor(state.darkBackground))
            preferencesStore.saveDarkSurface(encodeColor(state.darkSurface))
            preferencesStore.saveDarkSurfaceVariant(encodeColor(state.darkSurfaceVariant))
            preferencesStore.saveDarkOutline(encodeColor(state.darkOutline))
            preferencesStore.saveAutoDarkMode(state.autoDarkMode)
            preferencesStore.saveUseSystemColors(state.useSystemColors)
            preferencesStore.saveDarkTheme(state.isDarkTheme)
        }
    }

    /**
     * 重置颜色为默认值
     */
    fun resetToDefaults(state: ColorOverridesState) {
        state.reset()
        scope.launch {
            preferencesStore.savePrimaryColor(encodeColor(CarOrange))
            preferencesStore.saveSecondaryColor(encodeColor(SteelBlue))
            preferencesStore.saveTertiaryColor(encodeColor(DataGreen))
            preferencesStore.saveDarkBackground(encodeColor(DarkBackground))
            preferencesStore.saveDarkSurface(encodeColor(DarkSurface))
            preferencesStore.saveDarkSurfaceVariant(encodeColor(DarkSurfaceVariant))
            preferencesStore.saveDarkOutline(encodeColor(DarkOutline))
            preferencesStore.saveAutoDarkMode(false)
            preferencesStore.saveUseSystemColors(false)
            preferencesStore.saveDarkTheme(true)
        }
    }
}
