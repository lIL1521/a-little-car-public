package com.carcontrol.app.ui.screens.sec_component

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.spring
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.forEachGesture
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.PointerEventType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch
import java.util.concurrent.atomic.AtomicLong
import kotlin.math.sqrt

/**
 * 摇杆控制组件 — Canvas 绘制 + 拖拽手势 + 双击叠加层
 * @param onControlChange 拖拽/松手回调 (x, y, isAtEdge)，y 上推为正
 * @param onDoubleTap 双击轮盘回调（解除定速巡航）
 * @param onDragAwayLock 从锁定点拖离回调
 * @param isLocked 当前是否定速巡航锁定中（锁定态松手不弹回中心）
 * @param lockedX 锁定时的输出 X（控制空间），用于 thumb 吸附
 * @param lockedY 锁定时的输出 Y（控制空间），用于 thumb 吸附
 */
@Composable
fun JoystickControl(
    modifier: Modifier = Modifier,
    onControlChange: (Float, Float, Boolean) -> Unit = { _, _, _ -> },
    onDoubleTap: () -> Unit = {},
    onDragAwayLock: () -> Unit = {},
    isLocked: Boolean = false,
    lockedX: Float = 0f,
    lockedY: Float = 0f
) {
    val coroutineScope = rememberCoroutineScope()
    val animatedX = remember { Animatable(0f) }
    val animatedY = remember { Animatable(0f) }
    val lastEmitMs = remember { AtomicLong(0L) }
    val lastDragEndMs = remember { AtomicLong(0L) }

    val surfaceVariant = MaterialTheme.colorScheme.surfaceVariant
    val outlineColor = MaterialTheme.colorScheme.outline
    val ringColor = MaterialTheme.colorScheme.onSurfaceVariant
    val primaryColor = MaterialTheme.colorScheme.primary
    val onPrimaryColor = MaterialTheme.colorScheme.onPrimary

    Card(
        modifier = modifier.fillMaxWidth(),
        shape = RoundedCornerShape(16.dp),
        colors = CardDefaults.cardColors(containerColor = Color.Transparent)
    ) {
        Column(
            modifier = Modifier.fillMaxWidth(),
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(16.dp)
                    .aspectRatio(1f),
                contentAlignment = Alignment.Center
            ) {
                Canvas(
                    modifier = Modifier
                        .fillMaxSize()
                        .pointerInput(Unit) {
                            @Suppress("DEPRECATION")
                            forEachGesture {
                                awaitPointerEventScope {
                                    val down = awaitFirstDown(requireUnconsumed = false)
                                    val downTime = System.currentTimeMillis()
                                    var dragged = false
                                    val centerX = size.width / 2f
                                    val centerY = size.height / 2f
                                    val maxRadius = (size.width / 2f) * 0.6f

                                    do {
                                        val event = awaitPointerEvent()
                                        val change = event.changes.firstOrNull() ?: break

                                        if (!change.pressed) {
                                            // ── 手指抬起 ──
                                            change.consume()
                                            if (!dragged) {
                                                // 纯 tap：检查是否双击
                                                val lastEnd = lastDragEndMs.get()
                                                if (lastEnd > 0 && downTime - lastEnd < 2_000) {
                                                    lastDragEndMs.set(0L)
                                                    onDoubleTap()
                                                    coroutineScope.launch {
                                                        animatedX.snapTo(0f)
                                                        animatedY.snapTo(0f)
                                                    }
                                                }
                                                lastDragEndMs.set(downTime)
                                            } else {
                                                // 拖拽结束（不设置 lastDragEndMs，避免污染双击检测）
                                                if (!isLocked) {
                                                    coroutineScope.launch {
                                                        animatedX.animateTo(0f, spring(Spring.DampingRatioNoBouncy, Spring.StiffnessLow))
                                                        animatedY.animateTo(0f, spring(Spring.DampingRatioNoBouncy, Spring.StiffnessLow))
                                                    }
                                                }
                                                onControlChange(0f, 0f, false)
                                            }
                                            break
                                        }

                                        // ── 手指移动中 ──
                                        val dx = change.position.x - down.position.x
                                        val dy = change.position.y - down.position.y
                                        val moveDist = sqrt(dx * dx + dy * dy)

                                        if (!dragged && moveDist > 20f) {
                                            // 超出 touch slop → 开始拖拽
                                            dragged = true
                                            onDragAwayLock()
                                        }

                                        if (dragged && event.type == PointerEventType.Move) {
                                            change.consume()
                                            val newX = ((change.position.x - centerX) / maxRadius).coerceIn(-1f, 1f)
                                            val newY = ((change.position.y - centerY) / maxRadius).coerceIn(-1f, 1f)
                                            val dist = sqrt(newX * newX + newY * newY)
                                            val (cx, cy) = if (dist <= 1f) newX to newY
                                            else { val s = 1f / dist; newX * s to newY * s }

                                            coroutineScope.launch {
                                                animatedX.snapTo(cx)
                                                animatedY.snapTo(cy)
                                            }
                                            val now = System.currentTimeMillis()
                                            // 统一发送频率 ~5Hz（200ms 节流），避免高频指令积压/占用通道
                                            if (now - lastEmitMs.get() >= 200) {
                                                lastEmitMs.set(now)
                                                onControlChange(cx, -cy, dist >= 0.92f)
                                            }
                                        }
                                    } while (true)
                                }
                            }
                        }
                ) {
                    val canvasWidth = size.width
                    val canvasHeight = size.height
                    val centerX = canvasWidth / 2f
                    val centerY = canvasHeight / 2f
                    val outerRadius = canvasWidth * 0.42f

                    drawCircle(color = surfaceVariant, radius = outerRadius, center = Offset(centerX, centerY))
                    drawCircle(color = outlineColor, radius = outerRadius, center = Offset(centerX, centerY), style = Stroke(width = 2.dp.toPx()))

                    val rings = listOf(
                        0.25f to ringColor.copy(alpha = 0.15f),
                        0.50f to ringColor.copy(alpha = 0.12f),
                        0.75f to ringColor.copy(alpha = 0.10f)
                    )
                    for ((fraction, color) in rings) {
                        drawCircle(color = color, radius = outerRadius * fraction, center = Offset(centerX, centerY),
                            style = Stroke(width = 1.dp.toPx(), pathEffect = PathEffect.dashPathEffect(floatArrayOf(5f, 5f), 0f)))
                    }

                    val crossColor = ringColor.copy(alpha = 0.2f)
                    drawLine(color = crossColor, start = Offset(centerX - outerRadius, centerY), end = Offset(centerX + outerRadius, centerY), strokeWidth = 1.dp.toPx())
                    drawLine(color = crossColor, start = Offset(centerX, centerY - outerRadius), end = Offset(centerX, centerY + outerRadius), strokeWidth = 1.dp.toPx())

                    val thumbRadius = outerRadius * 0.25f
                    val maxThumbDisplacement = outerRadius * 0.75f
                    // LOCKED 态将 thumb 吸附到锁定点坐标（lockedX/lockedY 为控制空间，Y 需取反）
                    val displayX = if (isLocked) lockedX else animatedX.value
                    val displayY = if (isLocked) -lockedY else animatedY.value
                    val thumbX = centerX + displayX * maxThumbDisplacement
                    val thumbY = centerY + displayY * maxThumbDisplacement
                    val thumbCenter = Offset(thumbX, thumbY)

                    drawCircle(color = primaryColor.copy(alpha = 0.3f), radius = thumbRadius * 1.3f, center = thumbCenter)
                    drawCircle(color = primaryColor, radius = thumbRadius, center = thumbCenter)
                    drawCircle(color = onPrimaryColor.copy(alpha = 0.2f), radius = thumbRadius * 0.5f, center = thumbCenter)
                }
            }

            Row(
                horizontalArrangement = Arrangement.spacedBy(24.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                val labelX = if (isLocked) lockedX else animatedX.value
                val labelY = if (isLocked) lockedY else -animatedY.value
                Text(text = "X: ${"%.2f".format(labelX)}", style = MaterialTheme.typography.labelLarge,
                    color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.7f))
                Text(text = "Y: ${"%.2f".format(if (kotlin.math.abs(labelY) < 0.005f) 0f else labelY)}", style = MaterialTheme.typography.labelLarge,
                    color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.7f))
            }
            Spacer(modifier = Modifier.height(8.dp))
        }
    }
}
