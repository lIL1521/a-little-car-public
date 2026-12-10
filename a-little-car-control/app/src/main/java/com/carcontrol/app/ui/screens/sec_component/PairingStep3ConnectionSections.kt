package com.carcontrol.app.ui.screens.sec_component

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.unit.dp

@Composable
fun PairingStep3ConnectionSections(
    mergedPhase: Int,
    loginUsername: String,
    onLoginUsernameChange: (String) -> Unit,
    loginPassword: String,
    onLoginPasswordChange: (String) -> Unit,
    showLoginPassword: Boolean,
    onToggleLoginPassword: () -> Unit,
    loginError: String?,
    isLoggingIn: Boolean,
    loginSucceeded: Boolean,
    preLoggedIn: Boolean,
    totpRetriesLeft: Int,
    lockoutEndTime: Long,
    lockoutSecondsLeft: Int,
    totpCode: String,
    onTotpCodeChange: (String) -> Unit,
    authTotpError: String?,
    isSendingAuthTotp: Boolean,
    authTotpSent: Boolean,
    mqttServerHost: String,
    onMqttServerHostChange: (String) -> Unit,
    mqttServerPort: String,
    onMqttServerPortChange: (String) -> Unit,
    mqttServerError: String?,
    isSendingMqttServer: Boolean,
    mqttServerSent: Boolean,
    savedMqttHost: String,
    savedMqttPort: Int,
    onBackToStep2: () -> Unit,
    onBackToAuthPhase: () -> Unit,
    onStartLogin: () -> Unit,
    onSendAuthTotp: () -> Unit,
    onEnterMqttPhase: () -> Unit,
    onSendMqttServerConfig: () -> Unit,
    modifier: Modifier = Modifier
) {
    Column(
        modifier = modifier,
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        if (mergedPhase == 0 || mergedPhase == 1) {
            StepLabel("步骤 3a: 账户验证")

            OutlinedTextField(
                value = loginUsername,
                onValueChange = {
                    onLoginUsernameChange(it)
                },
                label = { Text("用户名") },
                singleLine = true,
                enabled = !isLoggingIn && mergedPhase == 0,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = defaultTextFieldColors()
            )
            OutlinedTextField(
                value = loginPassword,
                onValueChange = {
                    onLoginPasswordChange(it)
                },
                label = { Text("密码") },
                singleLine = true,
                enabled = !isLoggingIn && mergedPhase == 0,
                visualTransformation = if (showLoginPassword) {
                    VisualTransformation.None
                } else {
                    PasswordVisualTransformation()
                },
                trailingIcon = {
                    androidx.compose.material3.IconButton(onClick = onToggleLoginPassword) {
                        Text(if (showLoginPassword) "🙈" else "👁")
                    }
                },
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = defaultTextFieldColors()
            )
            if (loginError != null) {
                Text(
                    loginError,
                    color = MaterialTheme.colorScheme.error,
                    style = MaterialTheme.typography.bodySmall
                )
            }

            Spacer(Modifier.height(4.dp))

            val isLocked = lockoutEndTime > 0L
            if (isLocked) {
                Text(
                    "操作频繁，请 ${lockoutSecondsLeft / 60} 分 ${lockoutSecondsLeft % 60} 秒后重试",
                    color = MaterialTheme.colorScheme.error,
                    style = MaterialTheme.typography.bodyMedium
                )
            }
            Text(
                "剩余验证次数: $totpRetriesLeft",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            OutlinedTextField(
                value = totpCode,
                onValueChange = { input ->
                    onTotpCodeChange(input.filter { it.isDigit() }.take(6))
                },
                label = { Text("6 位 TOTP 动态码") },
                singleLine = true,
                enabled = !isSendingAuthTotp && !isLocked && mergedPhase == 0,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = defaultTextFieldColors()
            )
            if (authTotpError != null) {
                Text(
                    authTotpError,
                    color = MaterialTheme.colorScheme.error,
                    style = MaterialTheme.typography.bodySmall
                )
            }

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                OutlinedButton(
                    onClick = onBackToStep2,
                    modifier = Modifier
                        .weight(1f)
                        .height(48.dp),
                    shape = RoundedCornerShape(12.dp),
                    enabled = !isLoggingIn && !isSendingAuthTotp
                ) {
                    Text("上一步")
                }

                if (!loginSucceeded && !preLoggedIn && !authTotpSent) {
                    Button(
                        onClick = onStartLogin,
                        modifier = Modifier
                            .weight(1f)
                            .height(48.dp),
                        shape = RoundedCornerShape(12.dp),
                        enabled = loginUsername.isNotBlank() && loginPassword.isNotBlank() && !isLoggingIn
                    ) {
                        if (isLoggingIn) {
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

                if ((loginSucceeded || preLoggedIn) && totpCode.length == 6 && !authTotpSent) {
                    Button(
                        onClick = onSendAuthTotp,
                        modifier = Modifier
                            .weight(1f)
                            .height(48.dp),
                        shape = RoundedCornerShape(12.dp),
                        enabled = !isSendingAuthTotp && !isLocked
                    ) {
                        if (isSendingAuthTotp) {
                            CircularProgressIndicator(
                                modifier = Modifier.size(20.dp),
                                color = MaterialTheme.colorScheme.onPrimary,
                                strokeWidth = 2.dp
                            )
                        } else {
                            Text("发送验证")
                        }
                    }
                }

                if (authTotpSent && !mqttServerSent) {
                    Button(
                        onClick = onEnterMqttPhase,
                        modifier = Modifier
                            .weight(1f)
                            .height(48.dp),
                        shape = RoundedCornerShape(12.dp)
                    ) {
                        Text("下一步")
                    }
                }
            }

            if (isSendingAuthTotp) {
                Spacer(Modifier.height(4.dp))
                Text(
                    "正在发送 cTW5 并等待 cTW-received...",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.primary
                )
            }

            if (authTotpSent) {
                Spacer(Modifier.height(4.dp))
                Text(
                    "✓ 账户验证成功，已收到 cTW-received",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.primary
                )
            }
        }

        if (mergedPhase == 2 || mergedPhase == 3) {
            StepLabel("步骤 3b: MQTT 通道配置")

            Text(
                "账户验证成功，请配置 MQTT 服务器",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )

            OutlinedTextField(
                value = mqttServerHost,
                onValueChange = onMqttServerHostChange,
                label = { Text("MQTT 服务器地址") },
                placeholder = { Text(savedMqttHost.ifBlank { "192.168.1.100" }) },
                singleLine = true,
                enabled = !isSendingMqttServer && mergedPhase == 2,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = defaultTextFieldColors()
            )
            OutlinedTextField(
                value = mqttServerPort,
                onValueChange = { input ->
                    onMqttServerPortChange(input.filter { it.isDigit() })
                },
                label = { Text("MQTT 端口") },
                placeholder = { Text(savedMqttPort.toString()) },
                singleLine = true,
                enabled = !isSendingMqttServer && mergedPhase == 2,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = defaultTextFieldColors()
            )
            if (mqttServerError != null) {
                Text(
                    mqttServerError,
                    color = MaterialTheme.colorScheme.error,
                    style = MaterialTheme.typography.bodySmall
                )
            }

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                if (!mqttServerSent) {
                    OutlinedButton(
                        onClick = onBackToAuthPhase,
                        modifier = Modifier
                            .weight(1f)
                            .height(48.dp),
                        shape = RoundedCornerShape(12.dp),
                        enabled = !isSendingMqttServer
                    ) {
                        Text("上一步")
                    }
                    Button(
                        onClick = onSendMqttServerConfig,
                        modifier = Modifier
                            .weight(1f)
                            .height(48.dp),
                        shape = RoundedCornerShape(12.dp),
                        enabled = mqttServerHost.isNotBlank() && !isSendingMqttServer
                    ) {
                        if (isSendingMqttServer) {
                            CircularProgressIndicator(
                                modifier = Modifier.size(20.dp),
                                color = MaterialTheme.colorScheme.onPrimary,
                                strokeWidth = 2.dp
                            )
                        } else {
                            Text("发送 MQTT 配置")
                        }
                    }
                }
            }

            if (isSendingMqttServer) {
                Spacer(Modifier.height(4.dp))
                Text(
                    "正在发送 MQTT 服务器配置并等待 cTW-received...",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.primary
                )
            }

            if (mqttServerSent) {
                Spacer(Modifier.height(4.dp))
                Text(
                    "MQTT 配置已下发，正在进入连接...",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.primary
                )
            }
        }
    }
}

@Composable
fun PairingStep4MqttConnectionSection(
    mqttResult: String?,
    isConnectingMqtt: Boolean,
    mqttSuccess: Boolean,
    hasSavedMqttCredential: Boolean,
    mqttClientId: String,
    mqttBrokerUrl: String,
    onStartConnect: () -> Unit,
    onRetry: () -> Unit,
    onDismiss: () -> Unit,
    modifier: Modifier = Modifier
) {
    Column(
        modifier = modifier,
        verticalArrangement = Arrangement.spacedBy(12.dp),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        StepLabel("步骤 4: 通道切换")
        Spacer(Modifier.height(8.dp))

        if (mqttResult == null && !isConnectingMqtt) {
            Button(
                onClick = onStartConnect,
                modifier = Modifier
                    .fillMaxWidth()
                    .height(48.dp),
                shape = RoundedCornerShape(12.dp)
            ) {
                Text("开始连接 MQTT")
            }
            if (hasSavedMqttCredential) {
                Text(
                    "✓ 已有已保存的 MQTT 凭据，将直接连接服务器",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.primary
                )
            } else {
                Text(
                    "将获取MQTT凭证并连接服务器",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        } else if (isConnectingMqtt || !mqttSuccess) {
            if (isConnectingMqtt) {
                CircularProgressIndicator(color = MaterialTheme.colorScheme.primary)
            }
            Spacer(Modifier.height(8.dp))
            Text(
                mqttResult ?: "连接中...",
                style = MaterialTheme.typography.bodyMedium,
                color = if (mqttSuccess) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface
            )
            if (!mqttSuccess && mqttResult != null) {
                Spacer(Modifier.height(12.dp))
                OutlinedButton(
                    onClick = onRetry,
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(48.dp),
                    shape = RoundedCornerShape(12.dp)
                ) {
                    Text("返回重试")
                }
                OutlinedButton(
                    onClick = onDismiss,
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(48.dp),
                    shape = RoundedCornerShape(12.dp)
                ) {
                    Text("取消")
                }
            }
        } else {
            Text(
                "✓ MQTT 连接成功",
                style = MaterialTheme.typography.titleMedium,
                color = MaterialTheme.colorScheme.primary
            )
            Spacer(Modifier.height(4.dp))
            Text(
                "正在切换至控制通道...",
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            if (mqttClientId.isNotBlank() || mqttBrokerUrl.isNotBlank()) {
                Spacer(Modifier.height(8.dp))
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 8.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    Text(
                        "凭证信息",
                        style = MaterialTheme.typography.labelLarge,
                        color = MaterialTheme.colorScheme.onSurface
                    )
                    if (mqttClientId.isNotBlank()) {
                        Row {
                            Text(
                                "客户端ID: ",
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )
                            Text(
                                mqttClientId,
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurface
                            )
                        }
                    }
                    if (mqttBrokerUrl.isNotBlank()) {
                        Row {
                            Text(
                                "服务器: ",
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )
                            Text(
                                mqttBrokerUrl,
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurface
                            )
                        }
                    }
                }
            }
            CircularProgressIndicator(
                modifier = Modifier.size(24.dp),
                color = MaterialTheme.colorScheme.primary,
                strokeWidth = 2.dp
            )
        }
    }
}
