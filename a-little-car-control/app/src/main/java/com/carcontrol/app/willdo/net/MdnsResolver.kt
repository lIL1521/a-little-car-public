package com.carcontrol.app.willdo.net

import android.content.Context
import android.content.SharedPreferences
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.net.wifi.WifiManager
import android.os.SystemClock
import android.widget.Toast
import androidx.core.content.edit
import com.carcontrol.app.willdo.net.MdnsResolver.Companion.MAX_ATTEMPTS
import dagger.hilt.android.qualifiers.ApplicationContext
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import timber.log.Timber
import java.net.InetAddress
import java.util.concurrent.ConcurrentHashMap
import javax.inject.Inject
import javax.inject.Singleton
import kotlin.coroutines.resume
import kotlin.time.Duration.Companion.milliseconds

/**
 * .local 主机名（mDNS）解析器
 *
 * 背景：Android 系统 NSD/mDNS 底层解析不稳定——同一网络有时可直接连接、有时不能，
 * 手动开关 WiFi 有概率恢复。因此本解析器：
 * 1. 解析成功的 IP 缓存在【内存】（并持久化 last-known IP，进程重启后重连直接复用；
 *    重连时刻直接返回内存 IP，不再阻塞在不稳定的 mDNS 发现上）。
 * 2. 缓存过期后后台异步刷新，避免设备 IP 变化后长期使用旧 IP。
 * 3. 解析失败时复用同一 NsdManager 重启发现+解析（多次重试），
 *    避免每次新建实例导致系统 NSD 服务状态错乱。
 * 4. 仍失败 → Toast 提示"请重新启动WiFi"（仅提示）。
 *
 * 接入点：MqttManager.connect（MQTT broker 主机）、ServerUrlProvider.get（HTTP API）。
 *
 * 权限：需要 INTERNET / ACCESS_WIFI_STATE / ACCESS_NETWORK_STATE（已有）+
 * CHANGE_WIFI_MULTICAST_STATE（mDNS 组播锁，见 AndroidManifest）。
 */
@Singleton
class MdnsResolver @Inject constructor(
    @param:ApplicationContext private val context: Context
) {
    /** 缓存条目：IP + 解析时刻（单调时钟，跨时钟调整免疫） */
    private data class CacheEntry(val ip: String, val resolvedAt: Long)

    /** 内存缓存：host(.local) → IP；重连/短时复用直接读取，避免依赖不稳定的 mDNS */
    private val cache = ConcurrentHashMap<String, CacheEntry>()

    /** 解析失败缓存：host → 失败时间戳；短 TTL 内直接判失败，避免短时间内重复 8s 无谓发现 */
    private val failCache = ConcurrentHashMap<String, Long>()

    /** 组播锁，防止系统过滤 mDNS 组播包 */
    private var multicastLock: WifiManager.MulticastLock? = null

    /** 持久化上次成功解析的 IP（进程重启后载入内存，让重连时刻直接读到 IP） */
    private val prefs: SharedPreferences =
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)

    /** 复用的 NsdManager 实例：避免每次尝试新建导致系统 NSD 服务状态错乱（"重置触发"问题） */
    private val nsdManager: NsdManager by lazy {
        context.getSystemService(Context.NSD_SERVICE) as NsdManager
    }

    /** 正在后台刷新的 host 集合，防止并发重复刷新 */
    private val refreshing = ConcurrentHashMap.newKeySet<String>()

    /** 串行化同主机解析，防止并发重复发现 */
    private val mutex = Mutex()

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)

    init {
        // 启动即载入上次成功解析的 IP（视为新鲜），断网/重启后的首次重连即可直接读取，
        // 不再依赖不可靠的 mDNS 发现；过期后由后台刷新自动更新
        prefs.all.forEach { (host, value) ->
            (value as? String)?.takeIf { it.isNotBlank() }
                ?.let { cache[host] = CacheEntry(it, SystemClock.elapsedRealtime()) }
        }
    }

    /** 同步读取缓存（HTTP 层快速路径，不触发网络）；非 .local 或未命中返回 null */
    fun cachedIp(host: String): String? = cache[normalize(host)]?.ip

    /** 异步触发解析（fire-and-forget，供 HTTP 层在缓存未命中时预热） */
    fun resolveAsync(host: String) {
        val key = normalize(host) ?: return
        if (cache.containsKey(key)) return
        scope.launch { resolve(key) }
    }

    /**
     * 解析 .local 主机名为 IP；非 .local 直接返回 null（不处理）。
     * 先查缓存；未命中走 NsdManager 发现+解析；失败重置服务重试，仍失败提示重启WiFi。
     * @param serviceTypes 要搜索的 mDNS 服务类型；默认搜索全部常用类型。
     *                     调用方可按用途收窄（如 MQTT 只搜 _mqtt._tcp.），避免无关服务类型拖慢解析。
     */
    suspend fun resolve(host: String, serviceTypes: List<String> = SERVICE_TYPES): String? = withContext(Dispatchers.IO) {
        val key = normalize(host) ?: return@withContext null
        // 重连时刻直接读取内存中的 IP：无论新鲜与否立即返回，不再阻塞在不稳定的 mDNS 发现上
        cache[key]?.let { entry ->
            if (SystemClock.elapsedRealtime() - entry.resolvedAt >= CACHE_TTL_MS) {
                // 过期：先返回旧 IP 保证重连不等待，后台异步重新解析获取可能变化的新 IP
                refreshInBackground(key, serviceTypes)
            }
            return@withContext entry.ip
        }
        // 失败短缓存：TTL 内直接返回 null，重复解析不再重跑 8s 无谓发现（如 ping 客户端紧随主连接）
        failCache[key]?.let { lastFail ->
            if (System.currentTimeMillis() - lastFail < FAIL_CACHE_TTL_MS) {
                Timber.d("MdnsResolver: %s in fail-cache, skipping rediscovery", key)
                return@withContext null
            }
        }
        mutex.withLock {
            // 等待期间可能已被其他协程解析
            cache[key]?.let { return@withContext it.ip }
            doResolve(key, serviceTypes, notifyFailure = true)
        }
    }

    /**
     * 在 mutex 内执行完整解析（系统解析优先，NSD 发现兜底），成功写内存缓存 + 持久化。
     * @param notifyFailure 解析失败时是否 Toast 提示重启 WiFi（后台刷新不提示，避免打扰）
     */
    private suspend fun doResolve(key: String, serviceTypes: List<String>, notifyFailure: Boolean): String? {
        // ponytail: 先试系统解析（.local 由系统 mDNS/DNS 解析，通常毫秒级），命中即缓存，
        // 避免 NSD 发现长时间无谓等待；失败/超时才走 NSD 发现兜底
        withTimeoutOrNull(SYSTEM_RESOLVE_TIMEOUT_MS.milliseconds) { systemResolve(key) }?.let { ip ->
            cache[key] = CacheEntry(ip, SystemClock.elapsedRealtime())
            persist(key, ip)
            failCache.remove(key)
            Timber.i("MdnsResolver: %s resolved to %s via system (cached in memory)", key, ip)
            return ip
        }
        val ip = attemptResolve(key, serviceTypes)
        if (ip != null) {
            cache[key] = CacheEntry(ip, SystemClock.elapsedRealtime())
            persist(key, ip)
            failCache.remove(key)
            Timber.i("MdnsResolver: %s resolved to %s (cached in memory)", key, ip)
        } else {
            failCache[key] = System.currentTimeMillis()
            Timber.w("MdnsResolver: failed to resolve %s after retries", key)
            if (notifyFailure) promptRestartWifi()
        }
        return ip
    }

    /**
     * 后台重新解析以刷新过期 IP；串行化 + failCache 限流，避免并发 mDNS 风暴。
     * 失败仅记录 failCache（限流），不打扰前台重连。
     */
    private fun refreshInBackground(key: String, serviceTypes: List<String>) {
        if (!refreshing.add(key)) return
        scope.launch {
            try {
                mutex.withLock {
                    // 限流：刚失败过则跳过本次刷新
                    failCache[key]?.let { lastFail ->
                        if (System.currentTimeMillis() - lastFail < FAIL_CACHE_TTL_MS) return@withLock
                    }
                    // 等待期间可能已被其他协程刷新为新鲜
                    cache[key]?.let { entry ->
                        if (SystemClock.elapsedRealtime() - entry.resolvedAt < CACHE_TTL_MS) return@withLock
                    }
                    doResolve(key, serviceTypes, notifyFailure = false)
                }
            } finally {
                refreshing.remove(key)
            }
        }
    }

    /** 持久化最后成功解析的 IP（跨进程复用；解析失败不清除，保留旧值供重连兜底） */
    private fun persist(key: String, ip: String) {
        runCatching { prefs.edit { putString(key, ip) } }
    }
    /** 系统级解析快速路径（DNS/mDNS）；异常或不可解析返回 null */
    private fun systemResolve(host: String): String? = try {
        InetAddress.getAllByName(host)
            .mapNotNull { it.hostAddress }
            .firstOrNull { ip -> !ip.contains("%") } // 排除带 scope id 的 IPv6 链路本地地址
    } catch (_: Exception) {
        null
    }

    /** 应用终止时清空内存缓存并释放组播锁；持久化的 last-known IP 保留，供下次启动重连复用 */
    fun clearCache() {
        cache.clear()
        failCache.clear()
        refreshing.clear()
        releaseMulticastLock()
        Timber.d("MdnsResolver: cache cleared")
    }

    /**
     * 依次尝试指定 mDNS 服务类型，每类重试 [MAX_ATTEMPTS] 次。
     * 复用同一 NsdManager 实例重启发现（stop→start），
     * 避免每次尝试新建实例导致系统 NSD 服务状态错乱而反复失败。
     */
    private suspend fun attemptResolve(host: String, serviceTypes: List<String>): String? {
        acquireMulticastLock()
        try {
            val hostname = host.removeSuffix(".local")
            for (serviceType in serviceTypes) {
                for (attempt in 1..MAX_ATTEMPTS) {
                    val ip = discoverOnce(serviceType, hostname)
                    if (ip != null) return ip
                    Timber.d("MdnsResolver: attempt %d/%d failed for %s, resetting discovery", attempt, MAX_ATTEMPTS, serviceType)
                    delay((RETRY_DELAY_MS * attempt).milliseconds)
                }
            }
            return null
        } finally {
            releaseMulticastLock()
        }
    }

    /**
     * 单次发现+解析（超时返回 null）。复用同一个 NsdManager 实例重启发现，
     * 避免每次新建实例导致系统 NSD 服务状态错乱（"重置触发"问题）。
     * 匹配规则：mDNS 服务名包含目标主机名（忽略大小写）。
     */
    @Suppress("DEPRECATION") // NsdServiceInfo.getHost()/NsdManager.resolveService 已弃用但无公开替代，仍是 mDNS 解析的唯一途径
    private suspend fun discoverOnce(serviceType: String, hostname: String): String? =
        withTimeoutOrNull(DISCOVER_TIMEOUT_MS.milliseconds) {
            suspendCancellableCoroutine { cont ->
                val nsd = nsdManager
                var finished = false
                lateinit var discoveryListener: NsdManager.DiscoveryListener
                val finish: (String?) -> Unit = { ip ->
                    if (!finished) {
                        finished = true
                        runCatching { nsd.stopServiceDiscovery(discoveryListener) }
                        if (cont.isActive) cont.resume(ip)
                    }
                }

                val resolveListener = object : NsdManager.ResolveListener {
                    override fun onResolveFailed(info: NsdServiceInfo?, errorCode: Int) {
                        // 单次解析失败不结束——可能还有其它匹配服务
                        Timber.d("MdnsResolver: resolve failed code=%d", errorCode)
                    }

                    override fun onServiceResolved(info: NsdServiceInfo) {
                        // getHost() 虽已弃用但仍是唯一可取的 InetAddress 来源；只取其 IP
                        val ip = info.host?.hostAddress
                        Timber.d("MdnsResolver: resolved %s ip=%s", info.serviceName, ip)
                        if (ip != null) finish(ip)
                    }
                }

                discoveryListener = object : NsdManager.DiscoveryListener {
                    override fun onDiscoveryStarted(serviceType: String) {}
                    override fun onDiscoveryStopped(serviceType: String) { finish(null) }
                    override fun onServiceFound(info: NsdServiceInfo) {
                        // 发现阶段只能拿到服务名（host 需 resolve 后才可知），按服务名匹配
                        if (info.serviceName.contains(hostname, ignoreCase = true)) {
                            runCatching { nsd.resolveService(info, resolveListener) }
                        }
                    }
                    override fun onServiceLost(info: NsdServiceInfo) {}
                    override fun onStartDiscoveryFailed(serviceType: String, errorCode: Int) { finish(null) }
                    override fun onStopDiscoveryFailed(serviceType: String, errorCode: Int) { finish(null) }
                }

                runCatching {
                    nsd.discoverServices(serviceType, NsdManager.PROTOCOL_DNS_SD, discoveryListener)
                }.onFailure { finish(null) }

                cont.invokeOnCancellation {
                    finished = true
                    runCatching { nsd.stopServiceDiscovery(discoveryListener) }
                }
            }
        }

    private fun acquireMulticastLock() {
        if (multicastLock != null) return
        runCatching {
            val wifi = context.applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager
            multicastLock = wifi.createMulticastLock(MULTICAST_LOCK_TAG).apply {
                setReferenceCounted(false)
                acquire()
            }
            Timber.d("MdnsResolver: multicast lock acquired")
        }
    }

    private fun releaseMulticastLock() {
        runCatching { multicastLock?.release() }
        multicastLock = null
    }

    private fun promptRestartWifi() {
        runCatching {
            Toast.makeText(
                context,
                "无法解析局域网设备地址（mDNS 服务异常），请重新启动WiFi后重试",
                Toast.LENGTH_LONG
            ).show()
        }
    }

    private fun normalize(host: String): String? {
        val h = host.trim().lowercase()
        if (h.isBlank() || !h.endsWith(".local")) return null
        return h
    }

    companion object {
        /** mDNS 服务类型（依次尝试） */
        private val SERVICE_TYPES = listOf("_http._tcp.", "_carcontrol._tcp.", "_mqtt._tcp.")
        /** MQTT broker 专用服务类型：MQTT 解析只搜此类型，跳过无关的 HTTP 服务类型，避免 mDNS 失败时白白等待 */
        val MQTT_SERVICE_TYPES = listOf("_mqtt._tcp.")
        private const val MAX_ATTEMPTS = 2
        private const val RETRY_DELAY_MS = 600L
        private const val DISCOVER_TIMEOUT_MS = 3_000L
        private const val MULTICAST_LOCK_TAG = "carcontrol-mdns"
        /** 系统解析快速路径超时：毫秒级命中则跳过 NSD 发现；超时/失败才走 NSD 兜底 */
        private const val SYSTEM_RESOLVE_TIMEOUT_MS = 1_000L
        /** 解析失败缓存 TTL：覆盖主连接后紧跟的 ping 客户端二次解析 */
        private const val FAIL_CACHE_TTL_MS = 10_000L
        /** 缓存 IP 有效期：期内重连直接复用内存 IP（不再跑 mDNS）；过期由后台刷新重新解析 */
        private const val CACHE_TTL_MS = 10 * 60_000L
        /** last-known IP 持久化文件名 */
        private const val PREFS_NAME = "mdns_resolver"
    }
}
