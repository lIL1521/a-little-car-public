package com.carcontrol.app.willdo.ble

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.le.BluetoothLeScanner
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.os.Build
import com.carcontrol.app.willdo.data.model.BleConnectionState
import com.carcontrol.app.willdo.data.model.BleProtocol
import dagger.hilt.android.qualifiers.ApplicationContext
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.suspendCancellableCoroutine
import timber.log.Timber
import java.util.UUID
import java.util.concurrent.ConcurrentLinkedQueue
import javax.inject.Inject
import javax.inject.Singleton
import kotlin.coroutines.resume
import kotlin.coroutines.resumeWithException

@Singleton
class BleManager @Inject constructor(
    @param:ApplicationContext private val context: Context
) {
    private val bluetoothManager by lazy {
        context.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager
    }
    private val bluetoothAdapter: BluetoothAdapter? by lazy {
        bluetoothManager.adapter
    }
    private val scanner: BluetoothLeScanner? by lazy {
        bluetoothAdapter?.bluetoothLeScanner
    }

    private var gatt: BluetoothGatt? = null
    private var writeCharacteristic: BluetoothGattCharacteristic? = null
    private var notifyCharacteristic: BluetoothGattCharacteristic? = null

    private var seqCounter: Byte = 0
    private val pendingResponses = ConcurrentLinkedQueue<(ByteArray) -> Unit>()
    /** 缓冲区：当 awaitNextResponse 尚未注册时收到的通知暂存于此 */
    private val pendingNotificationBuffer = ConcurrentLinkedQueue<ByteArray>()
    private var mtuReady: Boolean = false
    private var negotiatedMtu: Int = 23

    private val _connectionState = MutableStateFlow(BleConnectionState.DISCONNECTED)
    val connectionState: StateFlow<BleConnectionState> = _connectionState.asStateFlow()

    private val _scanResults = MutableStateFlow<List<ScanResult>>(emptyList())
    val scanResults: StateFlow<List<ScanResult>> = _scanResults.asStateFlow()

    private val _isScanning = MutableStateFlow(false)
    val isScanning: StateFlow<Boolean> = _isScanning.asStateFlow()

    // ── 扫描 ──────────────────────────────────────────

    /**
     * 检查蓝牙是否可用（适配器存在且已启用）
     */
    fun isBluetoothEnabled(): Boolean {
        return (try {
            bluetoothAdapter?.isEnabled
        } catch (_: Exception) { null }) == true
    }

    /**
     * 检查是否具有 BLE 扫描所需的全部权限
     */
    fun hasRequiredPermissions(): Boolean {
        return try {
            // minSdk=32，BLUETOOTH_SCAN 权限自 API 31 起可用，无需版本分支
            val hasScan = context.checkSelfPermission(android.Manifest.permission.BLUETOOTH_SCAN) ==
                    android.content.pm.PackageManager.PERMISSION_GRANTED
            val hasLocation = context.checkSelfPermission(android.Manifest.permission.ACCESS_FINE_LOCATION) ==
                    android.content.pm.PackageManager.PERMISSION_GRANTED
            hasScan && hasLocation
        } catch (_: Exception) {
            false
        }
    }

    @SuppressLint("MissingPermission")
    fun startScan() {
        if (_isScanning.value) return

        // 扫描前检测当前连接是否真实有效（避免 ESP32 已断开但状态仍为 CONNECTED）
        if (_connectionState.value == BleConnectionState.CONNECTED) {
            Timber.d("startScan: verifying existing connection...")
            checkConnectionAlive()
        }

        // 在 try-catch 外安全获取蓝牙适配器
        val adapter: BluetoothAdapter
        val bleScanner: BluetoothLeScanner
        try {
            adapter = bluetoothAdapter ?: run {
                Timber.e("BLE not supported on this device")
                _connectionState.value = BleConnectionState.DISCONNECTED
                return
            }
            bleScanner = scanner ?: run {
                Timber.e("BluetoothLeScanner is null")
                return
            }
        } catch (e: Exception) {
            Timber.e(e, "Failed to get Bluetooth adapter/scanner")
            _connectionState.value = BleConnectionState.DISCONNECTED
            return
        }

        if (!adapter.isEnabled) {
            Timber.w("Bluetooth is not enabled, cannot scan")
            _connectionState.value = BleConnectionState.DISCONNECTED
            return
        }

        val filters = null // 不过滤 service UUID，显示所有 BLE 设备
        val settings = ScanSettings.Builder()
            .setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY)
            .build()

        _scanResults.value = emptyList()
        _isScanning.value = true
        try {
            bleScanner.startScan(filters, settings, scanCallback)
            scheduleScanTimeout()
            Timber.d("BLE scan started (no filter)")
        } catch (e: SecurityException) {
            Timber.e(e, "BLE scan failed due to missing permission")
            _isScanning.value = false
        } catch (e: IllegalStateException) {
            Timber.e(e, "BLE scan failed (IllegalStateException)")
            _isScanning.value = false
        } catch (e: Exception) {
            Timber.e(e, "BLE scan failed unexpectedly")
            _isScanning.value = false
        }
    }

    @SuppressLint("MissingPermission")
    fun stopScan() {
        if (!_isScanning.value) return
        clearScanTimeout()
        // 确保在主线程调用 stopScan（某些设备在后台线程调用会崩溃）
        val mainHandler = android.os.Handler(android.os.Looper.getMainLooper())
        mainHandler.post {
            try {
                scanner?.stopScan(scanCallback)
            } catch (e: Exception) {
                Timber.e(e, "Failed to stop BLE scan")
            }
        }
        _isScanning.value = false
        Timber.d("BLE scan stopped")
    }

    // ── 扫描超时（15 秒） ─────────────────
    private var scanTimeoutJob: kotlinx.coroutines.Job? = null

    private fun scheduleScanTimeout() {
        clearScanTimeout()
        scanTimeoutJob = kotlinx.coroutines.CoroutineScope(kotlinx.coroutines.Dispatchers.Main).launch {
            kotlinx.coroutines.delay(15_000L) // 15 秒超时
            if (_isScanning.value) {
                Timber.d("BLE scan timeout, stopping")
                stopScan()
            }
        }
    }

    private fun clearScanTimeout() {
        scanTimeoutJob?.cancel()
        scanTimeoutJob = null
    }

    private val scanCallback = object : ScanCallback() {
        @SuppressLint("MissingPermission")
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            val current = _scanResults.value.toMutableList()
            val idx = current.indexOfFirst { it.device.address == result.device.address }
            if (idx >= 0) current[idx] = result else current.add(result)
            _scanResults.value = current
        }

        override fun onScanFailed(errorCode: Int) {
            Timber.e("BLE scan failed: $errorCode")
            _isScanning.value = false
        }
    }

    // ── 连接 ──────────────────────────────────────────

    @SuppressLint("MissingPermission")
    suspend fun connect(deviceAddress: String): Result<Unit> {
        return suspendCancellableCoroutine { continuation ->
            val device = bluetoothAdapter?.getRemoteDevice(deviceAddress) ?: run {
                continuation.resume(Result.failure(Exception("无法获取设备")))
                return@suspendCancellableCoroutine
            }

            _connectionState.value = BleConnectionState.CONNECTING
            gatt = device.connectGatt(context, false, object : BluetoothGattCallback() {
                override fun onConnectionStateChange(gatt: BluetoothGatt, status: Int, newState: Int) {
                    when (newState) {
                        BluetoothProfile.STATE_CONNECTED -> {
                            Timber.i("BLE connected to $deviceAddress")
                            _connectionState.value = BleConnectionState.CONNECTED
                            gatt.discoverServices()
                        }
                        BluetoothProfile.STATE_DISCONNECTED -> {
                            Timber.w("BLE disconnected from $deviceAddress (status=$status)")
                            _connectionState.value = BleConnectionState.DISCONNECTED
                            if (continuation.isActive) {
                                continuation.resume(Result.failure(Exception("BLE 连接断开")))
                            }
                        }
                    }
                }

                override fun onServicesDiscovered(gatt: BluetoothGatt, status: Int) {
                    if (status == BluetoothGatt.GATT_SUCCESS) {
                        val targetWriteUuid = UUID.fromString(BleProtocol.WRITE_CHAR_UUID)
                        val targetNotifyUuid = UUID.fromString(BleProtocol.NOTIFY_CHAR_UUID)

                        // 打印所有服务/特征（便于诊断）
                        Timber.d("=== BLE Services (%d) ===", gatt.services.size)
                        for (svc in gatt.services) {
                            Timber.d("Service: ${svc.uuid}  chars=%d", svc.characteristics.size)
                            for (char in svc.characteristics) {
                                val props = char.properties
                                Timber.d("  Char: ${char.uuid}  props=0x%02x (write=%s writeNoRsp=%s notify=%s)",
                                    props,
                                    (props and BluetoothGattCharacteristic.PROPERTY_WRITE) != 0,
                                    (props and BluetoothGattCharacteristic.PROPERTY_WRITE_NO_RESPONSE) != 0,
                                    (props and BluetoothGattCharacteristic.PROPERTY_NOTIFY) != 0)
                            }
                        }

                        // ① 优先按目标 UUID 精确匹配
                        for (svc in gatt.services) {
                            val wChar = svc.getCharacteristic(targetWriteUuid)
                            if (wChar != null) writeCharacteristic = wChar
                            val nChar = svc.getCharacteristic(targetNotifyUuid)
                            if (nChar != null) notifyCharacteristic = nChar
                            if (writeCharacteristic != null && notifyCharacteristic != null) break
                        }

                        // ② 未找到则降级：优先选自定义服务中的可写特征（UUID 不含 0000-）
                        if (writeCharacteristic == null) {
                            // 先搜自定义服务（UUID 不以 0000 开头）
                            for (svc in gatt.services) {
                                if (svc.uuid.toString().startsWith("0000")) continue
                                for (char in svc.characteristics) {
                                    if ((char.properties and (BluetoothGattCharacteristic.PROPERTY_WRITE or
                                            BluetoothGattCharacteristic.PROPERTY_WRITE_NO_RESPONSE)) != 0) {
                                        writeCharacteristic = char
                                        Timber.d("Fallback writable char (custom): ${char.uuid}")
                                        break
                                    }
                                }
                                if (writeCharacteristic != null) break
                            }
                            // 仍未找到，回退到任意可写特征
                            if (writeCharacteristic == null) {
                                for (svc in gatt.services) {
                                    for (char in svc.characteristics) {
                                        if ((char.properties and (BluetoothGattCharacteristic.PROPERTY_WRITE or
                                                BluetoothGattCharacteristic.PROPERTY_WRITE_NO_RESPONSE)) != 0) {
                                            writeCharacteristic = char
                                            Timber.d("Fallback writable char (any): ${char.uuid}")
                                            break
                                        }
                                    }
                                    if (writeCharacteristic != null) break
                                }
                            }
                        }
                        if (notifyCharacteristic == null) {
                            // 同样优先自定义服务
                            for (svc in gatt.services) {
                                if (svc.uuid.toString().startsWith("0000")) continue
                                for (char in svc.characteristics) {
                                    if ((char.properties and (BluetoothGattCharacteristic.PROPERTY_NOTIFY or
                                            BluetoothGattCharacteristic.PROPERTY_INDICATE)) != 0) {
                                        notifyCharacteristic = char
                                        Timber.d("Fallback notify char (custom): ${char.uuid}")
                                        break
                                    }
                                }
                                if (notifyCharacteristic != null) break
                            }
                            if (notifyCharacteristic == null) {
                                for (svc in gatt.services) {
                                    for (char in svc.characteristics) {
                                        if ((char.properties and (BluetoothGattCharacteristic.PROPERTY_NOTIFY or
                                                BluetoothGattCharacteristic.PROPERTY_INDICATE)) != 0) {
                                            notifyCharacteristic = char
                                            Timber.d("Fallback notify char (any): ${char.uuid}")
                                            break
                                        }
                                    }
                                    if (notifyCharacteristic != null) break
                                }
                            }
                        }

                        if (writeCharacteristic != null) {
                            Timber.i("BLE services discovered, write char=%s", writeCharacteristic?.uuid)
                            if (notifyCharacteristic != null) enableNotification(gatt)
                            gatt.requestMtu(517)
                        } else {
                            Timber.e("BLE no writable characteristic found")
                            _connectionState.value = BleConnectionState.DISCONNECTED
                            gatt.disconnect()
                            gatt.close()
                            this@BleManager.gatt = null
                            if (continuation.isActive) {
                                continuation.resume(Result.failure(Exception("设备没有可写的 BLE 特征")))
                            }
                        }
                    }
                }

                override fun onMtuChanged(gatt: BluetoothGatt, mtu: Int, status: Int) {
                    Timber.i("BLE MTU changed: $mtu (status=$status)")
                    if (status == BluetoothGatt.GATT_SUCCESS) {
                        negotiatedMtu = mtu
                    }
                    mtuReady = true
                    if (continuation.isActive) {
                        continuation.resume(Result.success(Unit))
                    }
                }

                override fun onCharacteristicChanged(
                    gatt: BluetoothGatt,
                    characteristic: BluetoothGattCharacteristic,
                    value: ByteArray
                ) {
                    handleNotification(value)
                }

                // API 33+ 已通过上面的新回调获取 value，此处保留空实现以防旧平台调用
                @Suppress("DEPRECATION")
                override fun onCharacteristicChanged(
                    gatt: BluetoothGatt,
                    characteristic: BluetoothGattCharacteristic
                ) {
                    // 由新回调处理
                }

                override fun onCharacteristicWrite(
                    gatt: BluetoothGatt?,
                    characteristic: BluetoothGattCharacteristic?,
                    status: Int
                ) {
                    if (status != BluetoothGatt.GATT_SUCCESS) {
                        Timber.w("BLE write failed: status=$status")
                    }
                }
            })

            continuation.invokeOnCancellation {
                gatt?.disconnect()
                gatt?.close()
            }
        }
    }

    @SuppressLint("MissingPermission")
    private fun enableNotification(gatt: BluetoothGatt) {
        notifyCharacteristic?.let { char ->
            gatt.setCharacteristicNotification(char, true)
            // Write descriptor to enable notification
            val descriptor = char.getDescriptor(
                UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
            )
            descriptor?.let { desc ->
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                    gatt.writeDescriptor(desc, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)
                } else {
                    desc.value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
                    gatt.writeDescriptor(desc)
                }
            }
        }
    }

    private fun handleNotification(data: ByteArray) {
        // 先尝试分发给正在等待的响应处理器
        val callback = pendingResponses.poll()
        if (callback != null) {
            callback.invoke(data)
            return
        }

        // 没有等待中的处理器 → 暂存到缓冲区，等 awaitNextResponse 来取
        val rawText = try { String(data, Charsets.UTF_8) } catch (_: Exception) { null }
        if (rawText != null && rawText.startsWith("cTW-received")) {
            Timber.i("BLE: buffered raw confirmation: %s", rawText)
            pendingNotificationBuffer.add(data)
        } else if (BleProtocol.validateChecksum(data)) {
            Timber.d("BLE: buffered valid frame, len=%d", data.size)
            pendingNotificationBuffer.add(data)
        } else {
            Timber.w("BLE notification unknown raw: %s", rawText ?: "(binary)")
        }
    }

    // ── 发送指令 ──────────────────────────────────────

    @SuppressLint("MissingPermission")
    fun sendCommand(type: Byte, payload: ByteArray = byteArrayOf()): Boolean {
        val seq = nextSeq()
        val frame = BleProtocol.buildFrame(type, seq, payload)
        // 利用 sendRawPayload 的分片逻辑（大帧自动切割）
        return sendRawPayload(frame)
    }

    /**
     * 发送控制指令
     */
    fun sendControl(speed: Int, turn: Int): Boolean {
        val payload = BleProtocol.buildControlPayload(speed, turn)
        return sendCommand(BleProtocol.CMD_CONTROL, payload)
    }

    /**
     * 发送服务器地址（裸 JSON 写入）
     */
    fun sendServerUrl(host: String, port: Int): Boolean {
        val payload = BleProtocol.buildServerUrlPayload(host, port)
        Timber.d("sendServerUrl start: host=%s port=%d payloadLen=%d", host, port, payload.size)
        val result = sendRawPayload(payload)
        Timber.d("sendServerUrl: uuid=%s payload=%s -> %s",
            writeCharacteristic?.uuid, String(payload, Charsets.UTF_8), result)
        return result
    }

    /**
     * writeCharacteristic 兼容封装：API 33+ 使用新签名（带 writeType），API 32 使用旧签名
     * @return GATT 状态码
     */
    @SuppressLint("MissingPermission")
    private fun writeCharacteristicCompat(
        gatt: BluetoothGatt,
        char: BluetoothGattCharacteristic,
        payload: ByteArray,
        writeType: Int = BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
    ): Int {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            // API 33+ 新签名：返回 GATT 状态码
            return gatt.writeCharacteristic(char, payload, writeType)
        }
        // API 32 旧签名：返回 Boolean，统一转成 GATT 状态码
        char.value = payload
        char.writeType = writeType
        return if (gatt.writeCharacteristic(char)) BluetoothGatt.GATT_SUCCESS else BluetoothGatt.GATT_FAILURE
    }

    /**
     * 直接写入裸数据到 BLE 特征（无 frame 包装）
     * 根据特征属性自动选择 WRITE_TYPE_NO_RESPONSE 或 WRITE_TYPE_DEFAULT
     */
    @SuppressLint("MissingPermission")
    fun sendRawPayload(payload: ByteArray): Boolean {
        val char = writeCharacteristic ?: return false
        val gattLocal = gatt ?: return false
        val maxPayload = negotiatedMtu - 3
        if (maxPayload <= 0) {
            Timber.w("sendRawPayload: invalid maxPayload=$maxPayload (mtu=$negotiatedMtu)")
            return false
        }
        Timber.d("sendRawPayload: payload=%d maxPayload=%d mtu=%d char=%s",
            payload.size, maxPayload, negotiatedMtu, char.uuid)

        // 强制使用 WRITE_TYPE_DEFAULT（带确认的可靠写入）
        if (payload.size <= maxPayload) {
            val status = writeCharacteristicCompat(gattLocal, char, payload)
            if (status == BluetoothGatt.GATT_SUCCESS) {
                Timber.d("sendRawPayload: wrote ${payload.size} bytes (type=DEFAULT)")
            } else {
                Timber.w("sendRawPayload: failed status=$status")
            }
            return status == BluetoothGatt.GATT_SUCCESS
        }

        var offset = 0
        while (offset < payload.size) {
            val end = (offset + maxPayload).coerceAtMost(payload.size)
            val chunk = payload.copyOfRange(offset, end)
            val status = writeCharacteristicCompat(gattLocal, char, chunk)
            if (status != BluetoothGatt.GATT_SUCCESS) {
                Timber.w("sendRawPayload: chunk failed status=$status offset=$offset size=${chunk.size}")
                return false
            }
            offset = end
        }
        Timber.d("sendRawPayload: wrote ${payload.size} bytes in chunks (maxPayload=$maxPayload)")
        return true
    }

    /**
     * 配网（裸 JSON 写入，ESP32 固件接受 cTW4- 前缀 JSON）
     */
    fun sendWifiConfig(ssid: String, password: String): Boolean {
        val payload = BleProtocol.buildWifiPayload(ssid, password)
        Timber.d("sendWifiConfig start: ssidLen=%d pwdLen=%d payloadLen=%d", ssid.length, password.length, payload.size)
        val result = sendRawPayload(payload)
        Timber.d("sendWifiConfig: uuid=%s payload=%s -> %s",
            writeCharacteristic?.uuid, String(payload, Charsets.UTF_8), result)
        return result
    }

    /**
     * 配对（裸数据写入）
     */
    fun sendPair(username: String, otp: String): Boolean {
        val payload = BleProtocol.buildPairPayload(username, otp)
        return sendRawPayload(payload)
    }

    /**
     * 发送 cTW5 认证+TOTP（JSON 格式，等待 cTW-received）
     */
    fun sendAuthTotp(account: String, totp: String): Boolean {
        val payload = BleProtocol.buildAuthTotpPayload(account, totp)
        Timber.d("sendAuthTotp: account=%s payload=%s", account, String(payload, Charsets.UTF_8))
        return sendRawPayload(payload)
    }

    /**
     * 发送 MQTT 服务器配置（JSON 格式，等待 cTW-received）
     */
    fun sendMqttServer(host: String, port: Int): Boolean {
        val payload = BleProtocol.buildMqttServerPayload(host, port)
        Timber.d("sendMqttServer: host=%s port=%d payload=%s", host, port, String(payload, Charsets.UTF_8))
        return sendRawPayload(payload)
    }

    /**
     * 发送网络重连指令（cTW7），触发 ESP32 使用保存的凭证连接 WiFi 并恢复 MQTT
     */
    fun sendNetworkReconnect(ssid: String, password: String): Boolean {
        val payload = BleProtocol.buildNetworkReconnectPayload(ssid, password)
        Timber.d("sendNetworkReconnect: ssidLen=%d pwdLen=%d payload=%s",
            ssid.length, password.length, String(payload, Charsets.UTF_8))
        return sendRawPayload(payload)
    }

    /**
     * 通道切换通知
     */
    fun sendChannelSwitch(isBle: Boolean): Boolean {
        return sendCommand(BleProtocol.CMD_CHANNEL_SWITCH, byteArrayOf(if (isBle) 1 else 0))
    }

    /**
     * 发送心跳
     */
    fun sendHeartbeat(): Boolean {
        return sendCommand(BleProtocol.CMD_HEARTBEAT)
    }

    /**
     * 等待下一条 BLE 通知响应
     * 优先检查缓冲区（避免通知在回调注册前到达而丢失），
     * 若无缓冲数据则挂起等待新通知，超时返回 TimeoutException
     * @param timeoutMs 超时毫秒
     * @return 响应数据帧
     */
    suspend fun awaitNextResponse(timeoutMs: Long = 30_000): ByteArray = suspendCancellableCoroutine { cont ->
        // ponytail: 先注册回调再查缓冲区，消除 TOCTOU 竞态
        var bleWatchJob: Job? = null
        var timeoutJob: Job? = null

        // ① 注册回调 → 通知到达时立即唤醒
        pendingResponses.add { data ->
            bleWatchJob?.cancel()
            timeoutJob?.cancel()
            if (cont.isActive) cont.resume(data)
        }

        // ② 再查缓冲区：通知可能在注册回调前已到达
        val buffered = pendingNotificationBuffer.poll()
        if (buffered != null) {
            Timber.d("awaitNextResponse: consumed buffered notification, len=%d", buffered.size)
            pendingResponses.remove { true }
            if (cont.isActive) cont.resume(buffered)
            return@suspendCancellableCoroutine
        }

        // ③ 监听 BLE 断开：BLE 断开时提前取消等待，防止 UI 卡死
        bleWatchJob = kotlinx.coroutines.GlobalScope.launch {
            _connectionState.first { it == BleConnectionState.DISCONNECTED }
            pendingResponses.remove { true }
            timeoutJob?.cancel()
            if (cont.isActive) cont.resumeWithException(
                java.util.concurrent.TimeoutException("BLE 已断开")
            )
        }

        // ④ 设置超时
        timeoutJob = kotlinx.coroutines.GlobalScope.launch {
            delay(timeoutMs)
            bleWatchJob?.cancel()
            pendingResponses.remove { true }
            if (cont.isActive) cont.resumeWithException(java.util.concurrent.TimeoutException("BLE 响应超时"))
        }

        // ⑤ 协程取消时清理两个 watch 任务
        cont.invokeOnCancellation {
            bleWatchJob?.cancel()
            timeoutJob?.cancel()
        }
    }

    // ── 断开 ──────────────────────────────────────────

    @SuppressLint("MissingPermission")
    fun disconnect() {
        gatt?.disconnect()
        gatt?.close()
        gatt = null
        writeCharacteristic = null
        notifyCharacteristic = null
        _connectionState.value = BleConnectionState.DISCONNECTED
        mtuReady = false
        negotiatedMtu = 23
        pendingNotificationBuffer.clear()
        pendingResponses.clear()
        Timber.i("BLE disconnected")
    }

    /**
     * BLE 是否就绪（已连接 + 服务已发现 + MTU 已协商，可发送指令）
     */
    fun isReady(): Boolean {
        return _connectionState.value == BleConnectionState.CONNECTED &&
                writeCharacteristic != null &&
                gatt != null &&
                mtuReady
    }

    /**
     * 验证 BLE 连接是否真实有效：发送心跳空数据包
     * 若发送失败则自动将连接状态置为 DISCONNECTED
     * @return true 连接真实有效，false 连接已失效
     */
    @SuppressLint("MissingPermission")
    fun checkConnectionAlive(): Boolean {
        if (!isReady()) {
            Timber.w("checkConnectionAlive: not ready, marking disconnected")
            _connectionState.value = BleConnectionState.DISCONNECTED
            return false
        }
        val alive = sendHeartbeat()
        if (!alive) {
            Timber.w("checkConnectionAlive: heartbeat failed, connection lost")
            _connectionState.value = BleConnectionState.DISCONNECTED
            // 清理 GATT 资源
            gatt?.disconnect()
            gatt?.close()
            gatt = null
            writeCharacteristic = null
            notifyCharacteristic = null
            mtuReady = false
            negotiatedMtu = 23
        } else {
            Timber.d("checkConnectionAlive: connection is alive")
        }
        return alive
    }

    private fun nextSeq(): Byte {
        seqCounter = ((seqCounter.toInt() + 1) and 0xFF).toByte()
        return seqCounter
    }
}