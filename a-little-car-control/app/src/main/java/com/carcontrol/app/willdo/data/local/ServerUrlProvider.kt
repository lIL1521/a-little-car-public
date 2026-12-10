package com.carcontrol.app.willdo.data.local

import android.content.Context
import android.content.SharedPreferences
import dagger.hilt.android.qualifiers.ApplicationContext
import okhttp3.HttpUrl
import okhttp3.HttpUrl.Companion.toHttpUrl
import timber.log.Timber
import javax.inject.Inject
import javax.inject.Singleton

/**
 * 服务器地址提供者
 *
 * 持有当前服务器基地址，供 OkHttp 拦截器动态重写请求 URL。
 * 首次调用时从 app_config SharedPreferences 加载用户已保存的地址。
 * 应用运行期间通过 [update] 方法同步更新。
 */
@Singleton
class ServerUrlProvider @Inject constructor(
    @ApplicationContext context: Context,
    private val mdnsResolver: com.carcontrol.app.willdo.net.MdnsResolver
) {
    private val prefs: SharedPreferences =
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)

    @Volatile
    private var cachedUrl: String? = null
    /** 当 HTTPS 请求遇到 TLS 错误时设为 true，后续自动降级为 HTTP */
    @Volatile
    var tlsFallbackToHttp: Boolean = false

    /**
     * 获取当前服务器基地址（末尾带 /）。
     * 如果 [tlsFallbackToHttp] 为 true 且当前为 https，自动降级为 http。
     */
    fun get(): String {
        val url = cachedUrl?.let { return it } ?: loadAndCache()
        return applyTlsFallback(applyLocalCache(url))
    }

    /**
     * 若服务器地址为 .local 主机名，优先使用内存中已解析的 IP（规避系统 mDNS 不稳定）。
     * 缓存未命中时异步触发解析预热，后续请求走缓存。
     */
    private fun applyLocalCache(url: String): String {
        val parsed = runCatching { url.toHttpUrl() }.getOrNull() ?: return url
        val host = parsed.host
        if (!host.endsWith(".local")) return url
        val ip = mdnsResolver.cachedIp(host)
        if (ip == null) {
            mdnsResolver.resolveAsync(host)
            return url
        }
        val rebuilt = if (parsed.port == HttpUrl.defaultPort(parsed.scheme)) {
            "${parsed.scheme}://$ip/"
        } else {
            "${parsed.scheme}://$ip:${parsed.port}/"
        }
        Timber.d("ServerUrlProvider: using cached mDNS IP %s for %s", ip, host)
        return rebuilt
    }

    /**
     * 获取原始 URL（不含 TLS 降级逻辑，用于判断是否需要降级）
     */
    fun getRaw(): String {
        cachedUrl?.let { return it }
        return loadAndCache()
    }

    private fun applyTlsFallback(url: String): String {
        if (!tlsFallbackToHttp) return url
        val parsed = runCatching { url.toHttpUrl() }.getOrNull() ?: return url
        if (parsed.scheme != "https") return url
        val fallbackPort = if (parsed.port == 443) 80 else parsed.port
        val fallback = if (fallbackPort == 80) "http://${parsed.host}/" else "http://${parsed.host}:$fallbackPort/"
        Timber.w("TLS fallback active: %s → %s", url, fallback)
        return fallback
    }

    /**
     * 更新运行时服务器基地址
     */
    fun update(serverAddress: String, serverPort: String) {
        val url = buildUrl(serverAddress, serverPort)
        Timber.d("ServerUrlProvider.update: addr=%s port=%s → %s", serverAddress, serverPort, url)
        cachedUrl = url
    }

    /**
     * 从 SharedPreferences 重新加载
     */
    fun reload() {
        cachedUrl = null
        get()
    }

    private fun loadAndCache(): String {
        val addr = prefs.getString(KEY_SERVER_ADDR, null)
        val port = prefs.getString(KEY_SERVER_PORT, null)
        val url = buildUrl(addr, port)
        Timber.d("ServerUrlProvider.loadAndCache: addr=%s port=%s → %s", addr, port, url)
        cachedUrl = url
        return url
    }

    /**
     * 将用户输入的地址 + 端口组装为合法的基地址（末尾带 /）。
     *
     * 用 [toHttpUrl] 解析地址以正确处理以下情况：
     * - 地址中已包含端口（如 "http://192.168.1.100:8080"）→ 端口字段为空时沿用地址中的端口
     * - 地址中包含路径（如 "http://example.com/api"）→ 仅取 scheme + host + port
     */
    private fun buildUrl(addr: String?, port: String?): String {
        if (addr.isNullOrBlank()) {
            Timber.d("ServerUrlProvider.buildUrl: addr is blank, using default")
            return DEFAULT_BASE_URL
        }

        val parsed = runCatching { addr.toHttpUrl() }
            .getOrElse {
                Timber.w("ServerUrlProvider.buildUrl: invalid addr=%s, using default", addr)
                return DEFAULT_BASE_URL
            }

        val scheme = parsed.scheme
        val host = parsed.host

        // 用户显式填了端口 → 使用它；否则沿用地址中解析出的端口
        val finalPort = port?.trim()?.toIntOrNull() ?: parsed.port

        val result = if (finalPort == HttpUrl.defaultPort(scheme)) {
            "${scheme}://${host}/"
        } else {
            "${scheme}://${host}:${finalPort}/"
        }
        Timber.d("ServerUrlProvider.buildUrl: scheme=%s host=%s port=%d finalPort=%d → %s",
            scheme, host, parsed.port, finalPort, result)
        return result
    }

    companion object {
        private const val PREFS_NAME = "app_config"
        private const val KEY_SERVER_ADDR = "server_address"
        private const val KEY_SERVER_PORT = "server_port"
        private const val DEFAULT_BASE_URL = "https://192.168.197.21:443/"
    }
}
