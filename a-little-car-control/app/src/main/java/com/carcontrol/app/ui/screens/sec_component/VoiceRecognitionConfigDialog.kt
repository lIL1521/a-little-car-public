package com.carcontrol.app.ui.screens.sec_component

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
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
 * 语音识别配置对话框
 * 从 AppInfoDialog 提取
 *
 * 使用本地状态缓存输入，仅在点击确认时提交到父组件，
 * 取消或外部关闭时不会将无效数据写入父状态。
 */
@Composable
fun VoiceRecognitionConfigDialog(
    address: String,
    onAddressChange: (String) -> Unit,
    info: String,
    onInfoChange: (String) -> Unit,
    onDismiss: () -> Unit
) {
    // 本地缓存输入值，确认时才提交到父组件
    var localAddress by remember { mutableStateOf(address) }
    var localInfo by remember { mutableStateOf(info) }
    var addressError by remember { mutableStateOf(ConfigValidationLogic.validateUrl(localAddress)) }
    var infoError by remember { mutableStateOf<String?>(null) }
    var hasAttemptedSubmit by remember { mutableStateOf(false) }

    val canConfirm = remember(localAddress, localInfo) {
        ConfigValidationLogic.canConfirmVoiceConfig(localAddress, localInfo)
    }
    val allFieldsFilled = localAddress.isNotBlank() && localInfo.isNotBlank()

    DialogCard(onDismiss = onDismiss) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(20.dp),
            verticalArrangement = androidx.compose.foundation.layout.Arrangement.spacedBy(16.dp)
        ) {
            DialogHeader(title = "语音识别配置", onDismiss = onDismiss)

            OutlinedTextField(
                value = localAddress,
                onValueChange = {
                    localAddress = it
                    addressError = if (it.isBlank() && hasAttemptedSubmit) "此项不能为空"
                        else ConfigValidationLogic.validateUrl(it)
                },
                label = { Text("接收地址") },
                placeholder = {
                    Text("输入语音识别服务地址", color = MaterialTheme.colorScheme.onSurfaceVariant)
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

            OutlinedTextField(
                value = localInfo,
                onValueChange = {
                    localInfo = it
                    infoError = if (it.isBlank()) "API密钥不能为空" else null
                },
                label = { Text("API密钥") },
                placeholder = {
                    Text("输入API密钥", color = MaterialTheme.colorScheme.onSurfaceVariant)
                },
                singleLine = true,
                isError = (hasAttemptedSubmit && localInfo.isBlank()) || infoError != null,
                supportingText = if (hasAttemptedSubmit && localInfo.isBlank()) {
                    { Text("此项不能为空", color = MaterialTheme.colorScheme.error) }
                } else if (infoError != null) {
                    { Text(infoError!!, color = MaterialTheme.colorScheme.error) }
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
                    onAddressChange(localAddress)
                    onInfoChange(localInfo)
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
