package com.carcontrol.app.willdo.mqtt

import com.carcontrol.app.willdo.data.model.MqttConnectionState
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import timber.log.Timber
import kotlin.time.Duration.Companion.milliseconds

/**
 * MQTT 自动重连管理器
 *
 * 职责：
 * 1. 监听 MQTT 连接状态，在断线时自动重连
 * 2. 限制最大重连次数，避免手机休眠后反复无效重连
 * 3. 记录重连间隔，防止重连风暴
 *
 * 使用方式：在合适的协程作用域中调用 [start] 即可开始监听。
 * 当 MQTT 成功连接后，重连计数自动重置。
 *
 * @param mqttManager     MQTT 管理器
 * @param maxRetries      最大自动重连次数（默认 5）
 * @param retryDelayMs    每次重连后的等待时间（默认 5 秒）
 */
class MqttReconnectManager(
    private val mqttManager: MqttManager,
    private val maxRetries: Int = 5,
    private val retryDelayMs: Long = 5_000
) {
    private var retryCount = 0
    private var isReconnecting = false

    /** 上次重连操作的时间戳，用于抑制过于频繁的触发 */
    private var lastReconnectTimestamp = 0L

    /** 是否已达到最大重连次数（外部可据此判断是否显示"重连失败"提示） */
    var limitReached: Boolean = false
        private set

    /** 断线触发的重连循环 Job，供 reset() 取消（防止手动重连后自动循环继续抢跑） */
    private var retryJob: Job? = null

    /**
     * 开始监听 MQTT 状态并自动重连。
     * 需要在合适的协程作用域中调用（如 [CoroutineScope.launch]）。
     *
     * @param scope      协程作用域
     * @param onReconnect 执行实际重连的回调（如 disconnect + connect），
     *                    返回 true 表示重连成功，false 表示失败
     */
    fun start(
        scope: CoroutineScope,
        onReconnect: suspend () -> Boolean
    ) {
        scope.launch {
            var wasMqttConnected = mqttManager.connectionState.value == MqttConnectionState.CONNECTED
            mqttManager.connectionState.collect { mqttState ->
                when (mqttState) {
                    MqttConnectionState.CONNECTED -> {
                        if (retryCount > 0 || wasMqttConnected != true) {
                            Timber.i("MqttReconnectManager: MQTT connected, resetting retry count")
                        }
                        retryCount = 0
                        limitReached = false
                        isReconnecting = false
                        wasMqttConnected = true
                        // 连接成功 → 取消可能仍在跑的重连循环
                        retryJob?.cancel(); retryJob = null
                    }
                    MqttConnectionState.DISCONNECTED -> {
                        // 首次连接尚未成功，不触发重连
                        if (!wasMqttConnected) return@collect
                        // 已有重连循环在跑，不重复启动
                        if (retryJob?.isActive == true) return@collect
                        // 断线 → 启动定时重连循环（内部按 retryDelayMs 间隔最多重试 maxRetries 次）
                        retryJob = scope.launch { retryLoop(onReconnect) }
                    }
                    else -> { /* RECONNECTING 等中间态不触发 */ }
                }
            }
        }
    }

    /**
     * 断线后的定时重连循环：最多重试 maxRetries 次，每次间隔 retryDelayMs。
     *
     * 修复原"状态变化驱动"实现的缺陷：重连尝试期间状态变为 RECONNECTING→DISCONNECTED
     * 的变化在 isReconnecting=true 时被吞掉，之后状态不再变化，collect 不再触发 →
     * 一次失败后就永久停止重试（熄屏后网络恢复也无法自动重连）。
     */
    private suspend fun retryLoop(onReconnect: suspend () -> Boolean) {
        while (currentCoroutineContext().isActive) {
            if (retryCount >= maxRetries) {
                if (!limitReached) {
                    limitReached = true
                    Timber.w("MqttReconnectManager: retry limit reached (%d), giving up", maxRetries)
                }
                return
            }
            // 距上次尝试不足 retryDelayMs 则等待，保证重试间隔
            val waitMs = retryDelayMs - (System.currentTimeMillis() - lastReconnectTimestamp)
            if (waitMs > 0) delay(waitMs.milliseconds)
            if (!currentCoroutineContext().isActive) return
            // 尝试前再次确认仍处于断开状态（可能已被手动重连）
            if (mqttManager.connectionState.value == MqttConnectionState.CONNECTED) {
                retryCount = 0; limitReached = false; isReconnecting = false
                return
            }
            if (retryCount >= maxRetries) {
                if (!limitReached) {
                    limitReached = true
                    Timber.w("MqttReconnectManager: retry limit reached (%d), giving up", maxRetries)
                }
                return
            }
            isReconnecting = true
            retryCount++
            Timber.i("MqttReconnectManager: reconnect attempt %d/%d", retryCount, maxRetries)
            val success = onReconnect()
            lastReconnectTimestamp = System.currentTimeMillis()
            if (success) {
                Timber.i("MqttReconnectManager: reconnect attempt %d succeeded", retryCount)
                retryCount = 0; limitReached = false; isReconnecting = false
                return
            }
            Timber.w("MqttReconnectManager: reconnect attempt %d failed, retrying in %dms", retryCount, retryDelayMs)
            isReconnecting = false
        }
    }

    /** 重置重连计数并取消重连循环（当外部手动重连成功时调用） */
    fun reset() {
        retryCount = 0
        limitReached = false
        isReconnecting = false
        retryJob?.cancel(); retryJob = null
        Timber.d("MqttReconnectManager: reset")
    }
}
