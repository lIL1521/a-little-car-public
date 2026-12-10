package com.carcontrol.app.ui.screens.sec_component

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.carcontrol.app.ui.ui_luoji.ConfigValidationLogic

/**
 * 大模型配置对话框
 * 从 AppInfoDialog 提取
 *
 * 使用本地状态缓存输入，仅在点击确认时提交到父组件，
 * 取消或外部关闭时不会将无效数据写入父状态。
 */
@Composable
fun LlmConfigDialog(
    apiKey: String,
    onApiKeyChange: (String) -> Unit,
    address: String,
    onAddressChange: (String) -> Unit,
    prompt: String,
    onPromptChange: (String) -> Unit,
    onDismiss: () -> Unit
) {
    // 本地缓存输入值，确认时才提交到父组件
    var localApiKey by remember { mutableStateOf(apiKey) }
    var localAddress by remember { mutableStateOf(address) }
    var localPrompt by remember { mutableStateOf(prompt) }
    var addressError by remember { mutableStateOf(ConfigValidationLogic.validateUrl(localAddress)) }
    var apiKeyError by remember { mutableStateOf<String?>(null) }
    var promptError by remember { mutableStateOf<String?>(null) }
    var hasAttemptedSubmit by remember { mutableStateOf(false) }

    val canConfirm = remember(localApiKey, localAddress, localPrompt) {
        ConfigValidationLogic.canConfirmLlmConfig(localApiKey, localAddress, localPrompt)
    }
    val allFieldsFilled = localApiKey.isNotBlank() && localAddress.isNotBlank() && localPrompt.isNotBlank()

    DialogCard(onDismiss = onDismiss) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(20.dp),
            verticalArrangement = androidx.compose.foundation.layout.Arrangement.spacedBy(16.dp)
        ) {
            DialogHeader(title = "大模型配置", onDismiss = onDismiss)

            // LLM API Key
            OutlinedTextField(
                value = localApiKey,
                onValueChange = {
                    localApiKey = it
                    apiKeyError = if (it.isBlank()) "API Key 不能为空" else null
                },
                label = { Text("大模型 API") },
                placeholder = {
                    Text("输入大模型 API Key", color = MaterialTheme.colorScheme.onSurfaceVariant)
                },
                singleLine = true,
                isError = (hasAttemptedSubmit && localApiKey.isBlank()) || apiKeyError != null,
                supportingText = if (hasAttemptedSubmit && localApiKey.isBlank()) {
                    { Text("此项不能为空", color = MaterialTheme.colorScheme.error) }
                } else if (apiKeyError != null) {
                    { Text(apiKeyError!!, color = MaterialTheme.colorScheme.error) }
                } else null,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = defaultTextFieldColors()
            )

            // LLM Address
            OutlinedTextField(
                value = localAddress,
                onValueChange = {
                    localAddress = it
                    addressError = if (it.isBlank() && hasAttemptedSubmit) "此项不能为空"
                        else ConfigValidationLogic.validateUrl(it)
                },
                label = { Text("大模型API链接") },
                placeholder = {
                    Text("输入大模型API服务地址", color = MaterialTheme.colorScheme.onSurfaceVariant)
                },
                singleLine = true,
                isError = (hasAttemptedSubmit && localAddress.isBlank()) || addressError != null,
                supportingText = if (hasAttemptedSubmit && localAddress.isBlank()) {
                    { Text("此项不能为空", color = MaterialTheme.colorScheme.error) }
                } else if (addressError != null) {
                    { Text(addressError!!, color = MaterialTheme.colorScheme.error) }
                } else null,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = defaultTextFieldColors()
            )

            // LLM Prompt (multiline)
            OutlinedTextField(
                value = localPrompt,
                onValueChange = {
                    localPrompt = it
                    promptError = if (it.isBlank()) "Prompt 不能为空" else null
                },
                label = { Text("大模型 Prompt") },
                placeholder = {
                    Text("输入系统提示词", color = MaterialTheme.colorScheme.onSurfaceVariant)
                },
                minLines = 3,
                maxLines = 6,
                isError = (hasAttemptedSubmit && localPrompt.isBlank()) || promptError != null,
                supportingText = if (hasAttemptedSubmit && localPrompt.isBlank()) {
                    { Text("此项不能为空", color = MaterialTheme.colorScheme.error) }
                } else if (promptError != null) {
                    { Text(promptError!!, color = MaterialTheme.colorScheme.error) }
                } else null,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(12.dp),
                colors = defaultTextFieldColors()
            )

            OutlinedButton(
                onClick = {
                    if (!allFieldsFilled || !canConfirm) {
                        hasAttemptedSubmit = true
                        return@OutlinedButton
                    }
                    onApiKeyChange(localApiKey)
                    onAddressChange(localAddress)
                    onPromptChange(localPrompt)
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
                Text(if (canConfirm) "确认" else if (allFieldsFilled) "格式有误" else "请填写所有项目")
            }
        }
    }
}
