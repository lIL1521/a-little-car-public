package com.carcontrol.app.willdo.mqtt

import com.carcontrol.app.willdo.data.local.SecureStorage
import com.carcontrol.app.willdo.data.model.CarControlMessage
import com.carcontrol.app.willdo.data.model.CarStateMessage
import com.carcontrol.app.willdo.data.model.MqttConnectionState
import com.carcontrol.app.willdo.data.model.MqttCredential
import com.carcontrol.app.willdo.net.MdnsResolver
import com.squareup.moshi.Moshi
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import org.eclipse.paho.client.mqttv3.IMqttDeliveryToken
import org.eclipse.paho.client.mqttv3.MqttCallback
import org.eclipse.paho.client.mqttv3.MqttClient
import org.eclipse.paho.client.mqttv3.MqttConnectOptions
import org.eclipse.paho.client.mqttv3.MqttException
import org.eclipse.paho.client.mqttv3.MqttMessage
import org.eclipse.paho.client.mqttv3.persist.MemoryPersistence
import timber.log.Timber
import java.net.InetAddress
import java.net.Socket
import javax.inject.Inject
import javax.inject.Singleton
import javax.net.SocketFactory
import kotlin.time.Duration.Companion.milliseconds

/**
 * MQTT 管理器
 *
 * 使用标准 Paho MqttClient（非 Android Service 版本），
 * 避免 MqttAndroidClient 对 Activity Context 的依赖。
 * 连接/订阅/发布均为阻塞操作，通过 Dispatchers.IO 异步执行。
 */
@Singleton
class MqttManager @Inject constructor(
    private val storage: SecureStorage,
    private val moshi: Moshi,
    private val mdnsResolver: MdnsResolver
) {
    private var client: MqttClient? = null
    private var credential: MqttCredential? = null
    /** 当前设备 BLE MAC，用于构建 MQTT 主题 */
    var currentBleMac: String = ""
        private set

    /**
     * 独立 Ping 客户端。拥有独立 TCP 连接、CommsSender 线程、出站队列。
     * 由 MqttHealthMonitor 按需发送服务器 Ping，无保温线程。
     */
    private var pingClient: MqttClient? = null

    private val _connectionState = MutableStateFlow(MqttConnectionState.DISCONNECTED)
    val connectionState: StateFlow<MqttConnectionState> = _connectionState.asStateFlow()

    private val _carState = MutableStateFlow(CarStateMessage())
    val carState: StateFlow<CarStateMessage> = _carState.asStateFlow()

    /** 设备在线状态 true=online false=offline/null，供重连流程验证设备上线 */
    private val _deviceOnline = MutableStateFlow(false)
    val deviceOnline: StateFlow<Boolean> = _deviceOnline.asStateFlow()

    /** 服务器 RTT（毫秒），0L 表示无事件 */
    private val _serverPongEvent = MutableStateFlow(0L)
    val serverPongEvent: StateFlow<Long> = _serverPongEvent.asStateFlow()

    /** 命令 PUBACK RTT 事件（毫秒），供 MqttHealthMonitor 标记活跃、跳过不必要的独立 Ping */
    private val _pubackRttEvent = MutableStateFlow(0L)
    val pubackRttEvent: StateFlow<Long> = _pubackRttEvent.asStateFlow()

    /** 串行化 publish 的 Mutex（防止并发覆盖 publishSentMs） */
    private val publishMutex = Mutex()

    /** 串行化 connect 的 Mutex：防止自动重连与手动重连并发创建多个 MqttClient 实例 */
    private val connectMutex = Mutex()

    /** 最近一次 QoS 1 publish 的发送时间戳（用于 PUBACK RTT 辅助测量） */
    private val publishSentMs = java.util.concurrent.atomic.AtomicLong(0L)

    /** 服务器 Ping 序列号与发送完成时间 */
    private val serverPingSeq = java.util.concurrent.atomic.AtomicInteger(0)
    private val serverPingSentMs = java.util.concurrent.atomic.AtomicLong(0L)

    /** 重连完成事件——每次 connect() 返回成功后发射（无论是否已连接），供 MqttHealthMonitor 监听复位 */
    private val _reconnectEvent = MutableSharedFlow<Unit>(extraBufferCapacity = 1)
    val reconnectEvent: SharedFlow<Unit> = _reconnectEvent.asSharedFlow()

    private val moshiAdapter = moshi.adapter(CarStateMessage::class.java)
    private val controlAdapter = moshi.adapter(CarControlMessage::class.java)

    /**
     * 使用独立凭证连接 MQTT Broker（阻塞，需在后台协程中调用）
     * @param cred MQTT 凭证
     * @param bleMac 当前设备的 BLE MAC 地址（用于构建主题）
     * 连接成功会自动订阅设备状态主题。
     */
    suspend fun connect(cred: MqttCredential, bleMac: String = ""): Result<Unit> =
        connectMutex.withLock { connectLocked(cred, bleMac) }

    private suspend fun connectLocked(cred: MqttCredential, bleMac: String = ""): Result<Unit> = withContext(Dispatchers.IO) {
        if (_connectionState.value == MqttConnectionState.CONNECTED) {
            // 即使已连接也要更新 MAC 并重新订阅（重连到不同设备时主题不同）
            if (bleMac.isNotBlank() && bleMac != this@MqttManager.currentBleMac) {
                Timber.d("MQTT already connected, updating bleMac: %s -> %s", this@MqttManager.currentBleMac, bleMac)
                this@MqttManager.currentBleMac = bleMac
                _deviceOnline.value = false
                subscribeToCarState()
            }
            // 确保 ping 客户端存活（重连流程可能不经过完整连接路径）
            if (pingClient == null || !pingClient!!.isConnected) {
                Timber.d("MQTT already connected, reconnecting ping client")
                connectPingClient(cred)
            }
            // 通知监听者（MqttHealthMonitor）重连已完成，复位 ping 状态
            _reconnectEvent.tryEmit(Unit)
            Timber.d("MQTT already connected")
            return@withContext Result.success(Unit)
        }

        this@MqttManager.credential = cred
        this@MqttManager.currentBleMac = bleMac
        val clientId = cred.clientId
        var brokerUrl = cred.brokerUrl

        // 安全校验
        if (clientId.isBlank() || brokerUrl.isBlank()) {
            Timber.e("MQTT connect failed: invalid credential (clientId='%s' brokerUrl='%s')", clientId, brokerUrl)
            _connectionState.value = MqttConnectionState.DISCONNECTED
            return@withContext Result.failure(Exception("凭证无效"))
        }
        // .local 主机名先经 mDNS 解析为 IP（结果缓存在内存），规避系统 NSD 不稳定导致的连接失败
        brokerUrl = resolveLocalHost(brokerUrl)
        // Paho MqttClient 仅支持 tcp:// 和 ssl://，需转换其他 scheme
        when {
            brokerUrl.startsWith("mqtt://") -> brokerUrl = "tcp://${brokerUrl.removePrefix("mqtt://")}"
            brokerUrl.startsWith("mqtts://") -> brokerUrl = "ssl://${brokerUrl.removePrefix("mqtts://")}"
            !brokerUrl.startsWith("tcp://") && !brokerUrl.startsWith("ssl://") ->
                brokerUrl = "tcp://$brokerUrl"
        }
        Timber.d("MQTT broker URL normalized: %s  bleMac=%s", brokerUrl, bleMac)

        try {
            val mqttClient = MqttClient(brokerUrl, clientId, MemoryPersistence()).apply {
                setCallback(object : MqttCallback {
                    override fun connectionLost(cause: Throwable?) {
                        Timber.w(cause, "MQTT connection lost")
                        _connectionState.value = MqttConnectionState.DISCONNECTED
                    }

                    override fun messageArrived(topic: String?, message: MqttMessage?) {
                        handleMessage(topic, message)
                    }

                    override fun deliveryComplete(token: IMqttDeliveryToken?) {
                        // QoS 1 PUBACK 到达 → 计算 RTT，供 health monitor 复用为服务器延迟样本
                        val sent = publishSentMs.getAndSet(0L)
                        if (sent > 0) {
                            val rtt = (System.currentTimeMillis() - sent).toInt()
                            if (rtt in 1..60_000) {
                                _pubackRttEvent.value = rtt.toLong()
                                Timber.d("Server PUBACK RTT=%dms", rtt)
                            }
                        }
                    }
                })
            }

            val options = MqttConnectOptions().apply {
                // 手动禁用 Paho 内置自动重连，改用 MqttReconnectManager 控制
                isAutomaticReconnect = false
                keepAliveInterval = storage.getMqttKeepalive()
                isCleanSession = true
                userName = cred.clientId
                password = cred.password.toCharArray()

                // 自定义 SocketFactory：启用 TCP_NODELAY 禁用 Nagle 算法
                // 避免局域网下小包因 Nagle+DelayedACK 产生 100ms+ 延迟
                socketFactory = NoDelaySocketFactory

                // 遗嘱消息
                val willTopic = if (bleMac.isNotBlank()) "esp32/$bleMac/status" else "esp32/${cred.clientId}/status"
                setWill(willTopic, "offline".toByteArray(), 1, true)
            }

            _deviceOnline.value = false
            _connectionState.value = MqttConnectionState.RECONNECTING
            mqttClient.connect(options)
            Timber.i("MQTT connected: %s  bleMac=%s", brokerUrl, bleMac)
            this@MqttManager.client = mqttClient

            // 连接成功后自动订阅设备状态，并连接独立 Ping 客户端。
            // 先建立 ping 客户端再宣布 CONNECTED：MqttHealthMonitor 在收到 CONNECTED
            // 后会立即发送服务器 Ping 刷新延迟数据，若此时 pingClient 尚未就绪该 Ping
            // 会被丢弃，导致重连后服务器延迟长时间不恢复（延迟消失）。
            subscribeToCarState()
            connectPingClient(cred)
            _connectionState.value = MqttConnectionState.CONNECTED
            _reconnectEvent.tryEmit(Unit)
            Result.success(Unit)
        } catch (e: MqttException) {
            Timber.e(e, "MQTT connect failed (code=%d)", e.reasonCode)
            _connectionState.value = MqttConnectionState.DISCONNECTED
            Result.failure(Exception("MQTT 连接失败: ${e.message}"))
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            Timber.e(e, "MQTT connect exception")
            _connectionState.value = MqttConnectionState.DISCONNECTED
            Result.failure(Exception("MQTT 连接异常: ${e.message}"))
        }
    }

    /**
     * 订阅 ESP32 状态主题
     * 格式: esp32/{ble_mac}/status
     */
    private fun subscribeToCarState() {
        var mac = currentBleMac
        if (mac.isBlank()) mac = storage.getCurrentDeviceMac() ?: ""
        if (mac.isBlank()) {
            Timber.w("subscribeToCarState: no bleMac available, skipping")
            return
        }
        val topic = "esp32/$mac/status"
        try {
            client?.subscribe(topic, 1)
            Timber.i("Subscribed to $topic")
        } catch (e: Exception) {
            Timber.e(e, "Subscribe failed for $topic")
        }
    }

    /**
     * 将 broker URL 中的 .local 主机名解析为 IP（mDNS，结果缓存在内存）。
     * 解析失败保持原样，交由后续连接失败逻辑处理。
     */
    private suspend fun resolveLocalHost(brokerUrl: String): String {
        val host = runCatching {
            brokerUrl.substringAfter("://", brokerUrl)
                .substringBefore(":")
                .substringBefore("/")
        }.getOrDefault("")
        if (!host.endsWith(".local")) return brokerUrl
        // ponytail: 仅搜 _mqtt._tcp.，跳过 HTTP 服务类型；mDNS 不可用时快速降级为系统解析（using as-is）
        val ip = mdnsResolver.resolve(host, serviceTypes = MdnsResolver.MQTT_SERVICE_TYPES)
        if (ip != null) {
            Timber.i("MQTT broker host %s resolved to %s", host, ip)
            return brokerUrl.replaceFirst(host, ip)
        }
        Timber.w("MQTT broker host %s resolution failed, using as-is", host)
        return brokerUrl
    }

    /**
     * 连接独立的 Ping 客户端，用于服务器 Ping 测试。
     * 由 MqttHealthMonitor 按需发送，无保温线程。
     */
    private suspend fun connectPingClient(cred: MqttCredential) {
        val clientId = cred.clientId
        var brokerUrl = if (cred.brokerUrl.startsWith("mqtt://"))
            "tcp://${cred.brokerUrl.removePrefix("mqtt://")}"
        else cred.brokerUrl
        brokerUrl = resolveLocalHost(brokerUrl)

        try {
            val pc = MqttClient(brokerUrl, "${clientId}_ping", MemoryPersistence()).apply {
                setCallback(object : MqttCallback {
                    override fun connectionLost(cause: Throwable?) { Timber.d("Ping client lost") }
                    override fun messageArrived(topic: String?, message: MqttMessage?) {
                        if (topic?.startsWith("ping/") == true && message != null) handlePingResponse(message)
                    }
                    override fun deliveryComplete(token: IMqttDeliveryToken?) {}
                })
            }
            val opts = MqttConnectOptions().apply {
                isAutomaticReconnect = false; keepAliveInterval = storage.getMqttKeepalive()
                isCleanSession = true; userName = cred.clientId
                password = cred.password.toCharArray(); socketFactory = NoDelaySocketFactory
            }
            pc.connect(opts)
            pc.subscribe("ping/$clientId", 0)
            Timber.i("Ping client connected, subscribed to ping/$clientId")
            this@MqttManager.pingClient = pc
        } catch (e: Exception) {
            Timber.e(e, "Ping client connect failed")
            pingClient?.let { try { it.close() } catch (_: Exception) {} }
            pingClient = null
        }
    }

    private fun handlePingResponse(message: MqttMessage) {
        try {
            val payload = String(message.payload)
            val seq = payload.toIntOrNull() ?: 0
            val sentMs = serverPingSentMs.getAndSet(0L)
            if (seq > 0 && sentMs > 0) {
                val rtt = (System.currentTimeMillis() - sentMs).toInt()
                _serverPongEvent.value = rtt.toLong()
                Timber.d("Ping client RTT=%dms seq=%d", rtt, seq)
            }
        } catch (_: Exception) {}
    }

    /**
     * 处理收到的 MQTT 消息
     * 订阅: esp32/{ble_mac}/status
     * ping/{clientId} 由独立的 pingClient 处理。
     */
    private fun handleMessage(topic: String?, message: MqttMessage?) {
        if (topic == null || message == null) return
        try {
            val payload = String(message.payload)
            Timber.d("MQTT message on $topic: $payload")

            // 兼容 esp32/{mac}/status 和 car/{mac}/state 两种格式
            if (topic.endsWith("/status") || topic.endsWith("/state")) {
                // 追踪设备在线状态（纯文本 "online"/"offline" + JSON {"status":"..."}）
                val trimmed = payload.trim()
                when {
                    trimmed == "online" || trimmed.contains("\"status\":\"online\"") ->
                        _deviceOnline.value = true
                    trimmed == "offline" || trimmed.contains("\"status\":\"offline\"") ->
                        _deviceOnline.value = false
                }
                // ponytail: 跳过遗嘱消息 "offline" 等非 JSON payload，避免 Moshi 解析崩溃
                if (!trimmed.startsWith("{") && !trimmed.startsWith("[")) {
                    Timber.d("MQTT message on $topic is non-JSON, skipping: %s", trimmed.take(50))
                    return
                }
                val state = moshiAdapter.fromJson(payload)
                state?.let { _carState.value = it }
            }
        } catch (e: Exception) {
            Timber.e(e, "Failed to parse MQTT message")
        }
    }

    /**
     * 发布控制指令到 ESP32（阻塞，需在后台协程中调用）
     * 格式: esp32/{ble_mac}/cmd
     */
    suspend fun publishControl(action: String, speedX: Float = 0f, speedY: Float = 0f, steering: Float = 0f) = withContext(Dispatchers.IO) {
        var mac = currentBleMac
        if (mac.isBlank()) mac = storage.getCurrentDeviceMac() ?: ""
        if (mac.isBlank()) {
            Timber.w("publishControl: no bleMac available, dropping")
            return@withContext
        }
        val topic = "esp32/$mac/cmd"
        val msg = CarControlMessage(action = action, speedX = speedX, speedY = speedY, steering = steering)
        val payload = controlAdapter.toJson(msg)

        try {
            val mqttMessage = MqttMessage(payload.toByteArray()).apply { qos = 1 }
            // Mutex 串行化：防止并发 publish 覆盖 publishSentMs 导致 PUBACK RTT 虚高
            publishMutex.withLock {
                publishSentMs.set(System.currentTimeMillis())
                client?.publish(topic, mqttMessage)
            }
            Timber.d("Control published to %s: %s", topic, payload)
        } catch (e: Exception) {
            Timber.e(e, "Control publish exception")
        }
    }

    /**
     * 发布停止指令
     */
    suspend fun publishStop() {
        publishControl("stop", 0f, 0f, 0f)
    }

    /**
     * 发布服务器 Ping 指令。
     * 发布到 pong/{clientId}，服务端收到后原样 echo 到 ping/{clientId}。
     * Payload 为序列号（自增整数），发送完成后记录时间戳用于精确 RTT 计算。
     * 设计要点：时间戳在 publish() 返回后记录，避免 Paho 内部锁竞争引入的等待时间。
     */
    suspend fun publishServerPing() = withContext(Dispatchers.IO) {
        val cid = credential?.clientId
        if (cid.isNullOrBlank()) { Timber.w("publishServerPing: no clientId"); return@withContext }
        if (_connectionState.value != MqttConnectionState.CONNECTED) { Timber.w("publishServerPing: not connected"); return@withContext }
        val pc = pingClient
        if (pc == null || !pc.isConnected) { Timber.w("publishServerPing: ping client gone"); return@withContext }
        val topic = "pong/$cid"
        try {
            val seq = serverPingSeq.incrementAndGet()
            val payload = seq.toString()
            pc.publish(topic, MqttMessage(payload.toByteArray()).apply { qos = 0 })
            serverPingSentMs.set(System.currentTimeMillis())
            Timber.d("Server ping seq=%d via pingClient", seq)
        } catch (e: Exception) {
            Timber.e(e, "Server ping exception")
        }
    }

    /**
     * 发送正常退出通知（登出前调用）
     */
    fun publishLogout() {
        var mac = currentBleMac
        if (mac.isBlank()) mac = storage.getCurrentDeviceMac() ?: ""
        if (mac.isBlank()) {
            Timber.w("publishLogout: no bleMac available, skipping")
            return
        }
        val topic = "esp32/$mac/status"
        try {
            val message = MqttMessage("logout".toByteArray()).apply { qos = 1 }
            client?.publish(topic, message)
            Timber.i("Logout published to %s", topic)
        } catch (e: Exception) {
            Timber.e(e, "Logout publish failed")
        }
    }

    /**
     * 断开连接（带超时）
     */
    suspend fun disconnect(timeoutMs: Long = 10_000) {
        try {
            withTimeoutOrNull(timeoutMs.milliseconds) {
                withContext(Dispatchers.IO) {
                    client?.disconnect(); client?.close()
                    pingClient?.disconnect(); pingClient?.close()
                }
            } ?: run {
                Timber.w("MQTT disconnect timeout, forcing close")
                withContext(Dispatchers.IO) {
                    client?.close(); pingClient?.close()
                }
            }
        } catch (e: CancellationException) { throw e
        } catch (e: Exception) { Timber.e(e, "MQTT disconnect exception")
        } finally {
            _connectionState.value = MqttConnectionState.DISCONNECTED
            client = null; pingClient = null
        }
    }
}

/**
 * 禁用 Nagle 算法的 SocketFactory 单例。
 * Paho MQTT 默认创建的 Socket 未设置 TCP_NODELAY，导致局域网内小包被延迟约 100ms+。
 */
private object NoDelaySocketFactory : SocketFactory() {
    private val default = getDefault()

    override fun createSocket(): Socket = default.createSocket().apply { tcpNoDelay = true }
    override fun createSocket(host: String, port: Int): Socket = default.createSocket(host, port).apply { tcpNoDelay = true }
    override fun createSocket(host: String, port: Int, localHost: InetAddress, localPort: Int): Socket =
        default.createSocket(host, port, localHost, localPort).apply { tcpNoDelay = true }
    override fun createSocket(addr: InetAddress, port: Int): Socket =
        default.createSocket(addr, port).apply { tcpNoDelay = true }
    override fun createSocket(addr: InetAddress, port: Int, localAddr: InetAddress, localPort: Int): Socket =
        default.createSocket(addr, port, localAddr, localPort).apply { tcpNoDelay = true }
}