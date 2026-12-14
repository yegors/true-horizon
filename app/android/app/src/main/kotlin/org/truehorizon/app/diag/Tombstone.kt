package org.truehorizon.app.diag

/**
 * A native crash's tombstone, as Android hands it back (ApplicationExitInfo.getTraceInputStream
 * for REASON_CRASH_NATIVE): a protocol buffer, AOSP's system/core/debuggerd/proto/tombstone.proto.
 * Only what says where and why is read: the signal, the abort message, the crashing thread's
 * backtrace, and the app's last lines of log. Text in the same shape as logcat's.
 */
object Tombstone {
    fun describe(bytes: ByteArray): String = try {
        read(bytes)
    } catch (_: Exception) {
        // Not the shape expected: the readable strings in it still say most of it.
        "(The tombstone could not be read in full. Its text:)\n" + strings(bytes)
    }

    private fun read(bytes: ByteArray): String {
        val top = fields(bytes)
        val tid = top.int(6)
        val out = StringBuilder()
        top.message(10)?.let { s ->
            val signal = fields(s)
            out.append("Signal ").append(signal.int(1)).append(" (").append(signal.text(2)).append("), code ")
                .append(signal.int(3)).append(" (").append(signal.text(4)).append(')')
            if (signal.int(8) != 0L) out.append(", fault address 0x").append(java.lang.Long.toHexString(signal.int(9)))
            out.append('\n')
        }
        top.text(14).takeIf { it.isNotEmpty() }?.let { out.append("Abort message: ").append(it).append('\n') }
        for (cause in top.all(15)) fields(cause).text(1).takeIf { it.isNotEmpty() }?.let { out.append("Cause: ").append(it).append('\n') }
        // The threads are a map from id to thread: the crashing one is `tid`.
        var crashing: Fields? = null
        for (entry in top.all(16)) {
            val e = fields(entry)
            val thread = e.message(2)?.let { fields(it) } ?: continue
            if (e.int(1) == tid || thread.int(1) == tid) { crashing = thread; break }
        }
        crashing?.let { t ->
            out.append("Thread: ").append(t.int(1)).append(" \"").append(t.text(2)).append("\"\n")
            out.append("Backtrace:\n")
            t.all(4).take(48).forEachIndexed { i, frame ->
                val f = fields(frame)
                out.append(String.format(java.util.Locale.US, "  #%02d pc %016x  ", i, f.int(1)))
                out.append(f.text(6).substringAfterLast('/'))
                val name = f.text(4)
                if (name.isNotEmpty()) out.append(" (").append(name).append('+').append(f.int(5)).append(')')
                out.append('\n')
            }
        }
        // The process's own last lines of log, which Android puts in the tombstone.
        for (buffer in top.all(18)) {
            val b = fields(buffer)
            val lines = b.all(2)
            if (lines.isEmpty()) continue
            out.append("\nLast log lines (").append(b.text(1)).append("):\n")
            for (line in lines.takeLast(40)) {
                val m = fields(line)
                out.append(m.text(1)).append(' ').append(m.int(3)).append(' ')
                    .append("VDIWEF".getOrElse((m.int(4) - 2).toInt()) { '?' }).append(' ')
                    .append(m.text(5)).append(": ").append(m.text(6).trimEnd()).append('\n')
            }
        }
        if (out.isEmpty()) error("nothing read")
        return out.toString()
    }

    // ---- A protocol buffer, just enough of one ------------------------------------------------------
    /** Each field number with the values it has: a Long for numbers, a ByteArray for lengths. */
    private class Fields(val values: Map<Int, List<Any>>) {
        fun int(n: Int): Long = values[n]?.firstOrNull() as? Long ?: 0L
        fun text(n: Int): String = (values[n]?.firstOrNull() as? ByteArray)?.let { String(it, Charsets.UTF_8) } ?: ""
        fun message(n: Int): ByteArray? = values[n]?.firstOrNull() as? ByteArray
        fun all(n: Int): List<ByteArray> = values[n]?.filterIsInstance<ByteArray>() ?: emptyList()
    }

    private fun fields(b: ByteArray): Fields {
        val map = HashMap<Int, MutableList<Any>>()
        var i = 0
        fun varint(): Long {
            var v = 0L; var shift = 0
            while (true) {
                val x = b[i++].toInt() and 0xff
                v = v or ((x and 0x7f).toLong() shl shift)
                if (x < 0x80) return v
                shift += 7
                if (shift > 63) error("varint")
            }
        }
        while (i < b.size) {
            val key = varint()
            val n = (key ushr 3).toInt(); val wire = (key and 7).toInt()
            val v: Any = when (wire) {
                0 -> varint()
                1 -> { var v = 0L; for (k in 0 until 8) v = v or ((b[i + k].toLong() and 0xff) shl (8 * k)); i += 8; v }
                2 -> { val len = varint().toInt(); if (len < 0 || i + len > b.size) error("length"); b.copyOfRange(i, i + len).also { i += len } }
                5 -> { var v = 0L; for (k in 0 until 4) v = v or ((b[i + k].toLong() and 0xff) shl (8 * k)); i += 4; v }
                else -> error("wire type $wire")
            }
            map.getOrPut(n) { ArrayList() }.add(v)
        }
        return Fields(map)
    }

    /** The runs of readable text, as `strings` would print them. */
    private fun strings(b: ByteArray): String {
        val out = StringBuilder()
        val run = StringBuilder()
        for (x in b) {
            val c = x.toInt() and 0xff
            if (c in 0x20..0x7e) run.append(c.toChar())
            else { if (run.length >= 6) out.append(run).append('\n'); run.setLength(0) }
            if (out.length > 16000) break
        }
        if (run.length >= 6) out.append(run).append('\n')
        return out.toString()
    }
}
