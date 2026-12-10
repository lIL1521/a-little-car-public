package com.carcontrol.app.ui.screens

import android.widget.Toast
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.hilt.navigation.compose.hiltViewModel
import com.carcontrol.app.R
import com.carcontrol.app.ui.screens.sec_component.ConfigSectionItem
import com.carcontrol.app.ui.screens.sec_component.ConfirmDialog
import com.carcontrol.app.ui.screens.sec_component.DangerousOperationEntry
import com.carcontrol.app.ui.screens.sec_component.DangerousOperationWarning
import com.carcontrol.app.ui.screens.sec_component.LoginDialog
import com.carcontrol.app.ui.screens.sec_component.SettingsSliderCard
import com.carcontrol.app.ui.theme.CarControlTheme
import com.carcontrol.app.ui.viewmodel.LoginUiState
import com.carcontrol.app.ui.viewmodel.SettingsViewModel

@Composable
fun SettingsScreen(
    onNavigateToColorAdjustment: () -> Unit = {},
    onRestartApp: () -> Unit = {}
) {
    val settingsViewModel: SettingsViewModel = hiltViewModel()
    val isLoggedIn by settingsViewModel.isLoggedIn.collectAsState()
    val displayName by settingsViewModel.displayName.collectAsState()
    val loginState by settingsViewModel.loginState.collectAsState()
    val mqttKeepAliveValue by settingsViewModel.mqttKeepAlive.collectAsState()
    val bleSpeedLimitValue by settingsViewModel.bleSpeedLimit.collectAsState()
    val logoutResult by settingsViewModel.logoutResult.collectAsState()
    val isMqttOrBleConnected by settingsViewModel.isMqttOrBleConnected.collectAsState()
    val context = LocalContext.current
    val scrollState = rememberScrollState()

    // State for UI controls
    var mqttKeepAlive by remember { mutableFloatStateOf(mqttKeepAliveValue.toFloat()) }
    var bleEmergencySpeed by remember { mutableFloatStateOf(bleSpeedLimitValue.toFloat()) }
    var showDangerWarning by remember { mutableStateOf(false) }
    var showLogoutConfirm by remember { mutableStateOf(false) }
    var showLoginDialog by remember { mutableStateOf(false) }

    LaunchedEffect(mqttKeepAliveValue) {
        mqttKeepAlive = mqttKeepAliveValue.toFloat()
    }

    LaunchedEffect(bleSpeedLimitValue) {
        bleEmergencySpeed = bleSpeedLimitValue.toFloat()
    }

    // 登录成功时关闭弹窗并重置状态
    LaunchedEffect(loginState) {
        if (loginState is LoginUiState.Success) {
            showLoginDialog = false
            settingsViewModel.resetLoginState()
        }
    }

    // 登出完成时弹 Toast 提示
    LaunchedEffect(logoutResult) {
        logoutResult?.let { msg ->
            Toast.makeText(context, msg, Toast.LENGTH_SHORT).show()
            settingsViewModel.consumeLogoutResult()
        }
    }

    // Login dialog
    if (showLoginDialog) {
        LoginDialog(
            onDismiss = {
                showLoginDialog = false
                settingsViewModel.resetLoginState()
            },
            onLogin = { username, password ->
                settingsViewModel.login(username, password)
            },
            loginState = loginState
        )
    }

    // Logout confirmation dialog — 连接态时提示将被断开
    if (showLogoutConfirm) {
        ConfirmDialog(
            title = "退出登录",
            message = if (isMqttOrBleConnected)
                "MQTT/BLE 已连接，退出登录将断开连接并清除登录凭证，是否继续？"
            else
                "确定要退出当前账号吗？",
            confirmText = "退出",
            onDismiss = { showLogoutConfirm = false },
            onConfirm = {
                showLogoutConfirm = false
                settingsViewModel.logout()
            }
        )
    }

    // Dangerous operation warning
    if (showDangerWarning) {
        DangerousOperationWarning(
            onDismiss = { showDangerWarning = false },
            isLoggedIn = isLoggedIn,
            onLogout = {
                settingsViewModel.logout()
                showDangerWarning = false
            },
            onResetNetwork = {
                settingsViewModel.resetNetworkConfig()
                showDangerWarning = false
            },
            onClearData = {
                settingsViewModel.clearAllData()
                showDangerWarning = false
                onRestartApp()
            },
            onResetOtp = {
                settingsViewModel.resetOtp()
                showDangerWarning = false
                onRestartApp()
            }
        )
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .windowInsetsPadding(WindowInsets.statusBars)
            .verticalScroll(scrollState)
            .padding(horizontal = 16.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        // Title
        Text(
            text = "设置",
            style = MaterialTheme.typography.headlineSmall,
            color = MaterialTheme.colorScheme.onBackground
        )

        // Account Info — 单击登录/退出
        AccountInfoCard(
            isLoggedIn = isLoggedIn,
            isConnected = isMqttOrBleConnected,
            displayName = displayName,
            onClick = {
                if (isLoggedIn) {
                    showLogoutConfirm = true
                } else {
                    showLoginDialog = true
                }
            }
        )

        // Dangerous operation entry (always visible)
        DangerousOperationEntry(
            onClick = { showDangerWarning = true }
        )

        Spacer(modifier = Modifier.height(4.dp))

        // UI Color Adjustment entry
        ConfigSectionItem(
            icon = R.drawable.settings_5_line,
            title = "UI 色彩调整",
            summary = "调整主色、次要色与强调色",
            onClick = onNavigateToColorAdjustment
        )

        Spacer(modifier = Modifier.height(4.dp))

        // MQTT Keep Alive Slider
        SettingsSliderCard(
            title = "MQTT 保活时间",
            value = mqttKeepAlive,
            onValueChange = {
                mqttKeepAlive = it
                settingsViewModel.updateMqttKeepAlive(it.toInt())
            },
            valueRange = settingsViewModel.mqttKeepAliveRange,
            valueDisplay = settingsViewModel.formatKeepAliveDisplay(mqttKeepAlive),
            steps = 10
        )

        // BLE Emergency Speed Slider
        SettingsSliderCard(
            title = "BLE 应急限速",
            value = bleEmergencySpeed,
            onValueChange = {
                bleEmergencySpeed = it
                settingsViewModel.updateBleSpeedLimit(it.toInt())
            },
            valueRange = settingsViewModel.bleEmergencySpeedRange,
            valueDisplay = settingsViewModel.formatSpeedDisplay(bleEmergencySpeed),
            steps = 8
        )


    }
}

@Composable
private fun AccountInfoCard(
    isLoggedIn: Boolean = false,
    isConnected: Boolean = false,
    displayName: String = "未登录",
    onClick: () -> Unit = {}
) {
    Card(
        modifier = Modifier
            .fillMaxWidth()
            .clickable(onClick = onClick),
        shape = RoundedCornerShape(12.dp),
        colors = CardDefaults.cardColors(
            containerColor = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.3f)
        )
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(16.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Icon(
                painter = painterResource(R.drawable.account_circle_outline),
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary,
                modifier = Modifier.size(36.dp)
            )
            Spacer(modifier = Modifier.width(12.dp))
            Column {
                Text(
                    text = displayName,
                    style = MaterialTheme.typography.titleMedium,
                    color = MaterialTheme.colorScheme.onSurface
                )
                Spacer(modifier = Modifier.height(4.dp))
                Text(
                    text = when {
                        isLoggedIn -> "点击可退出登录"
                        isConnected -> "MQTT/BLE 已连接 · 点击登录"
                        else -> "点击登录"
                    },
                    style = MaterialTheme.typography.bodySmall,
                    color = if (isLoggedIn || isConnected) MaterialTheme.colorScheme.onSurfaceVariant else MaterialTheme.colorScheme.tertiary
                )
            }
        }
    }
}

/**
 * 设置页内容（预览友好版，不依赖 ViewModel）
 */
@Composable
fun SettingsScreenContent(
    displayName: String = "未登录"
) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .windowInsetsPadding(WindowInsets.statusBars)
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        Text("设置", style = MaterialTheme.typography.headlineSmall)

        Card(
            modifier = Modifier.fillMaxWidth(),
            shape = RoundedCornerShape(12.dp),
            colors = CardDefaults.cardColors(
                containerColor = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.3f)
            )
        ) {
            Row(modifier = Modifier.fillMaxWidth().padding(16.dp),
                verticalAlignment = Alignment.CenterVertically) {
                Icon(painter = painterResource(R.drawable.ic_account_box),
                    contentDescription = null, modifier = Modifier.size(36.dp))
                Spacer(Modifier.width(12.dp))
                Text(displayName, style = MaterialTheme.typography.titleMedium)
            }
        }
        Text("预览模式 - 实际数据由 ViewModel 提供",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

@Preview(showBackground = true, showSystemUi = true)
@Composable
fun SettingsScreenPreview() {
    CarControlTheme {
        SettingsScreenContent()
    }
}
