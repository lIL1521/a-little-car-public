package com.carcontrol.app.ui.ui_luoji

import android.content.Context
import android.hardware.biometrics.BiometricManager
import android.hardware.biometrics.BiometricPrompt
import android.os.CancellationSignal
import android.os.Handler
import android.os.Looper
import android.widget.Toast
import androidx.core.content.ContextCompat

/**
 * 应用信息对话框的业务逻辑
 * 处理Bug反馈开关、Debug模式开关、生物识别等操作的UI反馈
 */
object AppDialogLogic {

    private val mainHandler = Handler(Looper.getMainLooper())

    private fun onMain(block: () -> Unit) {
        if (Looper.myLooper() == Looper.getMainLooper()) {
            block()
        } else {
            mainHandler.post(block)
        }
    }

    /**
     * Debug模式开关状态变更处理
     * 委托给 DebugModeState 管理全局状态
     *
     * @param enabled 开关新状态
     * @param context Android上下文，用于显示Toast
     */
    fun onDebugModeChanged(enabled: Boolean, context: Context) {
        // 更新全局Debug状态（该方法内部已确保主线程安全）
        DebugModeState.setEnabled(enabled)

        onMain {
            if (enabled) {
                Toast.makeText(context, "Debug模式已开启，将显示调试信息", Toast.LENGTH_SHORT).show()
                // TODO: 接入真实Debug功能
                // 1. 显示调试浮动窗口 (Floating Debug View)
                // 2. 显示日志输出面板
                // 3. 显示性能监控数据 (FPS, 内存等)
            } else {
                Toast.makeText(context, "Debug模式已关闭", Toast.LENGTH_SHORT).show()
            }
        }
    }

    /**
     * 生物识别开关状态变更处理
     * 开启前检测设备是否支持生物识别以及是否已设置安全锁屏
     *
     * @param enabled 开关新状态
     * @param context Android上下文
     * @param onStatus 状态文本回调（主线程）
     * @param onSuccess 开启成功回调（主线程）
     * @param onFailure 开启失败回调（主线程）
     */
    fun onBiometricToggle(
        enabled: Boolean,
        context: Context,
        onStatus: (String) -> Unit,
        onSuccess: () -> Unit,
        onFailure: () -> Unit
    ) {
        if (!enabled) {
            onMain {
                onStatus("")
                Toast.makeText(context, "生物识别保护已关闭", Toast.LENGTH_SHORT).show()
            }
            return
        }

        // 检测设备是否支持生物识别
        val biometricManager = ContextCompat.getSystemService(context, BiometricManager::class.java)
        if (biometricManager == null) {
            onMain {
                onStatus("设备不支持生物识别")
                Toast.makeText(context, "设备不支持生物识别功能", Toast.LENGTH_SHORT).show()
                onFailure()
            }
            return
        }

        val canAuthenticate = biometricManager.canAuthenticate(
            BiometricManager.Authenticators.BIOMETRIC_WEAK or BiometricManager.Authenticators.DEVICE_CREDENTIAL
        )

        when (canAuthenticate) {
            BiometricManager.BIOMETRIC_SUCCESS -> {
                onMain { onStatus("设备支持生物识别") }
                // 执行生物识别认证
                performBiometricAuth(context, onStatus, onSuccess, onFailure)
            }
            BiometricManager.BIOMETRIC_ERROR_NO_HARDWARE -> {
                onMain {
                    onStatus("设备无生物识别硬件")
                    Toast.makeText(context, "此设备没有生物识别硬件", Toast.LENGTH_SHORT).show()
                    onFailure()
                }
            }
            BiometricManager.BIOMETRIC_ERROR_HW_UNAVAILABLE -> {
                onMain {
                    onStatus("生物识别硬件不可用")
                    Toast.makeText(context, "生物识别硬件暂时不可用", Toast.LENGTH_SHORT).show()
                    onFailure()
                }
            }
            BiometricManager.BIOMETRIC_ERROR_NONE_ENROLLED -> {
                onMain {
                    onStatus("未录入生物信息或未设置锁屏")
                    Toast.makeText(context, "请先设置系统锁屏密码或录入指纹/面部信息", Toast.LENGTH_LONG).show()
                    onFailure()
                }
            }
            BiometricManager.BIOMETRIC_ERROR_SECURITY_UPDATE_REQUIRED -> {
                onMain {
                    onStatus("需要安全更新")
                    Toast.makeText(context, "设备需要安全更新才能使用生物识别", Toast.LENGTH_SHORT).show()
                    onFailure()
                }
            }
            else -> {
                onMain {
                    onStatus("生物识别不可用")
                    Toast.makeText(context, "生物识别功能不可用", Toast.LENGTH_SHORT).show()
                    onFailure()
                }
            }
        }
    }

    private fun performBiometricAuth(
        context: Context,
        onStatus: (String) -> Unit,
        onSuccess: () -> Unit,
        onFailure: () -> Unit
    ) {
        try {
            val executor = ContextCompat.getMainExecutor(context)
            val cancellationSignal = CancellationSignal()

            val biometricPrompt = BiometricPrompt.Builder(context)
                .setTitle("生物识别验证")
                .setSubtitle("请验证身份以启用保护")
                .setDescription("使用指纹或面部识别进行身份验证")
                .setNegativeButton("取消", executor) { _, _ ->
                    onMain {
                        onStatus("认证已取消")
                        onFailure()
                    }
                }
                .build()

            biometricPrompt.authenticate(
                cancellationSignal,
                executor,
                object : BiometricPrompt.AuthenticationCallback() {
                    override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult) {
                        super.onAuthenticationSucceeded(result)
                        onMain {
                            onStatus("生物识别已启用")
                            onSuccess()
                            Toast.makeText(context, "生物识别保护已开启", Toast.LENGTH_SHORT).show()
                        }
                    }

                    override fun onAuthenticationError(errorCode: Int, errString: CharSequence) {
                        super.onAuthenticationError(errorCode, errString)
                        onMain {
                            onStatus("认证失败: $errString")
                            onFailure()
                        }
                    }

                    override fun onAuthenticationFailed() {
                        super.onAuthenticationFailed()
                        onMain { onStatus("认证未通过，请重试") }
                    }
                }
            )
        } catch (e: Exception) {
            onMain {
                onStatus("认证错误: ${e.localizedMessage}")
                onFailure()
            }
        }
    }
}
