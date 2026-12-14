// What a JVM file of org.truehorizon.app.world sees without an import: java.lang's names and Kotlin/JVM's
// own. The same in every app package (see ../jvm/Jvm.kt).
@file:Suppress("unused", "NOTHING_TO_INLINE")
package org.truehorizon.app.world

internal typealias Math = org.truehorizon.web.jvm.JMath
internal typealias System = org.truehorizon.web.jvm.JSystem
internal typealias Thread = org.truehorizon.web.jvm.JThread
internal typealias InterruptedException = org.truehorizon.web.jvm.InterruptedException
internal typealias Runnable = org.truehorizon.web.jvm.Runnable
internal typealias Charsets = org.truehorizon.web.jvm.Charsets
internal typealias JvmField = org.truehorizon.web.jvm.JvmField
internal typealias JvmStatic = org.truehorizon.web.jvm.JvmStatic
internal typealias Volatile = org.truehorizon.web.jvm.Volatile
internal typealias Object = Any

internal inline fun <R> synchronized(@Suppress("UNUSED_PARAMETER") lock: Any, block: () -> R): R = block()
internal inline fun String(chars: CharArray): String = chars.concatToString()
internal inline fun String(chars: CharArray, offset: Int, length: Int): String = chars.concatToString(offset, offset + length)
internal inline fun String(bytes: ByteArray, offset: Int, length: Int, @Suppress("UNUSED_PARAMETER") charset: org.truehorizon.web.jvm.Charset): String =
    bytes.decodeToString(offset, offset + length)
internal inline fun String.toByteArray(@Suppress("UNUSED_PARAMETER") charset: org.truehorizon.web.jvm.Charset): ByteArray = encodeToByteArray()
internal inline fun String.format(vararg args: Any?): String = org.truehorizon.web.jvm.format(this, args)
