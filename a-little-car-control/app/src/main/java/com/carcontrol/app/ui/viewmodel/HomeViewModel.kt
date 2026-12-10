package com.carcontrol.app.ui.viewmodel

import android.annotation.SuppressLint
import android.content.Context
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.carcontrol.app.domain.usecase.BleScanUseCase
import com.carcontrol.app.domain.usecase.GetDevicesUseCase
import com.carcontrol.app.willdo.ble.BleCommandSender
import com.carcontrol.app.willdo.ble.BleManager
import com.carcontrol.app.willdo.data.local.SecureStorage
import com.carcontrol.app.willdo.data.local.ServerUrlProvider
import com.carcontrol.app.willdo.data.model.BleConnectionState
import com.carcontrol.app.willdo.data.model.CarDevice
import com.carcontrol.app.willdo.data.model.ReconnectionState
import com.carcontrol.app.willdo.data.model.ReconnectionStep
import com.carcontrol.app.willdo.data.model.ScanDeviceInfo
import com.carcontrol.app.willdo.data.repository.AuthRepository
import com.carcontrol.app.willdo.domain.DualChannelController
import com.carcontrol.app.willdo.mqtt.MqttManager
import dagger.hilt.android.lifecycle.HiltViewModel
import dagger.hilt.android.qualifiers.ApplicationContext
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import timber.log.Timber
import java.util.concurrent.TimeUnit
import javax.inject.Inject

@HiltViewModel
class HomeViewModel @Inject constructor(
    private val getDevicesUseCase: GetDevicesUseCase,
    private val bleScanUseCase: BleScanUseCase,
    private val bleManager: BleManager,
    private val bleCommandSender: BleCommandSender,
    private val authRepository: AuthRepository,
    private val mqttManager: MqttManager,
    private val secureStorage: SecureStorage,
    private val serverUrlProvider: ServerUrlProvider,
    private val channelController: DualChannelController,
    @param:ApplicationContext private val context: Context
) : ViewModel() {
    private val deviceCoordinator = HomeDeviceCoordinator(
        secureStorage = secureStorage,
        authRepository = authRepository,
        bleCommandSender = bleCommandSender,
        serverUrlProvider = serverUrlProvider,
        context = context,
        onDevicesChanged = { refreshDevices() }
    )
    private val mqttCoordinator = HomeMqttCoordinator(
        secureStorage = secureStorage,
        authRepository = authRepository,
        mqttManager = mqttManager,
        bleManager = bleManager,
        bleCommandSender = bleCommandSender,
        context = context,
        getSavedMqttHost = { savedMqttHost },
        getSavedMqttPort = { savedMqttPort },
        onDevicesChanged = { refreshDevices() }
    )

    val savedUsername: String get() = deviceCoordinator.savedUsername
    val savedPassword: String get() = deviceCoordinator.savedPassword
    val isLoggedIn: Boolean get() = deviceCoordinator.isLoggedIn
    val savedTotpSecret: String get() = deviceCoordinator.savedTotpSecret
    val savedServerHost: String get() = deviceCoordinator.savedServerHost
    val savedServerPort: Int get() = deviceCoordinator.savedServerPort
    val savedMqttHost: String get() = deviceCoordinator.savedMqttHost
    val savedMqttPort: Int get() = deviceCoordinator.savedMqttPort

    private val _devices = MutableStateFlow(getDevicesUseCase())
    val devices: StateFlow<List<CarDevice>> = _devices.asStateFlow()

    val deviceNames: StateFlow<List<String>> = devices
        .map { list -> list.map { device -> device.alias.ifBlank { device.bleMac } } }
        .stateIn(viewModelScope, SharingStarted.Eagerly, emptyList())

    /** 获取设备显示名称（优先别名，回退到 MAC） */
    fun getDeviceDisplayName(mac: String): String =
        _devices.value.find { it.bleMac == mac }?.alias?.ifBlank { mac } ?: mac

    val isScanning = bleScanUseCase.isScanning
    val scanResults = bleScanUseCase.scanResults
    val bleConnectionState: StateFlow<BleConnectionState> = bleManager.connectionState

    private val _connectingAddress = MutableStateFlow<String?>(null)
    val connectingAddress: StateFlow<String?> = _connectingAddress.asStateFlow()

    private val _connectedAddress = MutableStateFlow<String?>(null)
    val connectedAddress: StateFlow<String?> = _connectedAddress.asStateFlow()

    private val _reconnectionState = MutableStateFlow(ReconnectionState())
    val reconnectionState: StateFlow<ReconnectionState> = _reconnectionState.asStateFlow()

    /** 更新重连进度状态 */
    fun updateReconnectionStep(step: ReconnectionStep, error: String? = null) {
        _reconnectionState.value = ReconnectionState(
            isActive = step != ReconnectionStep.COMPLETED && step != ReconnectionStep.FAILED,
            currentStep = step,
            errorMessage = error
        )
    }

    /** 重置重连状态 */
    fun resetReconnectionState() {
        _reconnectionState.value = ReconnectionState()
    }

    init {
        viewModelScope.launch {
            bleManager.connectionState.collect { state ->
                when (state) {
                    BleConnectionState.DISCONNECTED -> {
                        if (_connectedAddress.value != null || _connectingAddress.value != null) {
                            Timber.d("BLE state -> DISCONNECTED, clearing local address state")
                            _connectedAddress.value = null
                            _connectingAddress.value = null
                        }
                    }

                    BleConnectionState.CONNECTED -> {
                        if (_connectedAddress.value == null && _connectingAddress.value != null) {
                            _connectedAddress.value = _connectingAddress.value
                            _connectingAddress.value = null
                        }
                    }

                    else -> Unit
                }
            }
        }
    }

    @SuppressLint("MissingPermission")
    fun buildScanDeviceInfos(): List<ScanDeviceInfo> {
        return scanResults.value.mapNotNull { result ->
            try {
                val device = result.device ?: return@mapNotNull null
                val address = device.address
                val connState = when {
                    address == _connectedAddress.value -> BleConnectionState.CONNECTED
                    address == _connectingAddress.value -> BleConnectionState.CONNECTING
                    else -> BleConnectionState.DISCONNECTED
                }
                ScanDeviceInfo(
                    name = device.name?.takeIf { it.isNotBlank() } ?: "未知设备",
                    address = address,
                    connectionState = connState
                )
            } catch (_: Exception) {
                null
            }
        }
    }

    /**
     * BLE 连接（用于重连流程），会激活 ReconnectionStatusDialog 显示连接进度。
     * 首次配网/蓝牙搜索弹窗场景请使用 connectForPairing()。
     */
    fun connectToDevice(address: String) {
        if (_connectingAddress.value == address || _connectedAddress.value == address) return
        // 如果正在连接其他设备，先清理旧目标状态
        if (_connectingAddress.value != null) {
            Timber.d("connectToDevice: abandoning previous connect attempt to %s", _connectingAddress.value)
            _connectingAddress.value = null
        }
        _connectingAddress.value = address
        _reconnectionState.value = ReconnectionState(
            isActive = true,
            currentStep = ReconnectionStep.BLE_CONNECTING
        )
        viewModelScope.launch {
            bleManager.connect(address).fold(
                onSuccess = {
                    _connectedAddress.value = address
                    _connectingAddress.value = null
                    _reconnectionState.value = ReconnectionState(
                        isActive = true,
                        currentStep = ReconnectionStep.BLE_CONNECTED
                    )
                },
                onFailure = {
                    _connectingAddress.value = null
                    _reconnectionState.value = ReconnectionState(
                        isActive = false,
                        currentStep = ReconnectionStep.FAILED,
                        errorMessage = "BLE 连接失败"
                    )
                }
            )
        }
    }

    /**
     * 仅 BLE 连接（用于首次配网/搜索弹窗等非重连场景），
     * 不触发 ReconnectionStatusDialog，避免与配网向导/搜索弹窗叠加显示两个窗口。
     */
    fun connectForPairing(address: String) {
        if (_connectingAddress.value == address || _connectedAddress.value == address) return
        // 如果正在连接其他设备，先清理旧目标状态
        if (_connectingAddress.value != null) {
            Timber.d("connectForPairing: abandoning previous connect attempt to %s", _connectingAddress.value)
            _connectingAddress.value = null
        }
        _connectingAddress.value = address
        viewModelScope.launch {
            bleManager.connect(address).fold(
                onSuccess = {
                    _connectedAddress.value = address
                    _connectingAddress.value = null
                },
                onFailure = { throwable ->
                    _connectingAddress.value = null
                    Timber.w("connectForPairing: BLE connect failed for %s: %s", address, throwable.message)
                }
            )
        }
    }

    fun disconnectDevice() {
        bleManager.disconnect()
        _connectedAddress.value = null
        _connectingAddress.value = null
        // 断开连接时必须重置重连状态，防止残留 isActive=true 导致后续流程显示错误对话框
        _reconnectionState.value = ReconnectionState()
    }

    /**
     * 检查服务器是否可达。
     * 使用轻量级 HTTP GET 请求验证服务器连接性，超时 5 秒。
     * 用于配网流程中提前发现服务器不可用，避免卡在 MQTT 连接步骤。
     *
     * @return true 服务器可达，false 服务器不可达（超时/网络错误）
     */
    suspend fun checkServerReachable(): Boolean = withContext(Dispatchers.IO) {
        try {
            val url = serverUrlProvider.get()
            if (url.isBlank() || url == "http://localhost/") {
                Timber.w("checkServerReachable: invalid url=%s", url)
                return@withContext false
            }
            Timber.d("checkServerReachable: probing %s", url)
            val client = okhttp3.OkHttpClient.Builder()
                .connectTimeout(5, TimeUnit.SECONDS)
                .readTimeout(5, TimeUnit.SECONDS)
                .followRedirects(false)
                .build()
            val request = okhttp3.Request.Builder()
                .url(url)
                .head()
                .build()
            client.newCall(request).execute().use { response ->
                // 任何响应（包括 4xx/5xx）都说明服务器可达
                val reachable = true
                Timber.d("checkServerReachable: %s -> HTTP %d", url, response.code)
                return@withContext reachable
            }
        } catch (e: java.net.ConnectException) {
            Timber.w("checkServerReachable: connection refused for %s", serverUrlProvider.get())
            return@withContext false
        } catch (e: java.net.SocketTimeoutException) {
            Timber.w("checkServerReachable: timeout for %s", serverUrlProvider.get())
            return@withContext false
        } catch (e: java.net.UnknownHostException) {
            Timber.w("checkServerReachable: unknown host for %s", serverUrlProvider.get())
            return@withContext false
        } catch (e: Exception) {
            Timber.w(e, "checkServerReachable: failed for %s", serverUrlProvider.get())
            return@withContext false
        }
    }

    suspend fun login(username: String, password: String): Result<Unit> =
        deviceCoordinator.login(username, password)

    suspend fun provisionDevice(ssid: String, password: String): Result<Unit> =
        deviceCoordinator.provisionDevice(ssid, password)

    suspend fun sendServerUrl(host: String, port: String): Result<Unit> =
        deviceCoordinator.sendServerUrl(host, port)

    suspend fun sendAuthTotp(account: String, totp: String): Result<Unit> =
        deviceCoordinator.sendAuthTotp(account, totp)

    suspend fun sendMqttServer(host: String, port: String): Result<Unit> =
        deviceCoordinator.sendMqttServer(host, port)

    suspend fun connectMqtt(bleMac: String = ""): Result<String> =
        mqttCoordinator.connectMqtt(bleMac)

    fun saveDeviceAfterProvision(bleMac: String, name: String, ssid: String, password: String) {
        deviceCoordinator.saveDeviceAfterProvision(bleMac, name, ssid, password)
    }

    fun getDeviceWifiCredential(bleMac: String): Pair<String, String>? {
        return deviceCoordinator.getDeviceWifiCredential(bleMac)
    }

    fun startReconnection(bleMac: String) {
        // ponytail: 登出后不允许任何重连，避免 BLE 意外重连触发完整重连序列
        if (!authRepository.isLoggedIn) {
            Timber.d("startReconnection: not logged in, skipping reconnection for %s", bleMac)
            return
        }
        Timber.d("startReconnection: mac=%s", bleMac)
        // 更新当前设备 MAC，确保后续 ControlViewModel/HealthMonitor 用正确地址查询设备状态
        secureStorage.saveCurrentDeviceMac(bleMac)
        viewModelScope.launch {
            // forceFullReconnection=true 确保走完整序列（cTW7 + MQTT 配置 + MQTT 连接）
            mqttCoordinator.reconnectDevice(
                bleMac = bleMac,
                getDeviceWifiCredential = ::getDeviceWifiCredential,
                forceFullReconnection = true,
                onStep = { step, error ->
                    updateReconnectionStep(step, error)
                    // 重连完成后才解除阻止，允许后续自动重连
                    if (step == ReconnectionStep.COMPLETED || step == ReconnectionStep.FAILED) {
                        channelController.unblockMqttAutoReconnect()
                    }
                },
                overallTimeoutMs = 60_000
            )
        }
    }

    /** 阻止 MQTT 自动重连（当用户从设备列表单击"已连接"设备时调用） */
    fun blockMqttAutoReconnect() {
        channelController.blockMqttAutoReconnect()
    }

    fun hasSavedMqttCredential(bleMac: String): Boolean =
        deviceCoordinator.hasSavedMqttCredential(bleMac)

    suspend fun clearDeviceForRepair(bleMac: String): Result<Unit> {
        // 1. 断开 MQTT（断开前先发送 logout 通知服务端）
        mqttManager.publishLogout()
        mqttManager.disconnect()
        channelController.blockMqttAutoReconnect()

        // 2. 根据 BLE 连接状态走不同分支：已连接→服务端解绑+BLE终止指令；未连接→仅服务端解绑
        val isBleConnected = bleManager.isReady()
        return deviceCoordinator.clearDeviceForRepair(bleMac, isBleConnected)
    }

    fun refreshDevices() {
        _devices.value = getDevicesUseCase()
    }

    fun startScan() {
        bleScanUseCase.startScan()
    }

    fun stopScan() {
        bleScanUseCase.stopScan()
    }
}
