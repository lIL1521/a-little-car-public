package com.carcontrol.app.willdo.auth

import android.app.Activity
import android.content.Context
import android.hardware.biometrics.BiometricManager
import android.hardware.biometrics.BiometricPrompt
import android.os.CancellationSignal
import java.lang.ref.WeakReference
import java.util.concurrent.Executors
import javax.inject.Inject
import javax.inject.Singleton

/**
 * 生物识别后台服务。
 *
 * 基于 Android 平台 API（android.hardware.biometrics.*）实现，
 * 无需 AndroidX biometric/fragment 兼容库。
 *
 * 通过 [bind] / [unbind] 模式注入 Activity 引用，
 * 调用方无需在每次认证时传递 Activity 参数，
 * 适用于后台服务或 ViewModel 等非 UI 层调用。
 *
 * 使用方式：
 * ```
 * // Activity.onCreate / onResume
 * biometricHelper.bind(this)
 *
 * // 任意位置调用
 * biometricHelper.authenticate(onSuccess = { ... })
 *
 * // Activity.onPause / onDestroy
 * biometricHelper.unbind()
 * ```
 */
@Singleton
class BiometricHelper @Inject constructor(
    private val context: Context
) {
    private var activityRef: WeakReference<Activity>? = null
    private var cancellationSignal: CancellationSignal? = null

    /**
     * 绑定 Activity，后续 [authenticate] 将使用此 Activity 弹出系统生物识别对话框。
     * 建议在 Activity.onCreate() 或 onResume() 时调用。
     */
    fun bind(activity: Activity) {
        activityRef = WeakReference(activity)
    }

    /**
     * 解绑 Activity，释放引用以避免内存泄漏。
     * 建议在 Activity.onPause() 或 onDestroy() 时调用。
     */
    fun unbind() {
        cancellationSignal?.cancel()
        cancellationSignal = null
        activityRef?.clear()
        activityRef = null
    }

    /**
     * 判断设备是否支持生物识别（无需 Activity）。
     */
    fun canAuthenticate(): Boolean {
        val manager = context.getSystemService(Context.BIOMETRIC_SERVICE) as? BiometricManager
            ?: return false
        return manager.canAuthenticate(
            BiometricManager.Authenticators.BIOMETRIC_STRONG or
                    BiometricManager.Authenticators.DEVICE_CREDENTIAL
        ) == BiometricManager.BIOMETRIC_SUCCESS
    }

    /**
     * 发起生物识别认证。
     * 使用 Android 平台 [BiometricPrompt] API 弹出系统级生物识别对话框，
     * 无需 Activity 引用，底层渲染由系统服务完成。
     *
     * @param title 对话框标题
     * @param subtitle 对话框副标题
     * @param onSuccess 认证成功回调
     * @param onError 认证失败/错误回调（参数为错误描述）
     * @return true 表示成功发起认证，false 表示设备不支持
     */
    fun authenticate(
        title: String = "验证身份",
        subtitle: String = "请使用生物识别或 PIN 码验证",
        onSuccess: () -> Unit,
        onError: (String) -> Unit
    ): Boolean {
        val manager = context.getSystemService(Context.BIOMETRIC_SERVICE) as? BiometricManager
            ?: return false
        if (manager.canAuthenticate(
                BiometricManager.Authenticators.BIOMETRIC_STRONG or
                        BiometricManager.Authenticators.DEVICE_CREDENTIAL
            ) != BiometricManager.BIOMETRIC_SUCCESS
        ) {
            return false
        }

        cancellationSignal?.cancel()
        val signal = CancellationSignal().also { cancellationSignal = it }

        val executor = Executors.newSingleThreadExecutor()

        val callback = object : BiometricPrompt.AuthenticationCallback() {
            override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult) {
                onSuccess()
            }

            override fun onAuthenticationFailed() {
                onError("验证失败")
            }

            override fun onAuthenticationError(errorCode: Int, errString: CharSequence) {
                onError(errString.toString())
            }
        }

        val prompt = BiometricPrompt.Builder(context)
            .setTitle(title)
            .setSubtitle(subtitle)
            .setAllowedAuthenticators(
                BiometricManager.Authenticators.BIOMETRIC_STRONG or
                        BiometricManager.Authenticators.DEVICE_CREDENTIAL
            )
            .build()

        prompt.authenticate(signal, executor, callback)
        return true
    }
}