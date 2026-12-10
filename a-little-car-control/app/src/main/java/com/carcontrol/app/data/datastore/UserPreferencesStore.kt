package com.carcontrol.app.data.datastore

import android.content.Context
import androidx.datastore.core.DataStore
import androidx.datastore.preferences.core.Preferences
import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.edit
import androidx.datastore.preferences.core.intPreferencesKey
import androidx.datastore.preferences.core.longPreferencesKey
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.datastore.preferences.preferencesDataStore
import dagger.hilt.android.qualifiers.ApplicationContext
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.map
import javax.inject.Inject
import javax.inject.Singleton

private val Context.dataStore: DataStore<Preferences> by preferencesDataStore(name = "user_preferences")

/**
 * DataStore 持久化存储
 * 替代 SharedPreferences，提供类型安全、异步的偏好设置存储
 */
@Singleton
class UserPreferencesStore @Inject constructor(
    @param:ApplicationContext private val context: Context
) {
    // ── 颜色覆盖 ──────────────────────────────────────

    val primaryColor: Flow<Long>
        get() = context.dataStore.data.map { it[KEY_PRIMARY_COLOR] ?: DEFAULT_PRIMARY }

    val secondaryColor: Flow<Long>
        get() = context.dataStore.data.map { it[KEY_SECONDARY_COLOR] ?: DEFAULT_SECONDARY }

    val tertiaryColor: Flow<Long>
        get() = context.dataStore.data.map { it[KEY_TERTIARY_COLOR] ?: DEFAULT_TERTIARY }

    val darkBgColor: Flow<Long>
        get() = context.dataStore.data.map { it[KEY_DARK_BG] ?: DEFAULT_DARK_BG }

    val darkSurfaceColor: Flow<Long>
        get() = context.dataStore.data.map { it[KEY_DARK_SURFACE] ?: DEFAULT_DARK_SURFACE }

    val darkSurfaceVariantColor: Flow<Long>
        get() = context.dataStore.data.map { it[KEY_DARK_SURFACE_VARIANT] ?: DEFAULT_DARK_SURFACE_VARIANT }

    val darkOutlineColor: Flow<Long>
        get() = context.dataStore.data.map { it[KEY_DARK_OUTLINE] ?: DEFAULT_DARK_OUTLINE }

    val autoDarkMode: Flow<Boolean>
        get() = context.dataStore.data.map { it[KEY_AUTO_DARK_MODE] ?: false }

    val useSystemColors: Flow<Boolean>
        get() = context.dataStore.data.map { it[KEY_USE_SYSTEM_COLORS] ?: false }

    val isDarkTheme: Flow<Boolean>
        get() = context.dataStore.data.map { it[KEY_IS_DARK_THEME] ?: true }

    suspend fun savePrimaryColor(value: Long) {
        context.dataStore.edit { it[KEY_PRIMARY_COLOR] = value }
    }

    suspend fun saveSecondaryColor(value: Long) {
        context.dataStore.edit { it[KEY_SECONDARY_COLOR] = value }
    }

    suspend fun saveTertiaryColor(value: Long) {
        context.dataStore.edit { it[KEY_TERTIARY_COLOR] = value }
    }

    suspend fun saveDarkBackground(value: Long) {
        context.dataStore.edit { it[KEY_DARK_BG] = value }
    }

    suspend fun saveDarkSurface(value: Long) {
        context.dataStore.edit { it[KEY_DARK_SURFACE] = value }
    }

    suspend fun saveDarkSurfaceVariant(value: Long) {
        context.dataStore.edit { it[KEY_DARK_SURFACE_VARIANT] = value }
    }

    suspend fun saveDarkOutline(value: Long) {
        context.dataStore.edit { it[KEY_DARK_OUTLINE] = value }
    }

    suspend fun saveAutoDarkMode(enabled: Boolean) {
        context.dataStore.edit { it[KEY_AUTO_DARK_MODE] = enabled }
    }

    suspend fun saveUseSystemColors(enabled: Boolean) {
        context.dataStore.edit { it[KEY_USE_SYSTEM_COLORS] = enabled }
    }

    suspend fun saveDarkTheme(enabled: Boolean) {
        context.dataStore.edit { it[KEY_IS_DARK_THEME] = enabled }
    }

    // ── MQTT / BLE 配置 ───────────────────────────────

    val mqttKeepAlive: Flow<Int>
        get() = context.dataStore.data.map { it[KEY_MQTT_KEEPALIVE] ?: 60 }

    val bleSpeedLimit: Flow<Int>
        get() = context.dataStore.data.map { it[KEY_BLE_SPEED_LIMIT] ?: 30 }

    suspend fun saveMqttKeepAlive(seconds: Int) {
        context.dataStore.edit { it[KEY_MQTT_KEEPALIVE] = seconds }
    }

    suspend fun saveBleSpeedLimit(percent: Int) {
        context.dataStore.edit { it[KEY_BLE_SPEED_LIMIT] = percent }
    }

    // ── Debug 模式 ────────────────────────────────────

    val debugMode: Flow<Boolean>
        get() = context.dataStore.data.map { it[KEY_DEBUG_MODE] ?: false }

    suspend fun saveDebugMode(enabled: Boolean) {
        context.dataStore.edit { it[KEY_DEBUG_MODE] = enabled }
    }

    // ── 语音 / LLM 配置 ──────────────────────────────

    val speechApiUrl: Flow<String>
        get() = context.dataStore.data.map { it[KEY_SPEECH_API] ?: "" }

    val llmApiKey: Flow<String>
        get() = context.dataStore.data.map { it[KEY_LLM_API] ?: "" }

    val llmAddress: Flow<String>
        get() = context.dataStore.data.map { it[KEY_LLM_ADDRESS] ?: "" }

    val llmPrompt: Flow<String>
        get() = context.dataStore.data.map { it[KEY_LLM_PROMPT] ?: "" }

    suspend fun saveSpeechApi(value: String) {
        context.dataStore.edit { it[KEY_SPEECH_API] = value.trim() }
    }

    suspend fun saveLlmApiKey(value: String) {
        context.dataStore.edit { it[KEY_LLM_API] = value.trim() }
    }

    suspend fun saveLlmAddress(value: String) {
        context.dataStore.edit { it[KEY_LLM_ADDRESS] = value.trim() }
    }

    suspend fun saveLlmPrompt(value: String) {
        context.dataStore.edit { it[KEY_LLM_PROMPT] = value }
    }

    // ── 批量重置 ──────────────────────────────────────

    suspend fun resetAll() {
        context.dataStore.edit { it.clear() }
    }

    companion object {
        // ── Color Keys ──
        private val KEY_PRIMARY_COLOR = longPreferencesKey("primary_color")
        private val KEY_SECONDARY_COLOR = longPreferencesKey("secondary_color")
        private val KEY_TERTIARY_COLOR = longPreferencesKey("tertiary_color")
        private val KEY_DARK_BG = longPreferencesKey("dark_background")
        private val KEY_DARK_SURFACE = longPreferencesKey("dark_surface")
        private val KEY_DARK_SURFACE_VARIANT = longPreferencesKey("dark_surface_variant")
        private val KEY_DARK_OUTLINE = longPreferencesKey("dark_outline")
        private val KEY_AUTO_DARK_MODE = booleanPreferencesKey("auto_dark_mode")
        private val KEY_USE_SYSTEM_COLORS = booleanPreferencesKey("use_system_colors")
        private val KEY_IS_DARK_THEME = booleanPreferencesKey("is_dark_theme")

        // ── Config Keys ──
        private val KEY_MQTT_KEEPALIVE = intPreferencesKey("mqtt_keepalive")
        private val KEY_BLE_SPEED_LIMIT = intPreferencesKey("ble_speed_limit")
        private val KEY_DEBUG_MODE = booleanPreferencesKey("debug_mode")
        private val KEY_SPEECH_API = stringPreferencesKey("speech_api")
        private val KEY_LLM_API = stringPreferencesKey("llm_api")
        private val KEY_LLM_ADDRESS = stringPreferencesKey("llm_address")
        private val KEY_LLM_PROMPT = stringPreferencesKey("llm_prompt")

        // ── Default Values ──
        const val DEFAULT_PRIMARY: Long = 0xFFFF8A65
        const val DEFAULT_SECONDARY: Long = 0xFFB0CCFF
        const val DEFAULT_TERTIARY: Long = 0xFF7DDA87
        const val DEFAULT_DARK_BG: Long = 0xFF1A1C1E
        const val DEFAULT_DARK_SURFACE: Long = 0xFF1A1C1E
        const val DEFAULT_DARK_SURFACE_VARIANT: Long = 0xFF43474C
        const val DEFAULT_DARK_OUTLINE: Long = 0xFF54585D
    }
}
