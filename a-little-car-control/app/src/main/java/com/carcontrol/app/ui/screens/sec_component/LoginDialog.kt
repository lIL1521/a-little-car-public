package com.carcontrol.app.ui.screens.sec_component

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import com.carcontrol.app.R
import com.carcontrol.app.ui.theme.CarControlTheme
import com.carcontrol.app.ui.viewmodel.LoginUiState

/**
 * 登录对话框
 * 可复用的用户名/密码登录弹窗
 */
@Composable
fun LoginDialog(
    onDismiss: () -> Unit,
    onLogin: (username: String, password: String) -> Unit,
    loginState: LoginUiState = LoginUiState.Idle
) {
    var username by remember { mutableStateOf("") }
    var password by remember { mutableStateOf("") }
    var showPassword by remember { mutableStateOf(false) }
    var usernameError by remember { mutableStateOf<String?>(null) }
    var passwordError by remember { mutableStateOf<String?>(null) }

    // 检测是否包含中文字符
    fun hasChinese(text: String): Boolean = text.any { it in '\u4e00'..'\u9fff' || it in '\u3400'..'\u4dbf' }

    val isLoading = loginState is LoginUiState.Loading

    DialogCard(onDismiss = onDismiss) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(20.dp),
            verticalArrangement = androidx.compose.foundation.layout.Arrangement.spacedBy(16.dp)
        ) {
            DialogHeader(
                title = "登录",
                onDismiss = onDismiss
            )

            // 用户名
            OutlinedTextField(
                value = username,
                onValueChange = {
                    username = it
                    usernameError = if (hasChinese(it)) "用户名不能包含中文" else null
                },
                label = { Text("用户名") },
                placeholder = { Text("输入用户名或邮箱") },
                leadingIcon = {
                    Icon(
                        painter = painterResource(R.drawable.account_circle_outline),
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                },
                singleLine = true,
                isError = usernameError != null,
                supportingText = usernameError?.let { { Text(it) } },
                enabled = !isLoading,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = OutlinedTextFieldDefaults.colors(
                    focusedBorderColor = MaterialTheme.colorScheme.primary,
                    unfocusedBorderColor = MaterialTheme.colorScheme.outline
                )
            )

            // 密码
            OutlinedTextField(
                value = password,
                onValueChange = {
                    password = it
                    passwordError = if (hasChinese(it)) "密码不能包含中文" else null
                },
                label = { Text("密码") },
                placeholder = { Text("输入密码") },
                leadingIcon = {
                    Icon(
                        painter = painterResource(R.drawable.eye_outline),
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                },
                trailingIcon = {
                    IconButton(onClick = { showPassword = !showPassword }) {
                        Text(
                            text = if (showPassword) "🙈" else "👁",
                            style = MaterialTheme.typography.labelLarge
                        )
                    }
                },
                singleLine = true,
                visualTransformation = if (showPassword) VisualTransformation.None
                    else PasswordVisualTransformation(),
                isError = passwordError != null,
                supportingText = passwordError?.let { { Text(it) } },
                enabled = !isLoading,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = OutlinedTextFieldDefaults.colors(
                    focusedBorderColor = MaterialTheme.colorScheme.primary,
                    unfocusedBorderColor = MaterialTheme.colorScheme.outline
                )
            )

            // 错误提示
            if (loginState is LoginUiState.Error) {
                Text(
                    text = loginState.message,
                    color = MaterialTheme.colorScheme.error,
                    style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.padding(start = 4.dp)
                )
            }

            Spacer(modifier = Modifier.height(4.dp))

            // 按钮行
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = androidx.compose.foundation.layout.Arrangement.spacedBy(12.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                OutlinedButton(
                    onClick = onDismiss,
                    modifier = Modifier
                        .weight(1f)
                        .height(48.dp),
                    shape = RoundedCornerShape(12.dp),
                    enabled = !isLoading
                ) {
                    Text("取消")
                }

                Button(
                    onClick = {
                        usernameError = if (username.isBlank()) "请输入用户名"
                            else if (hasChinese(username)) "用户名不能包含中文" else null
                        passwordError = if (password.isBlank()) "请输入密码"
                            else if (hasChinese(password)) "密码不能包含中文" else null
                        if (usernameError == null && passwordError == null) {
                            onLogin(username, password)
                        }
                    },
                    modifier = Modifier
                        .weight(1f)
                        .height(48.dp),
                    shape = RoundedCornerShape(12.dp),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = MaterialTheme.colorScheme.primary
                    ),
                    enabled = !isLoading
                ) {
                    if (isLoading) {
                        CircularProgressIndicator(
                            modifier = Modifier.size(20.dp),
                            color = MaterialTheme.colorScheme.onPrimary,
                            strokeWidth = 2.dp
                        )
                    } else {
                        Text("登录")
                    }
                }
            }
        }
    }
}

@Preview(showBackground = true)
@Composable
private fun LoginDialogPreview() {
    CarControlTheme {
        LoginDialog(onDismiss = {}, onLogin = { _, _ -> })
    }
}
