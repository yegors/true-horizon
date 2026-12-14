package org.truehorizon.app.diag

import android.app.ActivityManager
import android.app.ApplicationExitInfo
import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import org.truehorizon.app.Session
import java.io.File
import java.io.InputStream
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * How the app last ended when it was not asked to: a crash, a crash in the native code, the
 * phone saying it was not responding, or the phone ending it for memory. Kept in the app's own
 * storage, the last few, so the next start can show the last one and the pilot can send it on.
 *
 * Two sources: Android's own record of how each run ended (ActivityManager's historical exit
 * reasons, with the tombstone of a native crash and the traces of a "not responding"), read at
 * each start; and, for a crash in the app's Kotlin code, the stack written down by the app itself
 * the moment before Android ends it.
 *
 * Nothing leaves the phone unless the pilot shares it.
 */
object ExitLog {
    /** One run that ended badly. `text` is the whole report, as shared. */
    class Exit(val at: Long, val headline: String, val text: String)

    private const val KEEP = 5
    private const val JAVA = "java-crash.txt"
    private var context: Context? = null
    private val main = Handler(Looper.getMainLooper())

    /**
     * Call first thing at the start (Session.begin). Saves the uncaught exception handler's stack,
     * reads how the runs before this one ended, and keeps a short line of what the app is doing
     * where Android will hand it back with the next exit.
     */
    fun begin(app: Context) {
        if (context != null) return
        val c = app.applicationContext
        context = c
        catchCrashes(c)
        // Off the main thread: a tombstone can be a few hundred kilobytes.
        Thread({ try { collect(c) } catch (_: Throwable) { } }, "th-exits").start()
        main.postDelayed(object : Runnable {
            override fun run() { summarise(c); main.postDelayed(this, 2000) }
        }, 2000)
    }

    /** The last few, newest first. */
    fun exits(): List<Exit> {
        val dir = folder(context ?: return emptyList())
        return (dir.listFiles { f -> f.name.startsWith("exit-") } ?: emptyArray())
            .sortedByDescending { it.name }
            .mapNotNull { f ->
                try {
                    val text = f.readText()
                    Exit(f.name.removePrefix("exit-").removeSuffix(".txt").toLongOrNull() ?: f.lastModified(), text.lineSequence().first(), text)
                } catch (_: Exception) { null }
            }
    }

    /** Forgets them all. */
    fun clear() {
        val c = context ?: return
        folder(c).listFiles()?.forEach { it.delete() }
    }

    private fun folder(c: Context) = File(c.filesDir, "exits").apply { mkdirs() }

    // ---- A crash in the app's own code -------------------------------------------------------------
    private fun catchCrashes(c: Context) {
        val before = Thread.getDefaultUncaughtExceptionHandler()
        Thread.setDefaultUncaughtExceptionHandler { thread, e ->
            try {
                File(folder(c), JAVA).writeText(
                    "${System.currentTimeMillis()}\n" +
                        "Thread: ${thread.name}\n\n" +
                        e.stackTraceToString().take(24000))
            } catch (_: Throwable) { }
            // Android's own handler then reports it and ends the app, as before.
            before?.uncaughtException(thread, e)
        }
    }

    // ---- Android's record of each run --------------------------------------------------------------
    private fun collect(c: Context) {
        val am = c.getSystemService(ActivityManager::class.java) ?: return
        val prefs = c.getSharedPreferences("exits", Context.MODE_PRIVATE)
        val seen = prefs.getLong("seen", 0L)
        val infos = am.getHistoricalProcessExitReasons(c.packageName, 0, 16)
        val java = File(folder(c), JAVA)
        var newest = seen
        for (info in infos.sortedBy { it.timestamp }) {
            if (info.timestamp <= seen) continue
            newest = maxOf(newest, info.timestamp)
            val kind = kind(info.reason) ?: continue
            val text = StringBuilder()
            text.append(headline(info, kind)).append('\n')
            text.append("When: ").append(stamp(info.timestamp)).append('\n')
            text.append("Read by: ").append(version(c)).append(" on Android ").append(Build.VERSION.RELEASE)
                .append(" (API ").append(Build.VERSION.SDK_INT).append("), ")
                .append(Build.MANUFACTURER).append(' ').append(Build.MODEL).append('\n')
            text.append("Android says: ").append(reasonName(info.reason))
            if (info.status != 0) text.append(", status ").append(info.status)
            if (!info.description.isNullOrBlank()) text.append(", ").append(info.description)
            text.append('\n')
            if (info.pss > 0) text.append("Memory: ").append(info.pss / 1024).append(" MB in use, ").append(info.rss / 1024).append(" MB resident\n")
            info.processStateSummary?.let { text.append("Doing: ").append(String(it, Charsets.UTF_8)).append('\n') }
            text.append('\n')
            when (info.reason) {
                ApplicationExitInfo.REASON_CRASH -> {
                    // The stack the app wrote down itself, when it is this crash's.
                    val saved = try { if (java.isFile) java.readText() else null } catch (_: Exception) { null }
                    val savedAt = saved?.lineSequence()?.first()?.toLongOrNull() ?: 0L
                    if (saved != null && kotlin.math.abs(savedAt - info.timestamp) < 60000) text.append(saved.substringAfter('\n'))
                    else text.append("(No stack was saved for this crash.)\n")
                }
                ApplicationExitInfo.REASON_CRASH_NATIVE -> {
                    val tombstone = read(info, 4 shl 20)
                    text.append(if (tombstone != null) Tombstone.describe(tombstone) else "(Android kept no tombstone for this crash.)\n")
                }
                ApplicationExitInfo.REASON_ANR -> {
                    val traces = read(info, 256 shl 10)
                    text.append(if (traces != null) mainThread(String(traces, Charsets.UTF_8)) else "(Android kept no traces.)\n")
                }
                else -> { }
            }
            File(folder(c), "exit-${info.timestamp}.txt").writeText(text.toString())
        }
        if (java.isFile) java.delete()
        prefs.edit().putLong("seen", newest).apply()
        // Only the last few are kept.
        (folder(c).listFiles { f -> f.name.startsWith("exit-") } ?: emptyArray())
            .sortedByDescending { it.name }.drop(KEEP).forEach { it.delete() }
    }

    /** The kinds of ending worth telling the pilot about, in plain words. Null for the ordinary ones (closed, updated). */
    private fun kind(reason: Int): String? = when (reason) {
        ApplicationExitInfo.REASON_CRASH -> "The app stopped: a fault in its code"
        ApplicationExitInfo.REASON_CRASH_NATIVE -> "The app stopped: a fault in its native code"
        ApplicationExitInfo.REASON_ANR -> "The app stopped: it was not responding"
        ApplicationExitInfo.REASON_LOW_MEMORY -> "Android ended the app: the phone was short of memory"
        ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE -> "Android ended the app: it was using too much of the phone"
        ApplicationExitInfo.REASON_INITIALIZATION_FAILURE -> "The app could not start"
        ApplicationExitInfo.REASON_SIGNALED -> "Android ended the app"
        else -> null
    }

    private fun headline(info: ApplicationExitInfo, kind: String): String =
        "$kind (${SimpleDateFormat("d MMM HH:mm", Locale.UK).format(Date(info.timestamp))})"

    private fun reasonName(reason: Int): String = when (reason) {
        ApplicationExitInfo.REASON_CRASH -> "CRASH"
        ApplicationExitInfo.REASON_CRASH_NATIVE -> "CRASH_NATIVE"
        ApplicationExitInfo.REASON_ANR -> "ANR"
        ApplicationExitInfo.REASON_LOW_MEMORY -> "LOW_MEMORY"
        ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE -> "EXCESSIVE_RESOURCE_USAGE"
        ApplicationExitInfo.REASON_INITIALIZATION_FAILURE -> "INITIALIZATION_FAILURE"
        ApplicationExitInfo.REASON_SIGNALED -> "SIGNALED"
        else -> "reason $reason"
    }

    private fun read(info: ApplicationExitInfo, most: Int): ByteArray? = try {
        info.traceInputStream?.use { readUpTo(it, most) }
    } catch (_: Exception) { null }

    private fun readUpTo(input: InputStream, most: Int): ByteArray {
        val out = java.io.ByteArrayOutputStream()
        val buffer = ByteArray(16384)
        while (out.size() < most) {
            val n = input.read(buffer, 0, minOf(buffer.size, most - out.size()))
            if (n < 0) break
            out.write(buffer, 0, n)
        }
        return out.toByteArray()
    }

    /** From an ANR's traces: the main thread's stack, which is what was stuck. */
    private fun mainThread(traces: String): String {
        val at = traces.indexOf("\"main\"")
        if (at < 0) return traces.take(12000)
        val end = traces.indexOf("\n\n", at).let { if (it < 0) traces.length else it }
        return traces.substring(at, end).take(12000) + "\n"
    }

    private fun stamp(ms: Long) = SimpleDateFormat("yyyy-MM-dd HH:mm:ss Z", Locale.UK).format(Date(ms))

    private fun version(c: Context): String = try {
        val p = c.packageManager.getPackageInfo(c.packageName, 0)
        "True Horizon ${p.versionName} (${p.longVersionCode})"
    } catch (_: Exception) { "True Horizon" }

    // ---- What the app is doing, for the next exit's record ----------------------------------------
    private var summary = ""

    /** A short line Android keeps with the process and gives back with its exit record (at most 128 bytes). */
    private fun summarise(c: Context) {
        val now = doing()
        if (now == summary) return
        summary = now
        try {
            val bytes = now.toByteArray(Charsets.UTF_8)
            c.getSystemService(ActivityManager::class.java)?.setProcessStateSummary(bytes.copyOf(minOf(128, bytes.size)))
        } catch (_: Exception) { }
    }

    private fun doing(): String = try {
        "${Session.source}, page ${Session.page}, link ${Session.linkState}"
    } catch (_: Throwable) { "" }
}
