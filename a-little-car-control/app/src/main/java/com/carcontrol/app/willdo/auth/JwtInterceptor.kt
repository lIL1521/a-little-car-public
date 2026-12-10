package com.carcontrol.app.willdo.auth

import com.carcontrol.app.willdo.data.local.SecureStorage
import okhttp3.Interceptor
import okhttp3.Response
import timber.log.Timber
import javax.inject.Inject
import javax.inject.Singleton

@Singleton
class JwtInterceptor @Inject constructor(
    private val storage: SecureStorage
) : Interceptor {

    override fun intercept(chain: Interceptor.Chain): Response {
        val originalRequest = chain.request()
        val token = storage.getJwtToken()

        if (token == null) {
            Timber.d("JwtInterceptor: token is null, request without Authorization header")
        } else if (token.length < 20) {
            Timber.w("JwtInterceptor: token seems too short (%d chars), may be invalid", token.length)
        } else {
            Timber.d("JwtInterceptor: token present (%d chars), adding Authorization header", token.length)
        }

        val request = if (token != null) {
            originalRequest.newBuilder()
                .header("Authorization", "Bearer $token")
                .build()
        } else {
            originalRequest
        }

        val response = chain.proceed(request)

        // 401 处理由 AuthRepository 中的具体业务方法负责（如 getMqttCredential 中已处理），
        // 此处不再全局清除 JWT，避免干扰其他 API 调用
        if (response.code == 401) {
            Timber.w("JwtInterceptor: request to %s returned 401 (token %s)",
                originalRequest.url.encodedPath,
                if (token == null) "is null" else "may be expired")
        }

        return response
    }
}