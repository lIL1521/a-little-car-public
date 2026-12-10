package com.carcontrol.app.ui.ui_luoji

import android.os.Handler
import android.os.Looper
import androidx.compose.runtime.State
import androidx.compose.runtime.mutableStateOf

/**
 * 全局Debug模式状态管理
 * 确保AppInfoDialog和SettingsScreen中的Debug开关状态同步
 * 主线程安全：所有 mutableStateOf 赋值强制在主线程执行
 */
object DebugModeState {
    private val _isEnabled = mutableStateOf(false)
    private val _voiceBypassConfigCheck = mutableStateOf(false)

    private val mainHandler = Handler(Looper.getMainLooper())

    /**
     * 跨线程可读的原始值（供 OkHttp 拦截器等非 Compose 线程使用）
     */
    @Volatile
    var rawEnabled: Boolean = false
        private set

    /**
     * Debug模式是否启用
     * Composable作用域内读取此值驱动重组
     */
    val isEnabled: State<Boolean> get() = _isEnabled

    /**
     * 语音控制是否绕过配置检查
     * Debug模式下长按语音按钮3秒激活，再次长按恢复
     */
    val voiceBypassConfigCheck: State<Boolean> get() = _voiceBypassConfigCheck

    /**
     * 设置Debug模式状态（主线程安全）
     * 关闭Debug时同时重置所有调试功能
     * @param enabled 新状态值
     */
    fun setEnabled(enabled: Boolean) {
        rawEnabled = enabled
        if (Looper.myLooper() == Looper.getMainLooper()) {
            _isEnabled.value = enabled
            if (!enabled) _voiceBypassConfigCheck.value = false
        } else {
            mainHandler.post {
                _isEnabled.value = enabled
                if (!enabled) _voiceBypassConfigCheck.value = false
            }
        }
    }

    /**
     * 切换语音绕过配置检查状态（主线程安全）
     * Debug模式下有效
     */
    fun toggleVoiceBypass() {
        if (!_isEnabled.value) return
        if (Looper.myLooper() == Looper.getMainLooper()) {
            _voiceBypassConfigCheck.value = !_voiceBypassConfigCheck.value
        } else {
            mainHandler.post {
                _voiceBypassConfigCheck.value = !_voiceBypassConfigCheck.value
            }
        }
    }
}

