package com.carcontrol.app.ui.screens

import android.content.Context
import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.core.content.edit
import androidx.security.crypto.EncryptedSharedPreferences
import androidx.security.crypto.MasterKey
import com.carcontrol.app.R
import com.carcontrol.app.ui.screens.sec_component.AppInfoSection
import com.carcontrol.app.ui.screens.sec_component.ConfigSectionItem
import com.carcontrol.app.ui.screens.sec_component.DialogCard
import com.carcontrol.app.ui.screens.sec_component.DialogHeader
import com.carcontrol.app.ui.screens.sec_component.LlmConfigDialog
import com.carcontrol.app.ui.screens.sec_component.SectionDivider
import com.carcontrol.app.ui.screens.sec_component.ServerConfigDialog
import com.carcontrol.app.ui.screens.sec_component.SettingsSwitchRow
import com.carcontrol.app.ui.screens.sec_component.TotpConfigDialog
import com.carcontrol.app.ui.screens.sec_component.VoiceRecognitionConfigDialog
import com.carcontrol.app.ui.ui_luoji.AppDialogLogic
import com.carcontrol.app.ui.ui_luoji.DebugModeState
import com.carcontrol.app.willdo.data.local.ServerUrlProvider
import dagger.hilt.EntryPoint
import dagger.hilt.InstallIn
import dagger.hilt.android.EntryPointAccessors
import dagger.hilt.components.SingletonComponent

@EntryPoint
@InstallIn(SingletonComponent::class)
interface ServerUrlProviderEntryPoint {
    fun getServerUrlProvider(): ServerUrlProvider
}

// ── SharedPreferences keys ──
private const val PREFS_NAME = "app_config"
private const val KEY_SERVER_ADDR = "server_address"
private const val KEY_SERVER_PORT = "server_port"
private const val KEY_MQTT_ADDR = "mqtt_address"
private const val KEY_MQTT_PORT = "mqtt_port"
private const val KEY_CERT_FILE = "cert_file_name"

// ── EncryptedSharedPreferences(与 SecureStorage 同源) ──
private const val SECURE_PREFS_NAME = "car_control_secure_prefs"
private const val KEY_SPEECH_API = "speech_api"
private const val KEY_SPEECH_INFO = "speech_info"
private const val KEY_LLM_API = "llm_api"
private const val KEY_LLM_ADDR = "llm_address"
private const val KEY_LLM_PROMPT = "llm_prompt"
private const val KEY_TOTP_SECRET = "totp_secret"

@Composable
fun AppInfoDialog(
    onDismiss: () -> Unit
) {
    val context = LocalContext.current
    val prefs = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)

    // 加密存储（与 SettingsUseCase/SecureStorage 共享数据）
    val securePrefs = remember {
        val mk = MasterKey.Builder(context)
            .setKeyScheme(MasterKey.KeyScheme.AES256_GCM)
            .build()
        EncryptedSharedPreferences.create(
            context, SECURE_PREFS_NAME, mk,
            EncryptedSharedPreferences.PrefKeyEncryptionScheme.AES256_SIV,
            EncryptedSharedPreferences.PrefValueEncryptionScheme.AES256_GCM
        )
    }

    // 从加密存储加载语音/大模型配置（与 SettingsUseCase 同源）
    var voiceAddress by remember { mutableStateOf(securePrefs.getString(KEY_SPEECH_API, "") ?: "") }
    var voiceInfo by remember { mutableStateOf(securePrefs.getString(KEY_SPEECH_INFO, "") ?: "") }
    var showVoiceDialog by remember { mutableStateOf(false) }

    var llmApiKey by remember { mutableStateOf(securePrefs.getString(KEY_LLM_API, "") ?: "") }
    var llmAddress by remember { mutableStateOf(securePrefs.getString(KEY_LLM_ADDR, "") ?: "") }
    var llmPrompt by remember { mutableStateOf(securePrefs.getString(KEY_LLM_PROMPT, "") ?: "") }
    var showLlmDialog by remember { mutableStateOf(false) }

    var biometricEnabled by remember { mutableStateOf(false) }
    var biometricStatusText by remember { mutableStateOf("") }

    var showDebugPanel by remember { mutableStateOf(false) }

    // 从 SharedPreferences 加载服务器配置
    var serverAddress by remember { mutableStateOf(prefs.getString(KEY_SERVER_ADDR, "") ?: "") }
    var serverPort by remember { mutableStateOf(prefs.getString(KEY_SERVER_PORT, "") ?: "") }
    var mqttAddress by remember { mutableStateOf(prefs.getString(KEY_MQTT_ADDR, "") ?: "") }
    var mqttPort by remember { mutableStateOf(prefs.getString(KEY_MQTT_PORT, "") ?: "") }
    var certFileName by remember { mutableStateOf(prefs.getString(KEY_CERT_FILE, "") ?: "") }
    var certFileUri by remember { mutableStateOf<Uri?>(null) }
    var showServerDialog by remember { mutableStateOf(false) }

    // TOTP 密钥（与 SecureStorage 同源）
    var totpSecret by remember { mutableStateOf(securePrefs.getString(KEY_TOTP_SECRET, "") ?: "") }
    var showTotpDialog by remember { mutableStateOf(false) }

    // 持久化配置到对应存储
    fun saveAllConfig() {
        // 语音/大模型 → 加密存储（与 SettingsUseCase 共享）
        securePrefs.edit {
            putString(KEY_SPEECH_API, voiceAddress)
            putString(KEY_SPEECH_INFO, voiceInfo)
            putString(KEY_LLM_API, llmApiKey)
            putString(KEY_LLM_ADDR, llmAddress)
            putString(KEY_LLM_PROMPT, llmPrompt)
        }
        // 服务器配置 → 普通 SharedPreferences
        prefs.edit {
            putString(KEY_SERVER_ADDR, serverAddress)
            putString(KEY_SERVER_PORT, serverPort)
            putString(KEY_MQTT_ADDR, mqttAddress)
            putString(KEY_MQTT_PORT, mqttPort)
            putString(KEY_CERT_FILE, certFileName)
        }
        // 同步到运行时 ServerUrlProvider，使 Retrofit 立即使用新地址
        runCatching {
            val entryPoint = EntryPointAccessors.fromApplication(
                context.applicationContext,
                ServerUrlProviderEntryPoint::class.java
            )
            entryPoint.getServerUrlProvider().update(serverAddress, serverPort)
        }
    }

    val certFilePicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? ->
        if (uri != null) {
            certFileUri = uri
            val cursor = context.contentResolver.query(uri, null, null, null, null)
            cursor?.use {
                if (it.moveToFirst()) {
                    val nameIndex = it.getColumnIndex(android.provider.OpenableColumns.DISPLAY_NAME)
                    if (nameIndex >= 0) {
                        certFileName = it.getString(nameIndex)
                    }
                }
            }
        }
    }

    // Sub-dialogs
    if (showVoiceDialog) {
        VoiceRecognitionConfigDialog(
            address = voiceAddress,
            onAddressChange = { voiceAddress = it; saveAllConfig() },
            info = voiceInfo,
            onInfoChange = { voiceInfo = it; saveAllConfig() },
            onDismiss = {
                showVoiceDialog = false
                saveAllConfig()
            }
        )
    }
    if (showLlmDialog) {
        LlmConfigDialog(
            apiKey = llmApiKey,
            onApiKeyChange = { llmApiKey = it; saveAllConfig() },
            address = llmAddress,
            onAddressChange = { llmAddress = it; saveAllConfig() },
            prompt = llmPrompt,
            onPromptChange = { llmPrompt = it; saveAllConfig() },
            onDismiss = {
                showLlmDialog = false
                saveAllConfig()
            }
        )
    }
    if (showDebugPanel) {
        DebugModePanel(onDismiss = { showDebugPanel = false })
    }
    if (showServerDialog) {
        ServerConfigDialog(
            serverAddress = serverAddress,
            onServerAddressChange = { serverAddress = it },
            serverPort = serverPort,
            onServerPortChange = { serverPort = it },
            mqttAddress = mqttAddress,
            onMqttAddressChange = { mqttAddress = it },
            mqttPort = mqttPort,
            onMqttPortChange = { mqttPort = it },
            certFileName = certFileName,
            onCertFileClick = {
                certFilePicker.launch(
                    arrayOf(
                        "application/x-x509-ca-cert", "application/x-pem-file",
                        "application/x-pkcs12", "application/pkix-cert",
                        "application/pkcs8", "application/pkcs10",
                        "application/x-java-keystore", "application/octet-stream"
                    )
                )
            },
            onClearCertFile = { certFileName = ""; certFileUri = null },
            onDismiss = {
                showServerDialog = false
                saveAllConfig()
            }
        )
    }
    if (showTotpDialog) {
        TotpConfigDialog(
            initialSecret = totpSecret,
            onSecretChange = { newSecret ->
                totpSecret = newSecret
                securePrefs.edit { putString(KEY_TOTP_SECRET, newSecret) }
            },
            onDismiss = { showTotpDialog = false }
        )
    }

    DialogCard(onDismiss = onDismiss) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(16.dp)
        ) {
            DialogHeader(title = "应用信息", onDismiss = onDismiss)

            SectionDivider()
            Spacer(modifier = Modifier.height(16.dp))

            AppInfoSection()

            SectionDivider()
            Spacer(modifier = Modifier.height(12.dp))

            ConfigSectionItem(
                icon = R.drawable.microphone_settings,
                title = "语音识别配置",
                summary = if (voiceAddress.isNotEmpty()) "地址: $voiceAddress" else "点击配置语音识别参数",
                onClick = { showVoiceDialog = true }
            )

            SectionDivider()
            Spacer(modifier = Modifier.height(12.dp))

            ConfigSectionItem(
                icon = R.drawable.settings_5_line,
                title = "大模型配置",
                summary = if (llmApiKey.isNotEmpty()) "API: ${llmApiKey.take(8)}..." else "点击配置大模型参数",
                onClick = { showLlmDialog = true }
            )

            SectionDivider()
            Spacer(modifier = Modifier.height(12.dp))

            ConfigSectionItem(
                icon = R.drawable.server_network,
                title = "服务器配置",
                summary = if (serverAddress.isNotEmpty()) "${serverAddress}:${serverPort}" else "点击配置服务器连接参数",
                onClick = { showServerDialog = true }
            )

            SectionDivider()
            Spacer(modifier = Modifier.height(12.dp))

            // TOTP 配置
            ConfigSectionItem(
                icon = R.drawable.security,
                title = "TOTP 动态码",
                summary = if (totpSecret.isNotEmpty()) "密钥已配置" else "点击配置 TOTP 验证密钥",
                onClick = { showTotpDialog = true }
            )

            SectionDivider()
            Spacer(modifier = Modifier.height(12.dp))

            // Debug Mode — tap label to open panel (only when ON)
            SettingsSwitchRow(
                icon = R.drawable.bug_line,
                title = "Debug模式",
                checked = DebugModeState.isEnabled.value,
                onCheckedChange = { enabled ->
                    AppDialogLogic.onDebugModeChanged(enabled, context)
                },
                onLabelClick = {
                    if (DebugModeState.isEnabled.value) {
                        showDebugPanel = true
                    }
                }
            )

            SectionDivider()
            Spacer(modifier = Modifier.height(12.dp))

            SettingsSwitchRow(
                icon = R.drawable.fingerprint,
                title = "生物识别保护",
                summary = biometricStatusText,
                checked = biometricEnabled,
                onCheckedChange = { enabled ->
                    if (enabled) {
                        AppDialogLogic.onBiometricToggle(
                            enabled = true, context = context,
                            onStatus = { biometricStatusText = it },
                            onSuccess = { biometricEnabled = true },
                            onFailure = { biometricEnabled = false }
                        )
                    } else {
                        biometricEnabled = false
                        biometricStatusText = ""
                        AppDialogLogic.onBiometricToggle(
                            enabled = false, context = context,
                            onStatus = {}, onSuccess = {}, onFailure = {}
                        )
                    }
                }
            )
        }
    }
}

@Preview(showBackground = true, showSystemUi = true)
@Composable
private fun AppInfoDialogPreview() {
    AppInfoDialog(onDismiss = {})
}
