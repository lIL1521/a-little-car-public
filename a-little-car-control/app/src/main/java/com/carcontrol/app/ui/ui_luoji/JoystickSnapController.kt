package com.carcontrol.app.ui.ui_luoji

import kotlin.math.sqrt

/**
 * 摇杆捕捉/定速巡航状态机（纯逻辑，不依赖 Compose）。
 *
 * ── 8 个捕捉点 ──
 * 4 正方向 + 4 对角线，均为外圈边缘最大幅度点。
 *
 * ── 状态转换 ──
 * IDLE → (摇杆拉满 + 进入捕捉区) → HOVERING（启动 5s 计时）
 * HOVERING → (移出捕捉区) → IDLE
 * HOVERING → (5s 到) → LOCKED
 * LOCKED → (双击) → IDLE（归零停车）
 * LOCKED → (拖离) → IDLE（跟随手指）
 */
class JoystickSnapController {

    enum class State { IDLE, HOVERING, LOCKED }

    data class SnapPoint(val x: Float, val y: Float, val label: String)

    data class SnapResult(
        val outputX: Float,
        val outputY: Float,
        val state: State,
        /** 锁定后显示的文字提示，null = 无 */
        val lockHint: String? = null
    )

    companion object {
        private val SNAP_POINTS = listOf(
            SnapPoint(0f, 1f, "前进"),
        )

        /** 捕捉判定半径 */
        private const val SNAP_RADIUS = 0.22f

        /** 悬停锁定所需时长（毫秒） */
        private const val LOCK_DURATION_MS = 3_000L

        /** 边缘判定阈值：距原点 ≥ 此值视为"拉满" */
        private const val EDGE_THRESHOLD = 0.92f
    }

    private var state = State.IDLE
    private var hoverTarget: SnapPoint? = null
    private var hoverStartMs = 0L
    /** 拖离解除后的冷却截止时间，冷却期内不进入 HOVERING，避免立即重捕捉 */
    private var releaseCooldownUntilMs = 0L

    val isLocked: Boolean get() = state == State.LOCKED
    val lockedLabel: String? get() = if (state == State.LOCKED) hoverTarget?.label else null
    val currentState: State get() = state

    /**
     * 判断当前坐标是否处于外圈边缘（拉满状态）。
     */
    fun isAtEdge(x: Float, y: Float): Boolean {
        return sqrt(x * x + y * y) >= EDGE_THRESHOLD
    }

    /**
     * 每帧调用，传入当前摇杆坐标与时间戳。
     * @return [SnapResult] 中 outputX/outputY 为实际应输出的坐标（锁定后忽略输入）
     */
    fun update(x: Float, y: Float, isAtEdge: Boolean, currentTimeMs: Long): SnapResult {
        when (state) {
            State.LOCKED -> {
                val pt = hoverTarget ?: return SnapResult(x, y, state)
                return SnapResult(pt.x, pt.y, state, "定速巡航: ${pt.label}")
            }

            State.HOVERING -> {
                val target = hoverTarget
                if (target == null || !isAtEdge) {
                    // 移出边缘 → 取消悬停
                    reset()
                    return SnapResult(x, y, State.IDLE)
                }
                // 检查是否仍在同一捕捉区
                val dist = distance(x, y, target.x, target.y)
                if (dist > SNAP_RADIUS) {
                    reset()
                    return SnapResult(x, y, State.IDLE)
                }
                // 检查 5 秒计时
                if (currentTimeMs - hoverStartMs >= LOCK_DURATION_MS) {
                    state = State.LOCKED
                    return SnapResult(target.x, target.y, State.LOCKED, "定速巡航: ${target.label}")
                }
                return SnapResult(x, y, State.HOVERING)
            }

            State.IDLE -> {
                if (!isAtEdge) return SnapResult(x, y, State.IDLE)
                // 冷却期内不进入 HOVERING，防止拖离解除后立即重捕捉
                if (currentTimeMs < releaseCooldownUntilMs) return SnapResult(x, y, State.IDLE)
                // 检查是否进入任一捕捉区
                val nearest = findNearestSnap(x, y) ?: return SnapResult(x, y, State.IDLE)
                val dist = distance(x, y, nearest.x, nearest.y)
                if (dist <= SNAP_RADIUS) {
                    state = State.HOVERING
                    hoverTarget = nearest
                    hoverStartMs = currentTimeMs
                    return SnapResult(x, y, State.HOVERING)
                }
                return SnapResult(x, y, State.IDLE)
            }
        }
    }

    /**
     * 双击轮盘 → 解除锁定 + 归零停车。
     * @return true 表示成功解除锁定
     */
    fun onDoubleTap(): Boolean {
        if (state == State.LOCKED) {
            reset()
            return true
        }
        return false
    }

    /**
     * 拖离锁定点 → 解除锁定，恢复手指跟随。
     * 设置冷却期防止立即重捕捉。
     */
    fun onDragAway(): Boolean {
        if (state == State.LOCKED) {
            releaseCooldownUntilMs = System.currentTimeMillis() + 500L
            reset()
            return true
        }
        return false
    }

    private fun reset() {
        state = State.IDLE
        hoverTarget = null
        hoverStartMs = 0L
    }

    private fun distance(x1: Float, y1: Float, x2: Float, y2: Float): Float {
        val dx = x1 - x2
        val dy = y1 - y2
        return sqrt(dx * dx + dy * dy)
    }

    private fun findNearestSnap(x: Float, y: Float): SnapPoint? {
        var best: SnapPoint? = null
        var bestDist = Float.MAX_VALUE
        for (pt in SNAP_POINTS) {
            val d = distance(x, y, pt.x, pt.y)
            if (d < bestDist) {
                bestDist = d
                best = pt
            }
        }
        return best
    }
}
