package com.carcontrol.app.ui.screens.sec_component

import android.view.WindowManager
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.DialogWindowProvider
import com.carcontrol.app.willdo.auth.TotpGenerator
import kotlinx.coroutines.delay
import kotlin.time.Duration.Companion.seconds

/**
 * TOTP 配置对话框
 * 手动输入 Base32 密钥，实时显示当前 6 位动态码和剩余刷新时间
 */
@Suppress("DEPRECATION") // SOFT_INPUT_ADJUST_RESIZE 已弃用但无替代
@Composable
fun TotpConfigDialog(
    initialSecret: String,
    onSecretChange: (String) -> Unit,
    onDismiss: () -> Unit
) {
    // 初始化时对历史存储密钥做与输入一致的 Base32 过滤：
    // 防止旧版本保存的非法字符（含纯填充符）被当作有效长度密钥，导致动态码空白窗口误弹出
    var localSecret by remember {
        mutableStateOf(initialSecret.uppercase().filter { c -> c in 'A'..'Z' || c in '2'..'7' })
    }
    var currentCode by remember { mutableStateOf("------") }
    var remainingSeconds by remember { mutableIntStateOf(30) }
    var secretError by remember { mutableStateOf<String?>(null) }
    var hasAttemptedSubmit by remember { mutableStateOf(false) }

    // 本次对话框会话内密钥是否已按下「保存」：动态码仅在按下「保存」后生成展示，
    // 打开对话框与输入过程中均不自动弹出（严格遵循“保存后才更新并展示动态码”）
    var hasSaved by remember { mutableStateOf(false) }

    val totpGenerator = remember { TotpGenerator() }

    // 动态码显示条件为派生值：密钥 ≥16 位 且 已保存（未保存前输入再多也不展示）
    val isCodeVisible = localSecret.length >= 16 && hasSaved

    // 每 1 秒刷新 TOTP 码和倒计时；仅在显示条件满足时生成，否则复位为占位符
    LaunchedEffect(isCodeVisible, localSecret) {
        if (!isCodeVisible) {
            currentCode = "------"
            remainingSeconds = 30
            return@LaunchedEffect
        }
        while (true) {
            currentCode = totpGenerator.generate(localSecret)
            remainingSeconds = totpGenerator.getRemainingSeconds()
            delay(1.seconds)
        }
    }

    // 倒计时进度动画
    val progress by animateFloatAsState(
        targetValue = remainingSeconds / 30f,
        label = "totpProgress"
    )

    DialogCard(onDismiss = onDismiss) {
        // 阻止对话框打开时输入框自动聚焦导致软键盘自动弹出（logcat 可见 SHOW_SOFT_INPUT fromUser=false）；
        // 键盘自动弹出会把对话框顶起/反复 relayout，表现为“动态码空白窗口”自动弹出。
        // 用户主动点击输入框时键盘才会弹出。
        val dialogWindow = (LocalView.current as? DialogWindowProvider)?.window
        LaunchedEffect(Unit) {
            dialogWindow?.setSoftInputMode(
                WindowManager.LayoutParams.SOFT_INPUT_STATE_HIDDEN or
                    WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE
            )
        }
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(20.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp)
        ) {
            DialogHeader(title = "TOTP 动态码", onDismiss = onDismiss)

            // Base32 密钥输入
            OutlinedTextField(
                value = localSecret,
                onValueChange = { input ->
                    // 仅允许 Base32 有效字符（A-Z、2-7）；不接收 '=' 填充符，
                    // 防止纯填充符（如 "===="）被当作非空密钥 → decodeBase32 得空 key 导致闪退
                    val filtered = input.uppercase().filter { c -> c in 'A'..'Z' || c in '2'..'7' }
                    localSecret = filtered
                    // 输入即视为未保存：动态码隐藏，直至再次按下「保存」
                    hasSaved = false
                    secretError = if (filtered.isBlank()) null
                        else if (filtered.length < 16) "密钥长度过短（至少 16 位）" else null
                },
                label = { Text("TOTP 密钥 (Base32)") },
                placeholder = {
                    Text("输入 Base32 密钥", color = MaterialTheme.colorScheme.onSurfaceVariant)
                },
                singleLine = true,
                isError = hasAttemptedSubmit && (localSecret.isBlank() || localSecret.length < 16),
                supportingText = if (hasAttemptedSubmit && (localSecret.isBlank() || localSecret.length < 16)) {
                    { Text(
                        if (localSecret.isBlank()) "请输入 TOTP 密钥" else "密钥长度过短（至少 16 位）",
                        color = MaterialTheme.colorScheme.error
                    ) }
                } else if (secretError != null) {
                    { Text(secretError!!, color = MaterialTheme.colorScheme.error) }
                } else null,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = defaultTextFieldColors()
            )

            // 动态码展示区（仅密钥 ≥16 位时显示）
            if (isCodeVisible) {
                Card(
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(12.dp),
                    colors = CardDefaults.cardColors(
                        containerColor = MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.3f)
                    )
                ) {
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(20.dp),
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        Text(
                            text = "当前动态码",
                            style = MaterialTheme.typography.labelMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )

                        Text(
                            text = currentCode,
                            fontFamily = FontFamily.Monospace,
                            fontSize = 36.sp,
                            fontWeight = FontWeight.Bold,
                            textAlign = TextAlign.Center,
                            color = MaterialTheme.colorScheme.primary,
                            letterSpacing = 4.sp
                        )

                        Spacer(modifier = Modifier.height(4.dp))

                        // 倒计时进度条
                        LinearProgressIndicator(
                            progress = { progress },
                            modifier = Modifier
                                .fillMaxWidth()
                                .height(4.dp),
                            color = if (remainingSeconds <= 5) MaterialTheme.colorScheme.error
                                    else MaterialTheme.colorScheme.primary,
                            trackColor = MaterialTheme.colorScheme.surfaceVariant,
                        )

                        Text(
                            text = "${remainingSeconds}秒后刷新",
                            style = MaterialTheme.typography.bodySmall,
                            color = if (remainingSeconds <= 5) MaterialTheme.colorScheme.error
                                    else MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                }
            }

            Spacer(modifier = Modifier.height(4.dp))

            // 操作按钮
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                // 清除密钥
                if (localSecret.isNotBlank()) {
                    OutlinedButton(
                        onClick = {
                            localSecret = ""
                            onSecretChange("")
                            hasSaved = false
                            hasAttemptedSubmit = false
                        },
                        modifier = Modifier
                            .weight(1f)
                            .height(48.dp),
                        shape = RoundedCornerShape(12.dp),
                        colors = ButtonDefaults.outlinedButtonColors(
                            contentColor = MaterialTheme.colorScheme.error
                        )
                    ) {
                        Text("清除密钥")
                    }
                }

                // 保存：密钥 ≥16 位才允许保存（过短提示错误，不落库）；
                // 保存后不关闭对话框，而是生成并展示动态码供用户核对，
                // 确认后点「完成」或右上角关闭按钮退出
                Button(
                    onClick = {
                        if (localSecret.length < 16) {
                            hasAttemptedSubmit = true
                            return@Button
                        }
                        onSecretChange(localSecret)
                        hasSaved = true
                        hasAttemptedSubmit = false
                    },
                    modifier = Modifier
                        .weight(1f)
                        .height(48.dp),
                    shape = RoundedCornerShape(12.dp),
                    enabled = localSecret.isNotBlank()
                ) {
                    Text("保存")
                }
            }

            // 保存后展示「完成」按钮，用户确认动态码后手动关闭对话框
            if (hasSaved) {
                OutlinedButton(
                    onClick = onDismiss,
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(48.dp),
                    shape = RoundedCornerShape(12.dp)
                ) {
                    Text("完成")
                }
            }
        }
    }
}
