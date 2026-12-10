package com.carcontrol.app.ui.screens.sec_component

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.unit.dp
import com.carcontrol.app.R

// ── Validation helpers ──
private fun isValidHttpUrl(url: String): Boolean =
    url.matches(Regex("^https?://.+$"))

private fun isValidMqttUrl(url: String): Boolean =
    url.matches(Regex("^(mqtts?://)?.+$"))

private fun isValidPort(port: String): Boolean {
    val p = port.toIntOrNull() ?: return false
    return p in 80..65030
}

/**
 * 服务器配置对话框
 * 从 AppInfoDialog 提取
 *
 * 使用本地状态管理输入，仅在确认时同步到父组件；
 * 直接关闭（X 按钮）不会保留无效输入，避免下次打开时显示错误。
 */
@Composable
fun ServerConfigDialog(
    serverAddress: String,
    onServerAddressChange: (String) -> Unit,
    serverPort: String,
    onServerPortChange: (String) -> Unit,
    mqttAddress: String,
    onMqttAddressChange: (String) -> Unit,
    mqttPort: String,
    onMqttPortChange: (String) -> Unit,
    certFileName: String,
    onCertFileClick: () -> Unit,
    onClearCertFile: () -> Unit,
    onDismiss: () -> Unit
) {
    // 本地状态：从 props 初始化，确认时再同步回父组件
    var localServerAddress by remember(serverAddress) { mutableStateOf(serverAddress) }
    var localServerPort by remember(serverPort) { mutableStateOf(serverPort) }
    // 存储值统一不含 scheme，前缀 "mqtt://" 由输入框固定展示
    var localMqttAddress by remember(mqttAddress) {
        mutableStateOf(mqttAddress.trim().replace("^mqtts?://".toRegex(), ""))
    }
    var localMqttPort by remember(mqttPort) { mutableStateOf(mqttPort) }

    // 用户是否尝试过提交（点击确认后显示所有字段的必填提示）
    var hasAttemptedSubmit by remember { mutableStateOf(false) }

    fun fieldError(value: String, valid: Boolean, formatHint: String): String? {
        if (hasAttemptedSubmit && value.isEmpty()) return "此项不能为空"
        if (value.isNotEmpty() && !valid) return formatHint
        return null
    }

    val serverAddressError = fieldError(localServerAddress, isValidHttpUrl(localServerAddress), "必须以 http:// 或 https:// 开头")
    val serverPortError = fieldError(localServerPort, isValidPort(localServerPort), "端口范围: 80 ~ 65030")
    val mqttAddressError = fieldError(localMqttAddress, isValidMqttUrl(localMqttAddress), "请输入有效的 IP 地址或域名")
    val mqttPortError = fieldError(localMqttPort, isValidPort(localMqttPort), "端口范围: 80 ~ 65030")

    val allFieldsFilled = localServerAddress.isNotEmpty() && localServerPort.isNotEmpty() &&
            localMqttAddress.isNotEmpty() && localMqttPort.isNotEmpty()
    val allValid = allFieldsFilled && isValidHttpUrl(localServerAddress) && isValidPort(localServerPort) &&
            isValidMqttUrl(localMqttAddress) && isValidPort(localMqttPort)

    DialogCard(onDismiss = onDismiss) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(20.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp)
        ) {
            DialogHeader(title = "服务器配置", onDismiss = onDismiss)

            // Server Address
            OutlinedTextField(
                value = localServerAddress,
                onValueChange = { localServerAddress = it },
                label = { Text("服务器地址") },
                placeholder = {
                    Text("http://example.com", color = MaterialTheme.colorScheme.onSurfaceVariant)
                },
                isError = serverAddressError != null,
                supportingText = serverAddressError?.let { { Text(it, color = MaterialTheme.colorScheme.error) } },
                singleLine = true,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = defaultTextFieldColors()
            )

            // Server Port
            OutlinedTextField(
                value = localServerPort,
                onValueChange = { localServerPort = it },
                label = { Text("服务器端口") },
                placeholder = {
                    Text("80 ~ 65030", color = MaterialTheme.colorScheme.onSurfaceVariant)
                },
                isError = serverPortError != null,
                supportingText = serverPortError?.let { { Text(it, color = MaterialTheme.colorScheme.error) } },
                singleLine = true,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = defaultTextFieldColors()
            )

            // MQTT Address
            OutlinedTextField(
                value = localMqttAddress,
                onValueChange = { input ->
                    // 固定前缀 "mqtt://" 由 prefix 展示；输入/粘贴时剥离可能带上的 scheme，避免重复
                    localMqttAddress = input.trim().replace("^mqtts?://".toRegex(), "")
                },
                label = { Text("MQTT 地址") },
                prefix = {
                    Text("mqtt://", color = MaterialTheme.colorScheme.onSurfaceVariant)
                },
                placeholder = {
                    Text("example.com", color = MaterialTheme.colorScheme.onSurfaceVariant)
                },
                isError = mqttAddressError != null,
                supportingText = mqttAddressError?.let { { Text(it, color = MaterialTheme.colorScheme.error) } },
                singleLine = true,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = defaultTextFieldColors()
            )

            // MQTT Port
            OutlinedTextField(
                value = localMqttPort,
                onValueChange = { localMqttPort = it },
                label = { Text("MQTT 端口") },
                placeholder = {
                    Text("80 ~ 65030", color = MaterialTheme.colorScheme.onSurfaceVariant)
                },
                isError = mqttPortError != null,
                supportingText = mqttPortError?.let { { Text(it, color = MaterialTheme.colorScheme.error) } },
                singleLine = true,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = defaultTextFieldColors()
            )

            // Certificate file upload section
            Text(
                text = "mTLS 证书认证",
                style = MaterialTheme.typography.titleSmall,
                color = MaterialTheme.colorScheme.onSurface
            )

            if (certFileName.isNotEmpty()) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        Icon(
                            painter = painterResource(R.drawable.settings_5_line),
                            contentDescription = null,
                            tint = MaterialTheme.colorScheme.primary,
                            modifier = Modifier.size(20.dp)
                        )
                        Text(
                            text = certFileName,
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurface
                        )
                    }
                    OutlinedButton(
                        onClick = onClearCertFile,
                        shape = RoundedCornerShape(8.dp),
                        colors = ButtonDefaults.outlinedButtonColors(
                            contentColor = MaterialTheme.colorScheme.error
                        )
                    ) {
                        Text("清除")
                    }
                }
            }

            OutlinedButton(
                onClick = onCertFileClick,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = ButtonDefaults.outlinedButtonColors(
                    contentColor = MaterialTheme.colorScheme.primary
                )
            ) {
                Text(if (certFileName.isEmpty()) "选择证书文件" else "更换证书文件")
            }

            Text(
                text = "支持格式: .crt .cer .pem .p12 .pfx .key .jks .bks",
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.6f)
            )

            OutlinedButton(
                onClick = {
                    if (!allFieldsFilled || !allValid) {
                        hasAttemptedSubmit = true
                        return@OutlinedButton
                    }
                    onServerAddressChange(localServerAddress)
                    onServerPortChange(localServerPort)
                    onMqttAddressChange(localMqttAddress)
                    onMqttPortChange(localMqttPort)
                    onDismiss()
                },
                modifier = Modifier
                    .fillMaxWidth()
                    .height(48.dp),
                shape = RoundedCornerShape(12.dp),
                enabled = allFieldsFilled,
                colors = ButtonDefaults.outlinedButtonColors(
                    contentColor = MaterialTheme.colorScheme.primary
                )
            ) {
                Text(if (allValid) "确认" else if (allFieldsFilled) "格式有误" else "请填写所有项目")
            }
        }
    }
}
