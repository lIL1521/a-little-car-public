package com.carcontrol.app.ui.screens

import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.carcontrol.app.ui.screens.sec_component.DialogCard
import com.carcontrol.app.ui.screens.sec_component.DialogHeader
import com.carcontrol.app.ui.screens.sec_component.PairingStep3ConnectionSections
import com.carcontrol.app.ui.screens.sec_component.PairingStep4MqttConnectionSection
import com.carcontrol.app.ui.screens.sec_component.PairingStepIndicator
import com.carcontrol.app.ui.screens.sec_component.SectionDivider
import com.carcontrol.app.ui.screens.sec_component.Step1WifiInput
import com.carcontrol.app.ui.screens.sec_component.Step2ServerInput

@Composable
fun DevicePairingWizardContent(
    onDismiss: () -> Unit,
    currentStep: Int,
    mergedPhase: Int,
    ssid: String,
    onSsidChange: (String) -> Unit,
    wifiPassword: String,
    onPasswordChange: (String) -> Unit,
    showWifiPassword: Boolean,
    onToggleWifiPassword: () -> Unit,
    onDetectWifi: () -> Unit,
    onSendWifi: () -> Unit,
    isSendingWifi: Boolean,
    wifiSendError: String?,
    serverHost: String,
    serverPort: String,
    onServerHostChange: (String) -> Unit,
    onServerPortChange: (String) -> Unit,
    onServerBack: () -> Unit,
    onSendServer: () -> Unit,
    isSendingServer: Boolean,
    serverSendError: String?,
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
    totpCode: String,
    onTotpCodeChange: (String) -> Unit,
    totpRetriesLeft: Int,
    lockoutEndTime: Long,
    lockoutSecondsLeft: Int,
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
    mqttResult: String?,
    isConnectingMqtt: Boolean,
    mqttSuccess: Boolean,
    hasSavedMqttCredential: Boolean,
    mqttClientId: String,
    mqttBrokerUrl: String,
    onStartConnect: () -> Unit,
    onRetryConnect: () -> Unit,
    onDismissDialog: () -> Unit,
) {
    DialogCard(onDismiss = onDismiss, modifier = Modifier) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(20.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp)
        ) {
            DialogHeader(title = "配网引导", onDismiss = onDismiss)
            PairingStepIndicator(currentStep = currentStep, totalSteps = 4)
            SectionDivider()

            AnimatedContent(
                targetState = currentStep,
                transitionSpec = {
                    (slideInHorizontally { it } + fadeIn()).togetherWith(
                        slideOutHorizontally { -it } + fadeOut()
                    )
                },
                label = "stepTransition"
            ) { step ->
                when (step) {
                    1 -> Step1WifiInput(
                        ssid = ssid,
                        onSsidChange = onSsidChange,
                        password = wifiPassword,
                        onPasswordChange = onPasswordChange,
                        showPassword = showWifiPassword,
                        onTogglePassword = onToggleWifiPassword,
                        onDetectWifi = onDetectWifi,
                        onNext = onSendWifi,
                        isSending = isSendingWifi,
                        sendError = wifiSendError
                    )
                    2 -> Step2ServerInput(
                        serverHost = serverHost,
                        onServerHostChange = onServerHostChange,
                        serverPort = serverPort,
                        onServerPortChange = onServerPortChange,
                        onBack = onServerBack,
                        onNext = onSendServer,
                        isSending = isSendingServer,
                        sendError = serverSendError
                    )
                    3 -> PairingStep3ConnectionSections(
                        mergedPhase = mergedPhase,
                        loginUsername = loginUsername,
                        onLoginUsernameChange = onLoginUsernameChange,
                        loginPassword = loginPassword,
                        onLoginPasswordChange = onLoginPasswordChange,
                        showLoginPassword = showLoginPassword,
                        onToggleLoginPassword = onToggleLoginPassword,
                        loginError = loginError,
                        isLoggingIn = isLoggingIn,
                        loginSucceeded = loginSucceeded,
                        preLoggedIn = preLoggedIn,
                        totpRetriesLeft = totpRetriesLeft,
                        lockoutEndTime = lockoutEndTime,
                        lockoutSecondsLeft = lockoutSecondsLeft,
                        totpCode = totpCode,
                        onTotpCodeChange = onTotpCodeChange,
                        authTotpError = authTotpError,
                        isSendingAuthTotp = isSendingAuthTotp,
                        authTotpSent = authTotpSent,
                        mqttServerHost = mqttServerHost,
                        onMqttServerHostChange = onMqttServerHostChange,
                        mqttServerPort = mqttServerPort,
                        onMqttServerPortChange = onMqttServerPortChange,
                        mqttServerError = mqttServerError,
                        isSendingMqttServer = isSendingMqttServer,
                        mqttServerSent = mqttServerSent,
                        savedMqttHost = savedMqttHost,
                        savedMqttPort = savedMqttPort,
                        onBackToStep2 = onBackToStep2,
                        onBackToAuthPhase = onBackToAuthPhase,
                        onStartLogin = onStartLogin,
                        onSendAuthTotp = onSendAuthTotp,
                        onEnterMqttPhase = onEnterMqttPhase,
                        onSendMqttServerConfig = onSendMqttServerConfig
                    )
                    4 -> PairingStep4MqttConnectionSection(
                        mqttResult = mqttResult,
                        isConnectingMqtt = isConnectingMqtt,
                        mqttSuccess = mqttSuccess,
                        hasSavedMqttCredential = hasSavedMqttCredential,
                        mqttClientId = mqttClientId,
                        mqttBrokerUrl = mqttBrokerUrl,
                        onStartConnect = onStartConnect,
                        onRetry = onRetryConnect,
                        onDismiss = onDismissDialog
                    )
                }
            }
        }
    }
}
