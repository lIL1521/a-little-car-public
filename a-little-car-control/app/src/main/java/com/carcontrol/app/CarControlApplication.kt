package com.carcontrol.app

import android.app.Application
import com.carcontrol.app.willdo.debug.DebugLogger
import com.carcontrol.app.willdo.net.MdnsResolver
import dagger.hilt.EntryPoint
import dagger.hilt.InstallIn
import dagger.hilt.android.EntryPointAccessors
import dagger.hilt.android.HiltAndroidApp
import dagger.hilt.components.SingletonComponent

/**
 * Hilt 依赖注入入口
 * 所有 @HiltAndroidApp 标注的 Application 作为 DI 容器的根
 */
@HiltAndroidApp
class CarControlApplication : Application() {
    override fun onCreate() {
        super.onCreate()
        // 初始化调试日志系统（内存缓存 + 文件写入）
        DebugLogger.init(this)
    }

    override fun onTerminate() {
        super.onTerminate()
        // 尽力清空 .local 解析缓存（进程结束时内存本会自动释放，此处为显式清理兜底）
        runCatching {
            EntryPointAccessors.fromApplication(this, MdnsResolverEntryPoint::class.java)
                .mdnsResolver().clearCache()
        }
    }
}

@EntryPoint
@InstallIn(SingletonComponent::class)
interface MdnsResolverEntryPoint {
    fun mdnsResolver(): MdnsResolver
}
