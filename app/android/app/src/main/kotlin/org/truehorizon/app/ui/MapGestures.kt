package org.truehorizon.app.ui

import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.calculateCentroid
import androidx.compose.foundation.gestures.calculateCentroidSize
import androidx.compose.foundation.gestures.calculatePan
import androidx.compose.foundation.gestures.calculateZoom
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.input.pointer.util.VelocityTracker
import kotlinx.coroutines.Job
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.hypot

/** What a hand does to the map. Positions are in pixels of the map's own box. */
interface MapTouch {
    /** A finger landed: whatever was still moving stops. */
    fun stop()
    /** Dragged by (dx, dy), with this many fingers down. */
    fun drag(dx: Float, dy: Float, fingers: Int)
    /** Pinched or spread by `factor` (more than 1 is closer) about (x, y). */
    fun zoom(factor: Float, x: Float, y: Float)
    /** Let go while moving, at (vx, vy) pixels a second. */
    fun fling(vx: Float, vy: Float)
    fun tap(x: Float, y: Float)
    fun doubleTap(x: Float, y: Float)
    fun twoFingerTap()
    fun longPress(x: Float, y: Float)
}

/**
 * The map's gestures, all in one place so they never fight: drag and fling, pinch, a double tap
 * to come closer, a tap with two fingers to go out, and a double tap held and dragged up or down
 * to zoom with one thumb. A tap waits out the double tap's time before it counts; a long press
 * counts while the finger is still down.
 */
fun Modifier.mapGestures(touch: MapTouch): Modifier = pointerInput(touch) {
    val slop = viewConfiguration.touchSlop
    val doubleTimeout = viewConfiguration.doubleTapTimeoutMillis
    val longTimeout = viewConfiguration.longPressTimeoutMillis
    // A drag of this much makes the one-thumb zoom twice as close.
    val thumbScale = 120f * density
    coroutineScope {
        var pendingTap: Job? = null
        var lastUpTime = 0L
        var lastUp = Offset.Zero
        awaitEachGesture {
            val down = awaitFirstDown(requireUnconsumed = false)
            touch.stop()
            val again = pendingTap?.isActive == true && down.uptimeMillis - lastUpTime < doubleTimeout &&
                (down.position - lastUp).getDistance() < slop * 6
            pendingTap?.cancel(); pendingTap = null
            val velocity = VelocityTracker()
            velocity.addPosition(down.uptimeMillis, down.position)
            var moved = false
            var most = 1
            var held = false
            var travel = Offset.Zero
            var spread = 1f
            var lastTime = down.uptimeMillis
            var lastPosition = down.position
            while (true) {
                val waiting = !moved && most == 1 && !again && !held
                val event = if (waiting) {
                    val left = longTimeout - (lastTime - down.uptimeMillis)
                    withTimeoutOrNull(left.coerceAtLeast(1)) { awaitPointerEvent() }
                } else awaitPointerEvent()
                if (event == null) {
                    held = true
                    touch.longPress(down.position.x, down.position.y)
                    continue
                }
                val pressed = event.changes.filter { it.pressed }
                event.changes.firstOrNull()?.let { lastTime = it.uptimeMillis }
                if (pressed.isEmpty()) {
                    lastPosition = event.changes.firstOrNull()?.position ?: lastPosition
                    break
                }
                if (event.changes.any { it.isConsumed }) {
                    // Something over the map took it.
                    if (!moved) return@awaitEachGesture
                }
                if (pressed.size > most) most = pressed.size
                if (held) { event.changes.forEach { it.consume() }; continue }
                val pan = event.calculatePan()
                if (pressed.size >= 2) {
                    val zoom = event.calculateZoom()
                    if (!moved) {
                        travel += pan; spread *= zoom
                        if (travel.getDistance() > slop || abs(1 - spread) * event.calculateCentroidSize() > slop) moved = true
                    }
                    if (moved) {
                        val c = event.calculateCentroid()
                        if (zoom != 1f) touch.zoom(zoom, c.x, c.y)
                        if (pan != Offset.Zero) touch.drag(pan.x, pan.y, pressed.size)
                        event.changes.forEach { it.consume() }
                    }
                } else {
                    val p = pressed[0]
                    lastPosition = p.position
                    velocity.addPosition(p.uptimeMillis, p.position)
                    if (!moved) {
                        travel += pan
                        if (travel.getDistance() > slop) moved = true
                    }
                    if (moved) {
                        if (again && most == 1) touch.zoom(exp(pan.y / thumbScale), down.position.x, down.position.y)
                        else if (pan != Offset.Zero) touch.drag(pan.x, pan.y, 1)
                        event.changes.forEach { it.consume() }
                    }
                }
            }
            when {
                held -> {}
                moved -> if (most == 1 && !again) {
                    val v = velocity.calculateVelocity()
                    if (hypot(v.x, v.y) > 150 * density) touch.fling(v.x, v.y)
                }
                most >= 2 -> touch.twoFingerTap()
                again -> touch.doubleTap(down.position.x, down.position.y)
                else -> {
                    lastUpTime = lastTime; lastUp = down.position
                    val at = down.position
                    pendingTap = launch {
                        delay(doubleTimeout)
                        touch.tap(at.x, at.y)
                    }
                }
            }
        }
    }
}
