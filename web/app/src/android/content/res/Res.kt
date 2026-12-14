@file:Suppress("unused")
package android.content.res

import android.util.DisplayMetrics

class Resources(val displayMetrics: DisplayMetrics)

/** The app's assets the display reads, handed over by the page before it starts. */
class AssetManager(private val files: Map<String, ByteArray>) {
    fun open(name: String): InputStream = InputStream(files[name] ?: throw IllegalStateException("no asset $name"))
    fun has(name: String) = name in files
}

class InputStream(private val bytes: ByteArray) : AutoCloseable {
    fun readBytes(): ByteArray = bytes
    override fun close() {}
}
