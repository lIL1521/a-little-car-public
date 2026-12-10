package com.carcontrol.app.willdo.utils

import android.content.Context
import timber.log.Timber
import java.io.File
import java.io.FileWriter
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * 写入文件的 Timber Tree，用于调试模式
 * 敏感信息（密码、TOTP、token）写入前需脱敏
 */
class FileLoggingTree(
    private val context: Context
) : Timber.Tree() {

    private val dateFormat = SimpleDateFormat("yyyy-MM-dd", Locale.getDefault())
    private val timeFormat = SimpleDateFormat("yyyy-MM-dd HH:mm:ss.SSS", Locale.getDefault())

    // 敏感关键词列表
    private val sensitiveKeywords = listOf(
        "password", "token", "secret", "totp", "otp",
        "jwt", "credential", "mqtt_password"
    )

    override fun log(priority: Int, tag: String?, message: String, t: Throwable?) {
        val logDir = File(context.getExternalFilesDir(null), "logs")
        if (!logDir.exists()) logDir.mkdirs()

        val today = dateFormat.format(Date())
        val logFile = File(logDir, "debug_$today.log")

        val timestamp = timeFormat.format(Date())
        val level = when (priority) {
            2 -> "V"
            3 -> "D"
            4 -> "I"
            5 -> "W"
            6 -> "E"
            else -> "?"
        }

        // 脱敏处理
        val sanitized = sanitize(message)

        val logLine = "$timestamp [$level] [$tag] $sanitized\n"

        try {
            FileWriter(logFile, true).use { writer ->
                writer.append(logLine)
            }
        } catch (e: Exception) {
            // 静默失败，避免日志写入引起崩溃
        }

        // 清理 7 天前的日志（固定保留周期）
        cleanupOldLogs(logDir)
    }

    private fun sanitize(message: String): String {
        var result = message
        for (keyword in sensitiveKeywords) {
            // 匹配 "keyword": "value" 或 keyword=value 并替换值
            val patterns = listOf(
                Regex("($keyword['\"]?\\s*[:=]\\s*['\"]?)([^'\"\\s,}]+)", RegexOption.IGNORE_CASE)
            )
            for (pattern in patterns) {
                result = pattern.replace(result) { match ->
                    "${match.groupValues[1]}****"
                }
            }
        }
        return result
    }

    private fun cleanupOldLogs(logDir: File) {
        val keepDays = 7
        val cutoff = System.currentTimeMillis() - (keepDays * 24 * 60 * 60 * 1000L)
        logDir.listFiles()?.forEach { file ->
            if (file.lastModified() < cutoff) {
                file.delete()
            }
        }
    }
}