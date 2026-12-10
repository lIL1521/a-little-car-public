package com.carcontrol.app.ui.screens.sec_component

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp

/**
 * 配网步骤 2: 服务器地址+端口输入
 */
@Composable
fun Step2ServerInput(
    serverHost: String,
    onServerHostChange: (String) -> Unit,
    serverPort: String,
    onServerPortChange: (String) -> Unit,
    onBack: () -> Unit,
    onNext: () -> Unit,
    modifier: Modifier = Modifier,
    isSending: Boolean = false,
    sendError: String? = null
) {
    Column(
        modifier = modifier,
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        StepLabel("步骤 2: 服务器配置")

        OutlinedTextField(
            value = serverHost,
            onValueChange = { input ->
                // 限制：最多一个冒号、一个斜杠，只允许合法字符
                val colonCount = input.count { it == ':' }
                val slashCount = input.count { it == '/' }
                if (colonCount <= 1 && slashCount <= 1) {
                    onServerHostChange(input)
                }
            },
            label = { Text("服务器地址") },
            placeholder = { Text("192.168.1.100 或 api.yourcar.com", color = MaterialTheme.colorScheme.onSurfaceVariant) },
            singleLine = true,
            enabled = !isSending,
            modifier = Modifier.fillMaxWidth(),
            shape = RoundedCornerShape(12.dp),
            colors = defaultTextFieldColors()
        )

        OutlinedTextField(
            value = serverPort,
            onValueChange = { onServerPortChange(it.filter { c -> c.isDigit() }) },
            label = { Text("端口号") },
            placeholder = { Text("8080", color = MaterialTheme.colorScheme.onSurfaceVariant) },
            singleLine = true,
            enabled = !isSending,
            modifier = Modifier.fillMaxWidth(),
            shape = RoundedCornerShape(12.dp),
            colors = defaultTextFieldColors()
        )

        if (sendError != null) {
            Text(
                text = sendError,
                color = MaterialTheme.colorScheme.error,
                style = MaterialTheme.typography.bodySmall
            )
        }

        Spacer(modifier = Modifier.height(8.dp))

        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            OutlinedButton(
                onClick = onBack,
                modifier = Modifier
                    .weight(1f)
                    .height(48.dp),
                shape = RoundedCornerShape(12.dp),
                enabled = !isSending
            ) {
                Text("上一步")
            }
            Button(
                onClick = onNext,
                modifier = Modifier
                    .weight(1f)
                    .height(48.dp),
                shape = RoundedCornerShape(12.dp),
                enabled = serverHost.isNotBlank() && serverPort.isNotBlank() && !isSending
            ) {
                if (isSending) {
                    CircularProgressIndicator(
                        modifier = Modifier.size(20.dp),
                        color = MaterialTheme.colorScheme.onPrimary,
                        strokeWidth = 2.dp
                    )
                } else {
                    Text("发送服务器地址")
                }
            }
        }
    }
}
