package com.carcontrol.app.willdo.data.local

import androidx.room.Entity
import androidx.room.PrimaryKey

@Entity(tableName = "server_config")
data class ServerConfigEntity(
    @PrimaryKey
    val id: Int = 1, // 单例配置
    val serverUrl: String = "https://your-server.com",
    val connectTimeout: Int = 15,
    val readTimeout: Int = 15,
    val writeTimeout: Int = 15,
    val biometricAuthTime: Long = 0L, // 上次生物识别认证成功的时间戳（毫秒）
    val biometricProtectionEnabled: Boolean = true // 生物识别保护开关
)
