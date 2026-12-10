package com.carcontrol.app.ui.ui_luoji

import android.content.Context
import androidx.compose.ui.graphics.Color
import com.carcontrol.app.willdo.debug.DebugLogger

/**
 * 调试模式业务逻辑
 * 管理日志过滤逻辑以及日志操作
 *
 * 日志数据由 willdo/debug/DebugLogger 通过 Timber Tree 实时采集
 */
object DebugModeLogic {

    /**
     * 日志级别颜色映射
     */
    val logLevelColors: Map<String, Color> = mapOf(
        "VERBOSE" to Color.Gray,
        "DEBUG" to Color(0xFF2196F3),
        "INFO" to Color(0xFF4CAF50),
        "WARN" to Color(0xFFFF9800),
        "ERROR" to Color(0xFFF44336),
        "FATAL" to Color(0xFFE91E63)
    )

    /**
     * 可用的日志过滤标签
     */
    val filterTags: List<String> = listOf("全部", "MQTT", "BLE", "DualChannel", "Auth")

    /**
     * 根据选中标签过滤日志
     *
     * @param logs 原始日志列表
     * @param selectedTag 选中的过滤标签
     * @return 过滤后的日志列表
     */
    fun filterLogs(
        logs: List<DebugLogger.LogEntry>,
        selectedTag: String
    ): List<DebugLogger.LogEntry> {
        return if (selectedTag == "全部") logs
        else logs.filter { it.tag == selectedTag }
    }

    /**
     * 根据选中标签过滤合并日志组
     *
     * @param groups 合并日志组列表
     * @param selectedTag 选中的过滤标签
     * @return 过滤后的合并日志组列表
     */
    fun filterConsolidatedLogs(
        groups: List<DebugLogger.LogGroup>,
        selectedTag: String
    ): List<DebugLogger.LogGroup> {
        return if (selectedTag == "全部") groups
        else groups.filter { it.entry.tag == selectedTag }
    }

    /**
     * 导出日志到文件
     * @param context Android 上下文
     */
    fun exportLogs(context: Context) {
        DebugLogger.exportLogs(context)
    }

    /**
     * 清空当前内存日志
     */
    fun clearLogs() {
        DebugLogger.clearLogs()
    }
}
