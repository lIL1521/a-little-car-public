package com.carcontrol.app.willdo.auth

import com.carcontrol.app.willdo.data.local.ServerUrlProvider
import okhttp3.HttpUrl
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.Interceptor
import okhttp3.Response
import timber.log.Timber
import javax.inject.Inject
import javax.inject.Singleton

/**
 * 动态基地址拦截器
 *
 * 在每次请求时将 URL 的 scheme/host/port 替换为 [ServerUrlProvider] 中
 * 保存的用户配置地址，使 Retrofit 可以使用占位 baseUrl 而实际请求
 * 发往用户配置的服务器。
 *
 * 安全策略：
 * - 默认优先使用 HTTPS
 * - 如遇到 TLS/SSL 错误，自动降级为 HTTP（通过 [ServerUrlProvider.tlsFallbackToHttp]）
 */
@Singleton
class DynamicBaseUrlInterceptor @Inject constructor(
    private val serverUrlProvider: ServerUrlProvider
) : Interceptor {

    override fun intercept(chain: Interceptor.Chain): Response {
        val original = chain.request()
        val baseUrl = serverUrlProvider.get()

        Timber.d("DynamicBaseUrlInterceptor: original=%s, baseUrl=%s",
            original.url, baseUrl)

        val baseHttpUrl = runCatching { baseUrl.toHttpUrl() }
            .getOrElse {
                Timber.w("Invalid server URL: %s, using original", baseUrl)
                return chain.proceed(original)
            }

        val scheme = baseHttpUrl.scheme
        val host = baseHttpUrl.host
        val port = baseHttpUrl.port

        // 始终使用 ServerUrlProvider.get() 返回的 scheme（已含 TLS 降级逻辑）
        val newUrlBuilder = original.url.newBuilder()
            .scheme(scheme)
            .host(host)

        // 仅在端口非协议默认值时才显式设置
        if (port != HttpUrl.defaultPort(scheme)) {
            newUrlBuilder.port(port)
        }

        val newUrl = newUrlBuilder.build()

        Timber.d("DynamicBaseUrlInterceptor: rewritten → %s", newUrl)

        val newRequest = original.newBuilder()
            .url(newUrl)
            .build()

        try {
            return chain.proceed(newRequest)
        } catch (e: Exception) {
            // 检测 TLS 错误，触发 HTTP 降级
            if (scheme == "https" && isTlsError(e)) {
                Timber.w(e, "HTTPS failed with TLS error, enabling HTTP fallback")
                serverUrlProvider.tlsFallbackToHttp = true
            }
            throw e
        }
    }

    private fun isTlsError(e: Exception): Boolean {
        return e is javax.net.ssl.SSLException ||
               e is java.net.SocketException ||
               e.cause is javax.net.ssl.SSLException
    }
}
