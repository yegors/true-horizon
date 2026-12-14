package org.truehorizon.app.net

import android.app.ActivityManager
import android.content.Context
import android.content.pm.PackageManager
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
import android.net.NetworkRequest
import android.net.wifi.WifiManager
import android.net.wifi.WifiNetworkSpecifier
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import org.truehorizon.app.Session
import org.truehorizon.app.Source
import org.truehorizon.app.link.Pairing
import org.truehorizon.app.service.LinkService

/** Where the phone is with the panel's Wi-Fi network. */
enum class WifiState {
    /** Not asked for. */
    Idle,
    /** Asked for: the phone is looking for the network or joining it. */
    Joining,
    /** On the panel's network. Whether the panel is answering is the link's to say (Session.linkState). */
    Joined,
    /** The network is not in reach. The phone keeps looking by itself once it has joined this panel before. */
    NotFound,
    /** The phone's owner said no when the phone asked, or the phone could not join. */
    Declined,
    /** The network is there and the password is not its password any more. */
    WrongPassword,
}

/**
 * The phone's place on the panel's own Wi-Fi network: it asks Android to join it, binds the app
 * to it, starts the link over it, and joins again by itself when the panel comes back in reach.
 *
 * How Android behaves (WifiNetworkSpecifier):
 *   - The first time, the phone asks its owner whether the app may join the network. It remembers
 *     the answer for this network and this app, and after that joins without asking.
 *   - It only listens to an app that is on the screen or has a foreground service (LinkService).
 *   - A network it has joined before and cannot find, it stops looking for after three scans,
 *     about half a minute, and says so (onUnavailable). The request is then over.
 *   - When a joined network is lost (the panel switched off, or out of reach), it says so (onLost)
 *     and does not look for it again by itself.
 *
 * So to keep looking, the app asks again. That is what `again` below does, quietly, and only for
 * a panel this phone has joined before, so the phone never asks its owner twice.
 *
 * Everything here runs on the main thread.
 */
object PanelWifi {
    var state by mutableStateOf(WifiState.Idle); private set
    /** The panel being joined, or joined. Null when no network is asked for. */
    var pairing by mutableStateOf<Pairing?>(null); private set
    /** False when the phone's Wi-Fi is switched off: no panel can be found until it is on. */
    fun wifiOn(): Boolean = try { wifi.isWifiEnabled } catch (_: Exception) { true }

    /** Why the last panel was let go, in plain words, when the panel refused this phone's pairing key. */
    var problem by mutableStateOf<String?>(null); private set
    /** True when the pairing was typed by hand: a mistake in it is a mistyping, not a new code. */
    var typed = false; private set

    private const val LOCAL_NETWORK = "android.permission.ACCESS_LOCAL_NETWORK"
    private const val AGAIN_MS = 4000L
    /** A lost network is asked for again this soon: a short drop in flight should mend in seconds. */
    private const val LOST_MS = 1500L
    private const val VERDICT_MS = 3000L
    /** A panel in reach is joined within a few seconds. Past this the page says it is not found, and the phone goes on looking. */
    private const val SLOW_MS = 12000L

    private val main = Handler(Looper.getMainLooper())
    private var callback: ConnectivityManager.NetworkCallback? = null
    private var failure = -1
    private var failureAt = 0L
    private var unavailableAt = 0L
    private var listening = false
    private var watching = false

    private val context: Context get() = Session.context
    private val connectivity get() = context.getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager
    private val wifi get() = context.getSystemService(Context.WIFI_SERVICE) as WifiManager
    private fun prefs() = context.getSharedPreferences("panel-wifi", Context.MODE_PRIVATE)

    /**
     * From Android 17 the phone's owner must allow the app to talk to devices on a local network
     * before the link to the panel can carry anything. True when that is allowed (always, before 17).
     */
    fun mayTalk(context: Context): Boolean =
        Build.VERSION.SDK_INT < 37 || context.checkSelfPermission(LOCAL_NETWORK) == PackageManager.PERMISSION_GRANTED

    /** The permission to ask for before joining, or null when none is needed. */
    fun permissionToAsk(context: Context): String? = if (mayTalk(context)) null else LOCAL_NETWORK

    /** Joins the panel's network and starts the link over it. `byHand`: the pairing was typed, not scanned. */
    fun join(p: Pairing, byHand: Boolean = false) {
        release()
        pairing = p
        typed = byHand
        problem = null
        state = WifiState.Joining
        listen()
        watch()
        request()
    }

    /** Leaves the panel's network and stops looking for it. The link itself is Session's to stop. */
    fun leave() {
        release()
        pairing = null
        state = WifiState.Idle
    }

    /** At the app's start: joins the paired panel again when the panel is what the app last showed. */
    fun resume() {
        val p = Session.pairing ?: return
        if (pairing == null && Session.lastSource() == Source.Panel) join(p)
    }

    /** True when this phone has joined this panel's network before: the phone will not ask its owner again. */
    fun joinedBefore(p: Pairing): Boolean = prefs().getInt("joined", 0) == mark(p)

    private fun mark(p: Pairing) = (p.network + "\n" + p.password).hashCode() or 1

    private fun release() {
        main.removeCallbacks(again)
        main.removeCallbacks(slow)
        callback?.let { try { connectivity.unregisterNetworkCallback(it) } catch (_: Exception) { } }
        callback = null
        try { connectivity.bindProcessToNetwork(null) } catch (_: Exception) { }
    }

    private fun request() {
        val p = pairing ?: return
        val specifier = WifiNetworkSpecifier.Builder().setSsid(p.network).setWpa2Passphrase(p.password).build()
        val request = NetworkRequest.Builder()
            .addTransportType(NetworkCapabilities.TRANSPORT_WIFI)
            .removeCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)
            .setNetworkSpecifier(specifier)
            .build()
        val mine = object : ConnectivityManager.NetworkCallback() {
            override fun onAvailable(network: Network) { if (callback === this) joined(p, network) }
            override fun onLost(network: Network) { if (callback === this) lost() }
            override fun onUnavailable() { if (callback === this) unavailable() }
        }
        callback = mine
        failure = -1
        // A panel joined before is joined without a question: if it has not been by now, it is not in reach.
        main.removeCallbacks(slow)
        if (joinedBefore(p)) main.postDelayed(slow, SLOW_MS)
        try {
            connectivity.requestNetwork(request, mine, main)
        } catch (_: Exception) {
            // The phone would not take the request at all (Wi-Fi switched off by a policy, say).
            callback = null
            state = WifiState.NotFound
        }
    }

    private val slow = Runnable { if (callback != null && state == WifiState.Joining) state = WifiState.NotFound }

    private fun joined(p: Pairing, network: Network) {
        main.removeCallbacks(slow)
        try { connectivity.bindProcessToNetwork(network) } catch (_: Exception) { }
        prefs().edit().putInt("joined", mark(p)).apply()
        state = WifiState.Joined
        Session.connectPanel(p, network)
        LinkService.sync(context)
    }

    /** The network has gone. Android will not look for it again by itself: the old request is let go and a new one made. */
    private fun lost() {
        release()
        state = WifiState.Joining
        main.postDelayed(again, LOST_MS)
    }

    /** Android has given up on the request, and the request is gone with it. */
    private fun unavailable() {
        callback = null
        main.removeCallbacks(slow)
        try { connectivity.bindProcessToNetwork(null) } catch (_: Exception) { }
        unavailableAt = SystemClock.elapsedRealtime()
        val p = pairing ?: return
        val known = failure >= 0 && unavailableAt - failureAt < VERDICT_MS
        // Without a reason from the phone: a panel joined before was not found (Android asks no
        // one and gives up by itself); a new one was turned down, or would not let the phone in.
        settle(if (known) verdict(failure) else if (joinedBefore(p)) WifiState.NotFound else WifiState.Declined)
    }

    private fun settle(to: WifiState) {
        val p = pairing ?: return
        state = to
        main.removeCallbacks(again)
        when (to) {
            // Keep looking, quietly: the line on the page stays as it is until the panel is there.
            WifiState.NotFound -> if (joinedBefore(p)) main.postDelayed(again, AGAIN_MS)
            // The phone's stored yes is for the old password: it would ask its owner again.
            WifiState.WrongPassword -> prefs().edit().remove("joined").apply()
            else -> { }
        }
    }

    private val again = object : Runnable {
        override fun run() {
            if (pairing == null || callback != null) return
            // Android only listens to an app on the screen or with its foreground service running.
            if (inForeground()) request() else main.postDelayed(this, AGAIN_MS)
        }
    }

    private fun inForeground(): Boolean {
        val info = ActivityManager.RunningAppProcessInfo()
        ActivityManager.getMyMemoryState(info)
        return info.importance <= ActivityManager.RunningAppProcessInfo.IMPORTANCE_FOREGROUND_SERVICE
    }

    private fun verdict(reason: Int): WifiState = when (reason) {
        WifiManager.STATUS_LOCAL_ONLY_CONNECTION_FAILURE_USER_REJECT -> WifiState.Declined
        WifiManager.STATUS_LOCAL_ONLY_CONNECTION_FAILURE_AUTHENTICATION -> WifiState.WrongPassword
        else -> WifiState.NotFound
    }

    /** From Android 14 the phone says why it could not join. Where it does, the page can say so exactly. */
    private fun listen() {
        if (listening || Build.VERSION.SDK_INT < 34) return
        listening = true
        try {
            wifi.addLocalOnlyConnectionFailureListener({ main.post(it) }) { _, reason ->
                failure = reason
                failureAt = SystemClock.elapsedRealtime()
                // The reason can come after the request has already ended.
                if (callback == null && pairing != null && failureAt - unavailableAt < VERDICT_MS) settle(verdict(reason))
            }
        } catch (_: Exception) { }
    }

    /** Once a second while a panel is wanted: the things no callback tells. */
    private fun watch() {
        if (watching) return
        watching = true
        main.postDelayed(object : Runnable {
            override fun run() {
                if (pairing == null) { watching = false; return }
                check()
                if (pairing == null) { watching = false; return }
                main.postDelayed(this, 1000)
            }
        }, 1000)
    }

    private fun check() {
        if (state == WifiState.Joined && Session.source == Source.Panel && Session.link.refused) {
            // The panel does not know this phone's pairing key.
            problem = if (typed) "The pairing key did not match. Enter it again." else "This panel has a new code. Scan it again."
            prefs().edit().remove("joined").apply()
            Session.forgetPanel()
            leave()
            LinkService.sync(context)
            return
        }
        // The display has left the panel (Stop): let the network go.
        if (state == WifiState.Joined && Session.source != Source.Panel) leave()
    }
}
