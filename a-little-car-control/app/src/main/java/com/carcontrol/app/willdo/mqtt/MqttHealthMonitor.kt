package com.carcontrol.app.willdo.mqtt

import com.carcontrol.app.willdo.ble.BleManager
import com.carcontrol.app.willdo.data.local.SecureStorage
import com.carcontrol.app.willdo.data.model.BleConnectionState
import com.carcontrol.app.willdo.data.model.ChannelState
import com.carcontrol.app.willdo.data.model.LoginRequest
import com.carcontrol.app.willdo.data.model.MqttConnectionState
import com.carcontrol.app.willdo.data.remote.ApiService
import com.carcontrol.app.willdo.domain.DualChannelController
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import timber.log.Timber
import java.util.ArrayDeque
import java.util.concurrent.atomic.AtomicLong
import java.util.concurrent.atomic.AtomicReference
import javax.inject.Inject
import javax.inject.Singleton
import kotlin.random.Random
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds

enum class HealthState {
    ONLINE, SUSPECT, OFFLINE
}

private enum class PendingType { COMMAND, PING }

/**
 * MQTT 通道健康监测器
 *
 * ── 双延迟 ──
 * 服务器延迟：通过独立 MQTT Ping（pong/{id} → server echo → ping/{id}）测量。
 * 指令延迟：业务指令/ESP32 Ping 的 总RTT - 服务器延迟均值（ESP32 端单程）；
 *           服务器 echo 路径比指令路径慢时回退为 总RTT/2，避免恒为 0。
 *
 * ── 设备状态判断逻辑 ──
 * 以服务器 API /api/devices/{bleMac}/status 为离线判断权威来源。
 * ONLINE → 5 秒无回执 → SUSPECT → 查服务器 API
 *   │
 *   ├→ offline → OFFLINE + "接收端离线"
 *   ├→ online  → 10 次 ESP32 探测 Ping
 *   │   ├→ 有回环 → ONLINE
 *   │   └→ 无回环 → SUSPECT + "接收端存疑"
 *   └→ API 不可达 → SUSPECT + "服务器错误"
 *
 * SUSPECT/OFFLINE → 收到 ESP32 回执 → ONLINE
 * 每 30 秒定期查询服务器 API 防止状态卡死。
 */
@Singleton
class MqttHealthMonitor @Inject constructor(
    private val mqttManager: MqttManager,
    private val bleManager: BleManager,
    private val channelController: DualChannelController,
    private val api: ApiService,
    private val storage: SecureStorage
) {
    private val _healthState = MutableStateFlow(HealthState.ONLINE)
    val healthState: StateFlow<HealthState> = _healthState.asStateFlow()

    private val _commandLatencyMs = MutableStateFlow<Int?>(null)
    val commandLatencyMs: StateFlow<Int?> = _commandLatencyMs.asStateFlow()

    private val _serverLatencyMs = MutableStateFlow<Int?>(null)
    val serverLatencyMs: StateFlow<Int?> = _serverLatencyMs.asStateFlow()

    private val _suspectHint = MutableStateFlow<String?>(null)
    val suspectHint: StateFlow<String?> = _suspectHint.asStateFlow()

    private val terminalWindow = ArrayDeque<Int>(5)
    private val serverRttWindow = ArrayDeque<Int>(5)

    private val lastActivityTime = AtomicLong(0L)
    private val pendingSendTimestamp = AtomicLong(0L)
    private val pendingType = AtomicReference(PendingType.PING)
    private var seqCounter = 0

    private var serverPingSkipCount = 0
    private var serverPingIntervalMs = 8_000L

    private var suspectJob: Job? = null
    private var pingJob: Job? = null
    private var serverPingJob: Job? = null
    private var fallbackJob: Job? = null
    private var ackTimeoutJob: Job? = null
    private var sampleCheckJob: Job? = null

    private var bleConnected = false
    private var mqttLocalConnected = false
    private var started = false
    private var currentBleMac: String = ""

    /** 连续 API 不可达计数，≥2 次才置「服务器错误」，避免单次瞬时失败误报 */
    private var apiFailStreak = 0

    // ponytail: 防止 pingTimer/fallbackTimer/serverPingTimer 并发导致指令重复
    private val lastPingSentMs = AtomicLong(0L)

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)

    fun start() {
        if (started) return
        started = true
        Timber.i("MqttHealthMonitor: started")

        scope.launch {
            bleManager.connectionState.collect { state ->
                val wasBle = bleConnected
                bleConnected = state == BleConnectionState.CONNECTED
                if (bleConnected && !wasBle) {
                    if (channelController.channelState.value !is ChannelState.MqttOnly) pausePing()
                    _suspectHint.value = null
                } else if (!bleConnected && wasBle && mqttLocalConnected) resumePing()
            }
        }

        scope.launch {
            mqttManager.connectionState.collect { state ->
                mqttLocalConnected = state == MqttConnectionState.CONNECTED
                if (!mqttLocalConnected) {
                    pauseAll()
                    _suspectHint.value = "本地网络断开"
                    _healthState.value = HealthState.OFFLINE
                } else {
                    apiFailStreak = 0
                    _suspectHint.value = null
                    _healthState.value = HealthState.ONLINE
                    resumePing()
                }
            }
        }

        scope.launch {
            channelController.channelState.collect { state ->
                when (state) {
                    is ChannelState.Switching -> {
                        terminalWindow.clear(); serverRttWindow.clear()
                        _commandLatencyMs.value = null; _serverLatencyMs.value = null
                        pendingSendTimestamp.set(0L); pausePing()
                        _suspectHint.value = "通道切换中"
                    }
                    is ChannelState.BleOnly -> {
                        terminalWindow.clear(); serverRttWindow.clear()
                        _commandLatencyMs.value = null; _serverLatencyMs.value = null
                        pendingSendTimestamp.set(0L); pausePing()
                        _suspectHint.value = null
                    }
                    is ChannelState.MqttOnly -> {
                        _suspectHint.value = null; _healthState.value = HealthState.ONLINE; resumePing()
                    }
                    is ChannelState.Offline -> { pausePing(); _suspectHint.value = "通道离线" }
                }
            }
        }

        scope.launch {
            mqttManager.serverPongEvent.collect { rttMs ->
                if (rttMs in 1..60_000) { addServerRttSample(rttMs.toInt()) }
            }
        }

        // PUBACK 仅标记活跃（复用检测，跳过不必要的独立 Ping），不入 serverRttWindow
        //（PUBACK RTT 含 Paho 出站队列排队时间，在 SUSPECT 持续发 QoS 1 时被放大）
        scope.launch {
            mqttManager.pubackRttEvent.collect { rttMs ->
                if (rttMs in 1..60_000) {
                    lastActivityTime.set(System.currentTimeMillis())
                }
            }
        }

        // 监听 MQTT 重连完成事件——每次 connect() 返回后复位 ping 状态
        // 解决主页重连后 healthMonitor 卡在 OFFLINE/不发送 ping 的问题
        scope.launch {
            mqttManager.reconnectEvent.collect {
                Timber.i("MqttHealthMonitor: reconnect event received, resetting to ONLINE")
                apiFailStreak = 0
                _healthState.value = HealthState.ONLINE
                _suspectHint.value = null
                suspectJob?.cancel(); suspectJob = null
                cancelAckTimeout()
                if (mqttLocalConnected) resumePing()
            }
        }

        startPingTimer(); startServerPingTimer(); startFallbackTimer(); startSampleCheckTimer()
        Timber.i("MqttHealthMonitor: fully initialized")
    }

    fun stop() {
        if (!started) return; started = false; pauseAll()
        scope.launch { delay(100.milliseconds); scope.coroutineContext[Job]?.children?.forEach { it.cancel() } }
        Timber.i("MqttHealthMonitor: stopped")
    }

    fun updateBleMac(mac: String) { currentBleMac = mac }

    fun onCommandSent() {
        val now = System.currentTimeMillis()
        seqCounter++; lastActivityTime.set(now)
        // ponytail: CAS 仅在无挂起测量时记录起始时间戳，防止连续指令互相覆盖
        // 导致响应用最新一条指令的时间戳结算 → 总RTT 虚低（~0ms）
        if (pendingSendTimestamp.compareAndSet(0L, now)) {
            pendingType.set(PendingType.COMMAND)
        }
        startAckTimeout()
    }

    fun onEsp32Response() {
        val now = System.currentTimeMillis(); lastActivityTime.set(now)
        val sendTime = pendingSendTimestamp.getAndSet(0L)
        if (sendTime > 0) {
            val totalRtt = (now - sendTime).toInt()
            if (totalRtt in 1..60_000) {
                // 指令延迟 = ESP32 端单程延迟：(总RTT - 服务器延迟)/2
                // 服务器延迟经后端 echo（app→broker→server→broker→app），路径比指令
                // （app→broker→ESP32→broker→app）更长；ESP32 回执很快时差值≤0 会被
                // max(0) 钳成恒 0。此时回退为 总RTT/2 单程估计，保证有回执就有真实延迟。
                val serverAvg = _serverLatencyMs.value ?: 0
                val espLeg = totalRtt - serverAvg
                val oneWay = if (espLeg > 0) espLeg / 2 else totalRtt / 2
                addTerminalLatencySample(oneWay)
            }
        }
        // 无论当前状态如何，有响应就取消挂起的超时计时器，避免 ackTimeout
        // 5 秒后误判为 SUSPECT（尤其是状态已是 ONLINE 时）
        cancelAckTimeout()
        if (_healthState.value != HealthState.ONLINE) {
            Timber.i("MqttHealthMonitor: ESP32 responded, back to ONLINE")
            _healthState.value = HealthState.ONLINE
            suspectJob?.cancel(); suspectJob = null
        }
        // ponytail: ESP32 能回包即证明 服务器↔ESP32 链路正常，无论状态如何都清除
        // 「服务器错误/接收端存疑」类提示，避免熄屏/瞬时网络抖动造成的误提示残留（延迟消失）
        val hint = _suspectHint.value
        if (hint == "服务器错误" || hint == "接收端存疑") {
            _suspectHint.value = null
        }
    }

    private fun startPingTimer() {
        pingJob?.cancel()
        pingJob = scope.launch {
            while (isActive) {
                if (!shouldPing()) { delay(1.seconds); continue }
                delay((6000 + Random.nextLong(0, 2001)).milliseconds)
                if (!shouldPing()) continue; sendPing()
            }
        }
    }

    private fun startFallbackTimer() {
        fallbackJob?.cancel()
        fallbackJob = scope.launch {
            while (isActive) {
                delay(15.seconds)
                if (System.currentTimeMillis() - lastActivityTime.get() >= 15_000 && shouldPing()) sendPing()
            }
        }
    }

    /**
     * 服务器 Ping 自适应定时器。
     *
     * 策略：
     * - 若 2 秒内有业务指令（含 PUBACK），则跳过本次 Ping（复用 PUBACK RTT 为样本）
     * - 连续跳过 3 次后增大间隔（+4s，上限 20s），降低无效探测频率
     * - 空闲时将间隔逐步回退至 8s 基准
     * - 配合 sampleCheckTimer 确保 30 秒内至少 3 个样本
     */
    private fun startServerPingTimer() {
        serverPingJob?.cancel()
        serverPingJob = scope.launch {
            serverPingIntervalMs = 8_000L; serverPingSkipCount = 0
            while (isActive) {
                if (!shouldServerPing()) { delay(1.seconds); continue }
                val idle = System.currentTimeMillis() - lastActivityTime.get()
                if (idle < 2_000) {
                    // 有活动（命令/PUBACK），复用其 RTT，跳过本次 Ping
                    serverPingSkipCount++
                    if (serverPingSkipCount >= 3) {
                        serverPingIntervalMs = minOf(serverPingIntervalMs + 4_000, 20_000L)
                        serverPingSkipCount = 0
                    }
                    delay(serverPingIntervalMs.milliseconds); continue
                }
                serverPingSkipCount = 0
                if (serverPingIntervalMs > 8_000)
                    serverPingIntervalMs = (serverPingIntervalMs - 2_000).coerceAtLeast(8_000)
                delay((serverPingIntervalMs + Random.nextLong(0, minOf(serverPingIntervalMs / 4, 3_000L))).milliseconds)
                if (!shouldServerPing()) continue; sendServerPing()
            }
        }
    }

    /** 每 30 秒查询服务器，防止状态卡死 */
    private fun startSampleCheckTimer() {
        sampleCheckJob?.cancel()
        sampleCheckJob = scope.launch {
            while (isActive) {
                delay(30.seconds)
                if (!mqttLocalConnected) { apiFailStreak = 0; continue }
                when (checkDeviceOnlineFromServer()) {
                    true -> {
                        apiFailStreak = 0
                        if (_healthState.value != HealthState.OFFLINE) {
                            _healthState.value = HealthState.OFFLINE
                            _suspectHint.value = "接收端离线"
                            terminalWindow.clear()
                            _commandLatencyMs.value = null
                        }
                    }
                    false -> {
                        apiFailStreak = 0
                        // 服务器确认在线：清除此前误报的「服务器错误」提示
                        if (_suspectHint.value == "服务器错误") {
                            _suspectHint.value = null
                            Timber.i("startSampleCheckTimer: server reachable again, cleared server-error hint")
                        }
                        // 服务器说在线，若当前卡在离线则纠正并发 ping 确认 ESP32 响应
                        if (_healthState.value == HealthState.OFFLINE && _suspectHint.value == "接收端离线") {
                            _healthState.value = HealthState.ONLINE
                            _suspectHint.value = null
                            sendPing()
                            Timber.i("startSampleCheckTimer: API reports online, sent probing ping")
                        }
                    }
                    null -> {
                        // API 不可达：连续多次失败才报「服务器错误」，避免单次瞬时抖动误报
                        apiFailStreak++
                        if (apiFailStreak >= 2 &&
                            _healthState.value != HealthState.OFFLINE &&
                            _suspectHint.value.isNullOrBlank()
                        ) {
                            _suspectHint.value = "服务器错误"
                        }
                    }
                }
            }
        }
    }

    private fun sendServerPing() {
        if (!shouldServerPing()) return
        scope.launch { mqttManager.publishServerPing() }
    }

    private fun shouldServerPing(): Boolean =
        started && mqttLocalConnected && channelController.channelState.value is ChannelState.MqttOnly

    /** 发送 ESP32 Ping。force=true 绕过 shouldPing() 供 SUSPECT 探测使用 */
    private fun sendPing(force: Boolean = false) {
        if (!force && !shouldPing()) return
        val now = System.currentTimeMillis()
        // ponytail: 3s 内已发送过 ping 则跳过，防止 pingTimer/fallbackTimer 重叠导致指令重复
        if (!force && now - lastPingSentMs.get() < 3_000) {
            Timber.d("sendPing: throttled, last ping was %dms ago", now - lastPingSentMs.get())
            return
        }
        lastPingSentMs.set(now)
        seqCounter++; lastActivityTime.set(now)
        // ponytail: 同 onCommandSent，CAS 防覆盖在途指令时间戳
        if (pendingSendTimestamp.compareAndSet(0L, now)) {
            pendingType.set(PendingType.PING)
        }
        startAckTimeout()
        scope.launch { mqttManager.publishControl("ping") }
    }

    // SUSPECT 时暂停常规 Ping（仅由 suspectJob 发送），避免与服务器 Ping 争抢
    private fun shouldPing(): Boolean =
        started && mqttLocalConnected && channelController.channelState.value is ChannelState.MqttOnly &&
                _healthState.value == HealthState.ONLINE

    private fun addServerRttSample(rttMs: Int) {
        if (serverRttWindow.size >= 5) serverRttWindow.removeFirst()
        serverRttWindow.addLast(rttMs)
        _serverLatencyMs.value = serverRttWindow.average().toInt()
    }

    private fun addTerminalLatencySample(rttMs: Int) {
        if (terminalWindow.size >= 5) terminalWindow.removeFirst()
        terminalWindow.addLast(rttMs)
        _commandLatencyMs.value = terminalWindow.average().toInt()
    }

    private fun startAckTimeout() {
        ackTimeoutJob?.cancel()
        ackTimeoutJob = scope.launch {
            // 超时阈值 12 秒（大于 ping 间隔 6-8s，确保常规 ping 响应先到）
            delay(12.seconds)
            if (_healthState.value == HealthState.ONLINE) {
                _healthState.value = HealthState.SUSPECT
                _suspectHint.value = "接收端存疑"
                startSuspectProbing()
            }
        }
    }

    private fun cancelAckTimeout() { ackTimeoutJob?.cancel(); ackTimeoutJob = null }

    /** SUSPECT 积极探测：查服务器 → 离线/在线+探测/API错误 */
    private fun startSuspectProbing() {
        suspectJob?.cancel()
        suspectJob = scope.launch {
            when (checkDeviceOnlineFromServer()) {
                true -> {
                    // 服务器确认离线
                    _healthState.value = HealthState.OFFLINE
                    _suspectHint.value = "接收端离线"
                    terminalWindow.clear()
                    _commandLatencyMs.value = null
                    return@launch
                }
                false -> {
                    // 服务器确认在线，但 ESP32 无回环 → 存疑探测
                    _suspectHint.value = "接收端存疑"
                    repeat(10) {
                        delay(1.seconds)
                        if (_healthState.value != HealthState.SUSPECT) return@launch
                        sendPing(force = true)
                    }
                    // 10 次探测后仍无回环，维持存疑
                    if (_healthState.value == HealthState.SUSPECT) {
                        _suspectHint.value = "接收端存疑"
                        terminalWindow.clear()
                        _commandLatencyMs.value = null
                    }
                }
                null -> {
                    // API 不可达
                    _suspectHint.value = "服务器错误"
                }
            }
        }
    }

    /** 静默式 token 验证：若 token 不存在则用保存的凭据重新登录 */
    private suspend fun ensureValidToken() {
        if (storage.getJwtToken() != null) return
        val username = storage.getUsername() ?: return
        val password = storage.getPassword() ?: return
        Timber.d("ensureValidToken: token is null, silent re-login for %s", username)
        try {
            val loginResult = api.login(LoginRequest(username, password))
            if (loginResult.isSuccessful) {
                loginResult.body()?.let { storage.saveJwtToken(it.token) }
                Timber.i("ensureValidToken: silent re-login succeeded")
            } else {
                Timber.w("ensureValidToken: silent re-login failed HTTP %d", loginResult.code())
            }
        } catch (e: Exception) {
            Timber.e(e, "ensureValidToken: silent re-login error")
        }
    }

    /** @return true=设备离线, false=设备在线, null=API不可达 */
    private suspend fun checkDeviceOnlineFromServer(): Boolean? {
        val mac = currentBleMac.ifBlank { mqttManager.currentBleMac.ifBlank { return null } }
        if (!mqttLocalConnected) return null

        // 先确保 token 有效（静默重登录）
        ensureValidToken()

        return try {
            val response = api.getDeviceStatus(mac)
            if (!response.isSuccessful) {
                if (response.code() == 401) {
                    // JWT 可能已过期，尝试重新登录后重试
                    Timber.w("checkDeviceOnlineFromServer: HTTP 401, refreshing token")
                    val username = storage.getUsername() ?: return null
                    val password = storage.getPassword() ?: return null
                    val loginResult = api.login(LoginRequest(username, password))
                    if (loginResult.isSuccessful) {
                        loginResult.body()?.let { storage.saveJwtToken(it.token) }
                        val retryResponse = api.getDeviceStatus(mac)
                        if (retryResponse.isSuccessful) {
                            val online = retryResponse.body()?.online == true
                            return !online
                        }
                    }
                }
                Timber.w("checkDeviceOnlineFromServer: HTTP %d for %s", response.code(), mac)
                return null
            }
            val online = response.body()?.online == true
            !online
        } catch (e: Exception) {
            Timber.w(e, "checkDeviceOnlineFromServer: API call failed for %s", mac)
            null
        }
    }

    private fun pausePing() {
        pingJob?.cancel(); pingJob = null
        serverPingJob?.cancel(); serverPingJob = null
        fallbackJob?.cancel(); fallbackJob = null
        sampleCheckJob?.cancel(); sampleCheckJob = null
    }

    private fun resumePing() {
        if (!started || !mqttLocalConnected) return
        startPingTimer(); startServerPingTimer(); startFallbackTimer(); startSampleCheckTimer()
        // 立即发送一次服务器 Ping，快速刷新延迟数据（避免等 8 秒定时器）
        sendServerPing()
    }

    private fun pauseAll() {
        pausePing(); suspectJob?.cancel(); suspectJob = null; cancelAckTimeout()
        terminalWindow.clear(); serverRttWindow.clear()
        _commandLatencyMs.value = null; _serverLatencyMs.value = null
        pendingSendTimestamp.set(0L)
    }
}
