package org.truehorizon.app.device

import android.app.Activity
import android.app.ActivityManager
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import android.os.Handler
import android.os.Looper
import android.os.PowerManager
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue

/**
 * The phone's own health, for the flight display's warnings: how hot it is, how full its battery
 * is and whether it is charging. A phone in a sunny cockpit gets hot, and a hot phone dims its
 * screen and slows down: the pilot should hear of it before that.
 */
object DeviceWatch {
    /** One of PowerManager.THERMAL_STATUS_*: NONE and LIGHT are normal, MODERATE is warm, SEVERE and above is hot. */
    var thermal by mutableIntStateOf(PowerManager.THERMAL_STATUS_NONE); private set
    /** 0 to 100, or -1 before the phone has said. */
    var batteryPercent by mutableIntStateOf(-1); private set
    var charging by mutableStateOf(false); private set

    private val main = Handler(Looper.getMainLooper())
    private var app: Context? = null
    private val onThermal = PowerManager.OnThermalStatusChangedListener { status -> thermal = status }
    private val onBattery = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) = read(intent)
    }

    /** Starts watching. Call it when the display comes on the screen (onStart). */
    fun start(context: Context) {
        if (app != null) return
        val c = context.applicationContext
        app = c
        val power = c.getSystemService(Context.POWER_SERVICE) as PowerManager
        thermal = power.currentThermalStatus
        power.addThermalStatusListener({ main.post(it) }, onThermal)
        // The battery's state is a sticky broadcast: registering returns it as it is now.
        c.registerReceiver(onBattery, IntentFilter(Intent.ACTION_BATTERY_CHANGED))?.let { read(it) }
    }

    /** Stops watching. Call it when the display leaves the screen (onStop). */
    fun stop() {
        val c = app ?: return
        app = null
        (c.getSystemService(Context.POWER_SERVICE) as PowerManager).removeThermalStatusListener(onThermal)
        try { c.unregisterReceiver(onBattery) } catch (_: Exception) { }
    }

    private fun read(intent: Intent) {
        val level = intent.getIntExtra(BatteryManager.EXTRA_LEVEL, -1)
        val scale = intent.getIntExtra(BatteryManager.EXTRA_SCALE, -1)
        batteryPercent = if (level >= 0 && scale > 0) level * 100 / scale else -1
        val status = intent.getIntExtra(BatteryManager.EXTRA_STATUS, -1)
        charging = status == BatteryManager.BATTERY_STATUS_CHARGING || status == BatteryManager.BATTERY_STATUS_FULL
    }
}

/**
 * Pinning the screen: the phone stays on True Horizon until the pilot unpins it, so a stray
 * swipe in turbulence cannot leave the display. The phone asks its owner before it pins, and
 * shows how to unpin.
 */
object Pinning {
    /** Asks the phone to pin the app to the screen. Call it when the pilot asks for it in Settings. */
    fun offer(activity: Activity) {
        try { activity.startLockTask() } catch (_: Exception) { }
    }

    fun stop(activity: Activity) {
        try { activity.stopLockTask() } catch (_: Exception) { }
    }

    /** True while the screen is pinned. */
    fun active(context: Context): Boolean =
        (context.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager).lockTaskModeState != ActivityManager.LOCK_TASK_MODE_NONE
}
