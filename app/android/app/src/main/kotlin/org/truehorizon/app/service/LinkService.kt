package org.truehorizon.app.service

import android.Manifest
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import org.truehorizon.app.MainActivity
import org.truehorizon.app.R
import org.truehorizon.app.Session
import org.truehorizon.app.Source
import org.truehorizon.app.link.LinkState

/**
 * Keeps the app alive while it has something to show, so that Android does not end the link to
 * the panel when the screen briefly shows something else. It runs while the app is linked to a
 * panel, shows one quiet line that says so, and stops itself when there is no panel. It also lets
 * the phone join the panel's network again while the app is not on the screen (see net/PanelWifi.kt).
 */
class LinkService : Service() {
    private val main = Handler(Looper.getMainLooper())
    private var shown = ""

    private val look = object : Runnable {
        override fun run() {
            val words = words()
            if (words == null) {
                stopForeground(STOP_FOREGROUND_REMOVE)
                stopSelf()
                return
            }
            if (words != shown) {
                shown = words
                getSystemService(NotificationManager::class.java).notify(ID, notification(words))
            }
            main.postDelayed(this, 1000)
        }
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        Session.begin(this)
        // Android requires the notification at once, whatever happens next.
        val words = words()
        shown = words ?: ""
        try {
            startForeground(ID, notification(words ?: "True Horizon"), ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE)
        } catch (_: Exception) {
            // Android would not allow it (the app is not on the screen): there is nothing to keep.
            stopSelf()
            return START_NOT_STICKY
        }
        running = true
        main.removeCallbacks(look)
        main.post(look)
        // If Android ends the app there is no link left to keep: do not start again by itself.
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        main.removeCallbacks(look)
        running = false
        super.onDestroy()
    }

    /** What the line says, honestly: connected only when the panel is answering. Null when there is nothing to keep. */
    private fun words(): String? = when (Session.source) {
        Source.None -> null
        Source.Panel -> if (Session.linkState == LinkState.Connected) "True Horizon is connected to the panel" else "True Horizon is looking for the panel"
    }

    private fun notification(words: String): Notification {
        val manager = getSystemService(NotificationManager::class.java)
        if (manager.getNotificationChannel(CHANNEL) == null) {
            // Low importance: no sound, no buzz, no pop-up. One steady line.
            manager.createNotificationChannel(NotificationChannel(CHANNEL, "Link to the panel", NotificationManager.IMPORTANCE_LOW).apply {
                description = "Shown while True Horizon is connected, so the phone keeps the link."
                setShowBadge(false)
            })
        }
        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
        return Notification.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_stat_link)
            .setContentTitle(words)
            .setContentIntent(open)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setShowWhen(false)
            .setCategory(Notification.CATEGORY_SERVICE)
            .setForegroundServiceBehavior(Notification.FOREGROUND_SERVICE_IMMEDIATE)
            .build()
    }

    companion object {
        private const val ID = 1
        private const val CHANNEL = "link"
        @Volatile private var running = false

        /**
         * Starts the service when a source is active and it is not running. It stops itself when
         * there is no source. Call it after anything that changes Session.source, while the app is
         * on the screen: Android does not let an app start this from the background.
         */
        fun sync(context: Context) {
            if (Session.source == Source.None || running) return
            try {
                context.startForegroundService(Intent(context, LinkService::class.java))
            } catch (_: Exception) {
                // Not allowed just now. The next call tries again.
            }
        }

        /** True when the phone's owner has not been asked yet whether the line may be shown. Ask once, when a panel first connects. */
        fun shouldAskToNotify(context: Context): Boolean =
            context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED &&
                !prefs(context).getBoolean("asked", false)

        /** Remembers that the owner has been asked: the app does not ask twice. */
        fun askedToNotify(context: Context) {
            prefs(context).edit().putBoolean("asked", true).apply()
        }

        private fun prefs(context: Context) = context.getSharedPreferences("link-service", Context.MODE_PRIVATE)
    }
}
