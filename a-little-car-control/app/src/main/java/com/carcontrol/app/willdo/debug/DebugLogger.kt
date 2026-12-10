package com.carcontrol.app.willdo.debug

import android.content.Context
import android.widget.Toast
import com.carcontrol.app.willdo.utils.FileLoggingTree
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import timber.log.Timber
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * 调试日志采集器
 * 作为 Timber Tree 同时采集日志到：
 * 1. 内存环形缓冲区（供 DebugModePanel 实时显示）
 * 2. 文件系统（通过 FileLoggingTree 写入）
 *
 * 使用方式：在 Application.onCreate() 中调用 DebugLogger.init(this)
 */
object DebugLogger {

    /** 日志条目数据类（与 ui_luoji 层共享） */
    data class LogEntry(
        val timestamp: String,
        val level: String,
        val tag: String,
        val message: String
    )

    /**
     * 合并后的日志组
     * @param entry 日志条目
     * @param count 连续重复次数
     */
    data class LogGroup(
        val entry: LogEntry,
        val count: Int
    )

    private const val MAX_LOG_COUNT = 500 // 最多保留 500 条

    private var isInitialized = false
    private val timeFormat = SimpleDateFormat("HH:mm:ss", Locale.getDefault())

    private val _logs = MutableStateFlow<List<LogEntry>>(emptyList())
    val logs: StateFlow<List<LogEntry>> = _logs.asStateFlow()

    private val _consolidatedLogs = MutableStateFlow<List<LogGroup>>(emptyList())
    /** 合并后的日志（连续相同 tag+level+message 合并为一条并计数），供 UI 显示 */
    val consolidatedLogs: StateFlow<List<LogGroup>> = _consolidatedLogs.asStateFlow()

    /**
     * 初始化调试日志系统
     * @param context Application context
     */
    fun init(context: Context) {
        if (isInitialized) return
        isInitialized = true

        // 内存日志 Tree
        Timber.plant(InMemoryTree(_logs, _consolidatedLogs, timeFormat))

        // 文件日志 Tree
        Timber.plant(FileLoggingTree(context))

        Timber.tag("DebugLogger").i("DebugLogger initialized")
    }

    /**
     * 清空内存日志
     */
    fun clearLogs() {
        _logs.value = emptyList()
        _consolidatedLogs.value = emptyList()
    }

    /**
     * 获取当前日志快照
     */
    fun getCurrentLogs(): List<LogEntry> = _logs.value

    /**
     * 将内存日志写入文件并触发分享
     */
    fun exportLogs(context: Context) {
        val sb = StringBuilder()
        _logs.value.forEach { entry ->
            sb.appendLine("${entry.timestamp} [${entry.level}] [${entry.tag}] ${entry.message}")
        }
        val logText = sb.toString()
        try {
            // 触发系统分享
            val shareIntent = android.content.Intent(android.content.Intent.ACTION_SEND).apply {
                type = "text/plain"
                putExtra(android.content.Intent.EXTRA_SUBJECT, "CarControl 调试日志")
                putExtra(android.content.Intent.EXTRA_TEXT, logText)
                addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK)
            }
            val chooser = android.content.Intent.createChooser(shareIntent, "分享调试日志")
            context.startActivity(chooser)
            Timber.tag("DebugLogger").i("Logs shared, ${_logs.value.size} entries")
        } catch (e: Exception) {
            Timber.tag("DebugLogger").e(e, "Failed to share logs")
            // 降级：复制到剪贴板
            try {
                val clipboard = context.getSystemService(Context.CLIPBOARD_SERVICE) as android.content.ClipboardManager
                val clip = android.content.ClipData.newPlainText("CarControl 调试日志", logText)
                clipboard.setPrimaryClip(clip)
                Toast.makeText(context, "日志已复制到剪贴板", Toast.LENGTH_SHORT).show()
            } catch (_: Exception) {
                Toast.makeText(context, "导出失败: ${e.message}", Toast.LENGTH_SHORT).show()
            }
        }
    }

    /**
     * 从原始日志列表计算合并后的日志组列表
     */
    private fun computeConsolidated(logs: List<LogEntry>): List<LogGroup> {
        if (logs.isEmpty()) return emptyList()
        val result = mutableListOf<LogGroup>()
        var current = logs[0]
        var count = 1
        for (i in 1 until logs.size) {
            val next = logs[i]
            if (next.tag == current.tag && next.level == current.level && next.message == current.message) {
                count++
            } else {
                result.add(LogGroup(current, count))
                current = next
                count = 1
            }
        }
        result.add(LogGroup(current, count))
        return result
    }

    /**
     * 内存日志采集 Tree
     * @param logFlow 日志 StateFlow 引用，用于追加日志条目
     * @param consolidatedFlow 合并日志 StateFlow 引用
     * @param timeFormat 时间格式化器
     */
    private class InMemoryTree(
        private val logFlow: MutableStateFlow<List<LogEntry>>,
        private val consolidatedFlow: MutableStateFlow<List<LogGroup>>,
        private val timeFormat: SimpleDateFormat
    ) : Timber.Tree() {
        private val levelMap = mapOf(
            2 to "VERBOSE", 3 to "DEBUG", 4 to "INFO",
            5 to "WARN", 6 to "ERROR", 7 to "FATAL"
        )

        /**
         * 从调用堆栈中提取真实调用者的类名作为 tag
         * 跳过 timber 框架和 DebugLogger 自身的栈帧
         */
        private fun resolveTag(callerTag: String?): String {
            if (callerTag != null && callerTag.isNotEmpty()) return callerTag
            val stackTrace = Throwable().stackTrace
            for (element in stackTrace) {
                val className = element.className
                if (!className.startsWith("timber.log.Timber") &&
                    !className.startsWith("com.carcontrol.app.willdo.debug.DebugLogger") &&
                    !className.startsWith("com.carcontrol.app.willdo.utils.FileLoggingTree")
                ) {
                    return className.substringAfterLast('.').substringBefore('$')
                }
            }
            return "Unknown"
        }

        override fun log(priority: Int, tag: String?, message: String, t: Throwable?) {
            val level = levelMap[priority] ?: "?"
            val displayTag = resolveTag(tag)
            val timestamp = timeFormat.format(Date())

            val entry = LogEntry(
                timestamp = timestamp,
                level = level,
                tag = displayTag,
                message = message
            )

            val current = logFlow.value.toMutableList()
            current.add(entry)
            // 超过上限时移除最旧的
            if (current.size > MAX_LOG_COUNT) {
                current.removeAt(0)
            }
            logFlow.value = current

            // 同步更新合并后日志
            consolidatedFlow.value = computeConsolidated(logFlow.value)
        }
    }
}
