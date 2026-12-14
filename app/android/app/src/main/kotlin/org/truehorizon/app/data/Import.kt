package org.truehorizon.app.data

import android.content.Context
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.provider.DocumentsContract
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import org.truehorizon.app.Session
import org.truehorizon.app.Source
import org.truehorizon.app.nat.Native
import java.io.File

/**
 * Bringing the owner's data packs into the app.
 *
 * The app downloads nothing from the internet. The packs are built on the owner's own computer
 * from sources whose licences allow the owner's own use and forbid passing them on, so there is no
 * server to fetch them from and there must never be one. The owner brings a pack over by cable,
 * card or any other file source, chooses it with the phone's own file chooser, and the app copies
 * it into its own private storage (filesDir/packs), which is never backed up or shared. The small
 * packs also come from the owner's own paired panel, over its own network (PanelPacks.kt), and the
 * ground chunk by chunk as it is needed (link/GroundStream.kt): still the owner's devices and no
 * one else's.
 *
 * A file is taken for what it is, not for its name: the first bytes say which pack it is, and a
 * file that is none of them is refused before anything is copied.
 */
object Import {
    /**
     * What the page draws. It is made when the page first reads it, on the main thread, and only
     * ever changed there. Loading (below) runs on a background thread and may be the first thing
     * the app does with this object, so it must not make or touch any of this.
     */
    private object Shown {
        var serial by mutableIntStateOf(0)
        var busy by mutableStateOf(false)
        var progress by mutableStateOf<String?>(null)
        var outcome by mutableStateOf<String?>(null)
        var failed by mutableStateOf(false)
    }

    /** Goes up when a pack has been added or removed. Read it in a composable to draw the packs as they are. */
    var serial: Int get() = Shown.serial; private set(v) { Shown.serial = v }
    /** True while a copy is under way. */
    var busy: Boolean get() = Shown.busy; private set(v) { Shown.busy = v }
    /** The copy under way, in plain words ("Copying terrain. 40 of 310 MB"), or null. */
    var progress: String? get() = Shown.progress; private set(v) { Shown.progress = v }
    /** What became of the last import, in plain words, or null. */
    var outcome: String? get() = Shown.outcome; private set(v) { Shown.outcome = v }
    /** True when `outcome` says something went wrong. */
    var failed: Boolean get() = Shown.failed; private set(v) { Shown.failed = v }

    /**
     * Called, on a background thread, when the terrain the outside view should draw has changed
     * because a region was added or removed while the panel is the source. Set once at start.
     */
    @Volatile var onRegion: (() -> Unit)? = null

    private val main = Handler(Looper.getMainLooper())
    private val loading = Any()
    /** Which file of each pack the panel's code was last given (its size and date), so a reconnect does not read 300 MB again. */
    private val held = HashMap<Pack, Long>()

    // ---- Where the packs are kept ----------------------------------------------------------------
    /** The folder the packs are in. The approach pack is at <root>/approach/approaches.bin, as on the panel's card. */
    fun root(context: Context): File = File(context.filesDir, "packs")

    fun file(context: Context, pack: Pack): File = when (pack) {
        Pack.Terrain -> File(root(context), "terrain.bin")
        Pack.Airspace -> File(root(context), "airspace.bin")
        Pack.Approaches -> File(root(context), "approach/approaches.bin")
        Pack.Runways -> File(root(context), "terrain/runways.bin")
        Pack.Obstacles -> File(root(context), "terrain/obstacles.bin")
    }

    fun present(context: Context, pack: Pack): Boolean = file(context, pack).isFile

    /** A pack's size and date in plain words ("310 MB, dated 3 December 2026"), or null when there is none. */
    fun describe(context: Context, pack: Pack): String? {
        val f = file(context, pack)
        if (!f.isFile) return null
        return "${PackFormat.amount(f.length())}, dated ${PackFormat.day(f.lastModified())}"
    }

    fun remove(context: Context, pack: Pack) {
        file(context, pack).delete()
        outcome = "${pack.title} removed."
        failed = false
        serial++
        // Terrain, runways and obstacles go from the view at once. Airspace and approaches already loaded stay until the app next starts.
        if (Session.source == Source.Panel && (pack == Pack.Terrain || pack == Pack.Runways || pack == Pack.Obstacles)) {
            Thread({
                synchronized(loading) {
                    held.remove(pack)
                    when (pack) {
                        Pack.Terrain -> Native.clearRegion()
                        Pack.Runways -> Native.loadTables(EMPTY_RUNWAYS, null)
                        else -> Native.loadTables(null, EMPTY_OBSTACLES)
                    }
                }
                onRegion?.invoke()
            }, "th-import").start()
        }
    }

    // ---- Loading -----------------------------------------------------------------------------------
    /**
     * Loads whatever packs are present, through the panel's own code in the app. It reads whole
     * files: call it on a background thread. A pack that is already loaded is not read again, so
     * this costs nothing on a reconnect. True when a terrain region, the runways or the obstacles
     * were loaded by this call: the outside view must then be told its terrain has changed.
     */
    fun loadAll(context: Context = Session.context): Boolean = synchronized(loading) {
        fun fresh(pack: Pack, load: (File) -> Boolean): Boolean {
            val f = file(context, pack)
            if (!f.isFile) return false
            val stamp = f.length() * 31 + f.lastModified()
            if (held[pack] == stamp) return false
            val ok = try {
                load(f)
            } catch (_: Exception) {
                false
            } catch (_: OutOfMemoryError) {
                // A region larger than the phone will give one app. The display flies without it.
                false
            }
            // A file the panel's code would not take is not read again either: it will not take it the next time.
            held[pack] = stamp
            return ok
        }
        val region = fresh(Pack.Terrain) { Native.loadRegion(PackFormat.unzip(it)) >= 0 }
        fresh(Pack.Airspace) { Native.loadAirspace(it.readBytes()) >= 0 }
        fresh(Pack.Approaches) { Native.loadApproaches(root(context).path) >= 0 }
        val runways = fresh(Pack.Runways) { Native.loadTables(it.readBytes(), null) }
        val obstacles = fresh(Pack.Obstacles) { Native.loadTables(null, it.readBytes()) }
        region || runways || obstacles
    }

    /** A table of no records, to put in the place of one removed. */
    private val EMPTY_RUNWAYS = table("GNCR")
    private val EMPTY_OBSTACLES = table("GNCO")
    private fun table(magic: String) = ByteArray(16).also { magic.toByteArray(Charsets.ISO_8859_1).copyInto(it); it[4] = 1 }

    // ---- Packs fetched from the panel (PanelPacks.kt) ------------------------------------------------
    /** What became of a fetch, for the page's one line of words. Null clears it. Main thread. */
    internal fun said(words: String?, wrong: Boolean) {
        outcome = words
        failed = wrong
        serial++
    }

    /**
     * A pack fetched from the panel is in its place (call on a background thread). It is used at
     * once when a panel is being flown, as one brought in by hand is, and then `words` is said.
     */
    internal fun took(words: String, then: () -> Unit) {
        if (Session.source == Source.Panel) {
            try { if (loadAll(Session.context)) onRegion?.invoke() } catch (_: Throwable) { }
        }
        post { then(); said(words, false) }
    }

    // ---- Bringing a pack in --------------------------------------------------------------------------
    /** Copies the file the owner chose (ACTION_OPEN_DOCUMENT), if it is a pack. */
    fun addFile(context: Context, uri: Uri) {
        val app = context.applicationContext
        work {
            val source = describeDocument(app, uri)
            when (val kind = kindAt(app, uri)) {
                PackFormat.Kind.Terrain, PackFormat.Kind.Airspace, PackFormat.Kind.Approaches, PackFormat.Kind.Runways, PackFormat.Kind.Obstacles -> {
                    val pack = kind.pack!!
                    copy(app, uri, source, pack)
                    done("${pack.title} added: ${PackFormat.amount(file(app, pack).length())}.")
                }
                PackFormat.Kind.StorePiece -> fail("That file is one piece of the panel's terrain store. The app takes its ground from the panel itself, or a region file cut from the store.")
                PackFormat.Kind.Unknown -> fail("That file is not a True Horizon pack.")
            }
        }
    }

    /**
     * Copies every pack found in the folder the owner chose (ACTION_OPEN_DOCUMENT_TREE), and in
     * the folders inside it: a card or a folder laid out as the panel's card is brings all three
     * at once. Of several terrain regions the newest is taken.
     */
    fun addFolder(context: Context, tree: Uri) {
        val app = context.applicationContext
        work {
            post { progress = "Looking in the folder." }
            val found = HashMap<Pack, Document>()
            var store = false
            var looked = 0
            fun walk(id: String, depth: Int) {
                val children = children(app, tree, id)
                // The panel's whole terrain store: thousands of pieces under folders named by number.
                if (children.any { !it.folder && it.name.equals("info.txt", true) } && children.any { it.folder && it.name.all(Char::isDigit) }) store = true
                for (c in children) {
                    if (c.folder) {
                        if (depth < 2 && !c.name.all(Char::isDigit)) walk(c.id, depth + 1)
                    } else if (c.name.endsWith(".bin", true) && c.size >= 12 && looked < 64 && !c.name.equals("files.bin", true)) {
                        looked++
                        val uri = DocumentsContract.buildDocumentUriUsingTree(tree, c.id)
                        val pack = kindAt(app, uri).pack ?: continue
                        val have = found[pack]
                        if (have == null || c.modified > have.modified) found[pack] = c.copy(uri = uri)
                    }
                }
            }
            walk(DocumentsContract.getTreeDocumentId(tree), 0)
            if (found.isEmpty()) {
                fail(if (store) "That folder is the panel's whole terrain store. The app takes its ground from the panel itself, or a region file cut from the store."
                     else "No True Horizon pack was found in that folder.")
                return@work
            }
            val added = ArrayList<String>()
            for (pack in Pack.entries) {
                val d = found[pack] ?: continue
                copy(app, d.uri!!, d, pack)
                added.add(pack.word)
            }
            done("Added " + PackFormat.listed(added) + ".")
        }
    }

    private fun work(job: () -> Unit) {
        if (busy) return
        busy = true
        outcome = null
        failed = false
        Thread({
            try {
                job()
            } catch (e: NoRoom) {
                fail("Not enough room on this phone. The pack is ${PackFormat.amount(e.bytes)}.")
            } catch (_: Damaged) {
                fail("That airspace store is damaged: it does not match its own checksum. Nothing was changed.")
            } catch (_: Exception) {
                fail("The copy did not finish. Nothing was changed.")
            } finally {
                // A pack brought in while the panel is being flown is used at once.
                if (Session.source == Source.Panel) {
                    try { if (loadAll(Session.context)) onRegion?.invoke() } catch (_: Throwable) { }
                }
                post { busy = false; progress = null; serial++ }
            }
        }, "th-import").start()
    }

    private fun post(change: () -> Unit) { main.post(change) }
    private fun done(words: String) = post { outcome = words; failed = false }
    private fun fail(words: String) = post { outcome = words; failed = true }

    private class NoRoom(val bytes: Long) : Exception()
    /** An airspace store that does not match its own checksum. */
    private class Damaged : Exception()

    private data class Document(val id: String, val name: String, val folder: Boolean, val size: Long, val modified: Long, val uri: Uri? = null)

    private fun describeDocument(context: Context, uri: Uri): Document {
        var name = ""
        var size = -1L
        var modified = 0L
        context.contentResolver.query(uri, null, null, null, null)?.use { c ->
            if (c.moveToFirst()) {
                c.getColumnIndex(DocumentsContract.Document.COLUMN_DISPLAY_NAME).let { if (it >= 0 && !c.isNull(it)) name = c.getString(it) }
                c.getColumnIndex(DocumentsContract.Document.COLUMN_SIZE).let { if (it >= 0 && !c.isNull(it)) size = c.getLong(it) }
                c.getColumnIndex(DocumentsContract.Document.COLUMN_LAST_MODIFIED).let { if (it >= 0 && !c.isNull(it)) modified = c.getLong(it) }
            }
        }
        return Document("", name, false, size, modified, uri)
    }

    private fun children(context: Context, tree: Uri, id: String): List<Document> {
        val out = ArrayList<Document>()
        val columns = arrayOf(DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME,
            DocumentsContract.Document.COLUMN_MIME_TYPE, DocumentsContract.Document.COLUMN_SIZE, DocumentsContract.Document.COLUMN_LAST_MODIFIED)
        context.contentResolver.query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, id), columns, null, null, null)?.use { c ->
            while (c.moveToNext()) {
                out.add(Document(c.getString(0), c.getString(1) ?: "", c.getString(2) == DocumentsContract.Document.MIME_TYPE_DIR,
                    if (c.isNull(3)) 0 else c.getLong(3), if (c.isNull(4)) 0 else c.getLong(4)))
            }
        }
        return out
    }

    private fun kindAt(context: Context, uri: Uri): PackFormat.Kind =
        context.contentResolver.openInputStream(uri)?.use { PackFormat.kindOf(it) } ?: PackFormat.Kind.Unknown

    /** Copies to a file beside the pack's place and swaps it in when it is whole: a copy that stops half-way changes nothing. */
    private fun copy(context: Context, uri: Uri, source: Document, pack: Pack) {
        val to = file(context, pack)
        to.parentFile?.mkdirs()
        val part = File(to.path + ".part")
        val total = source.size
        if (total > 0 && root(context).usableSpace < total + (16L shl 20)) throw NoRoom(total)
        try {
            var copied = 0L
            var saidAt = 0L
            context.contentResolver.openInputStream(uri)!!.use { from ->
                part.outputStream().use { out ->
                    val buffer = ByteArray(1 shl 16)
                    while (true) {
                        val n = from.read(buffer)
                        if (n < 0) break
                        out.write(buffer, 0, n)
                        copied += n
                        val now = SystemClock.elapsedRealtime()
                        if (now - saidAt >= 250) {
                            saidAt = now
                            val words = "Copying ${pack.word}. " + if (total > 0) "${PackFormat.amountOf(copied, total)} of ${PackFormat.amount(total)}" else PackFormat.amount(copied)
                            post { progress = words }
                        }
                    }
                    out.fd.sync()
                }
            }
            if (total > 0 && copied != total) throw IllegalStateException("short copy")
            // The whole file once more, as it now is on the phone, before it replaces the last one.
            if (part.inputStream().use { PackFormat.kindOf(it) }.pack != pack) throw IllegalStateException("not the pack it was")
            // An airspace store is held to its own checksum: one damaged on its way here never replaces a good one.
            if (pack == Pack.Airspace && PackFormat.airspaceSeal(part) == PackFormat.Seal.Broken) throw Damaged()
            if (source.modified > 0) part.setLastModified(source.modified)
            if (!part.renameTo(to)) throw IllegalStateException("could not be put in place")
        } finally {
            part.delete()
        }
    }
}
