package org.truehorizon.app.diag

import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.ByteArrayOutputStream

/**
 * A tombstone written field by field as Android's debuggerd writes one (tombstone.proto), read
 * back into the lines that say where and why. The field numbers are the ones a real tombstone
 * from the emulator was read with.
 */
class TombstoneTest {
    private class Proto {
        val out = ByteArrayOutputStream()
        private fun varint(v: Long) { var x = v; while (x and 0x7fL.inv() != 0L) { out.write(((x and 0x7f) or 0x80).toInt()); x = x ushr 7 }; out.write(x.toInt()) }
        fun int(n: Int, v: Long) = apply { varint((n shl 3).toLong()); varint(v) }
        fun bytes(n: Int, b: ByteArray) = apply { varint(((n shl 3) or 2).toLong()); varint(b.size.toLong()); out.write(b) }
        fun text(n: Int, s: String) = bytes(n, s.toByteArray())
        fun message(n: Int, m: Proto) = bytes(n, m.out.toByteArray())
    }

    @Test
    fun readsSignalAbortAndBacktrace() {
        val frame = Proto().int(1, 0x7b940).text(4, "abort").int(5, 160).text(6, "/apex/com.android.runtime/lib64/bionic/libc.so")
        val frame2 = Proto().int(1, 0x2f7798).text(4, "Java_org_truehorizon_app_nat_Native_loadRegion").int(5, 712).text(6, "/data/app/x/base.apk!libth.so")
        val thread = Proto().int(1, 6842).text(2, "th-source").message(4, frame).message(4, frame2)
        val other = Proto().int(1, 6580).text(2, "truehorizon.app")
        val log = Proto().text(1, "12-09 15:07:24.466").int(2, 6580).int(3, 6842).int(4, 6).text(5, "libc++abi").text(6, "terminating")
        val tombstone = Proto()
            .int(5, 6580).int(6, 6842)
            .message(10, Proto().int(1, 6).text(2, "SIGABRT").int(3, -1).text(4, "SI_QUEUE"))
            .text(14, "terminating")
            .message(16, Proto().int(1, 6580).message(2, other))
            .message(16, Proto().int(1, 6842).message(2, thread))
            .message(18, Proto().text(1, "main").message(2, log))
        val text = Tombstone.describe(tombstone.out.toByteArray())
        assertTrue(text, text.contains("Signal 6 (SIGABRT)"))
        assertTrue(text, text.contains("Abort message: terminating"))
        assertTrue(text, text.contains("Thread: 6842 \"th-source\""))
        assertTrue(text, text.contains("libc.so (abort+160)"))
        assertTrue(text, text.contains("base.apk!libth.so (Java_org_truehorizon_app_nat_Native_loadRegion+712)"))
        assertTrue(text, text.contains("E libc++abi: terminating"))
    }

    @Test
    fun keepsTheTextOfWhatItCannotRead() {
        val text = Tombstone.describe(byteArrayOf(0x0a, 0x7f) + "Abort message: broken".toByteArray())
        assertTrue(text, text.contains("Abort message: broken"))
    }
}
