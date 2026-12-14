// java.nio's byte buffer over a Kotlin ByteArray (an Int8Array underneath), with the reads and
// writes the app's files make. Direct and heap buffers are the same thing here.
package java.nio

import org.khronos.webgl.DataView
import org.khronos.webgl.Int8Array
import org.khronos.webgl.Uint8Array

class ByteOrder private constructor(val little: Boolean) {
    companion object {
        val LITTLE_ENDIAN = ByteOrder(true)
        val BIG_ENDIAN = ByteOrder(false)
        fun nativeOrder() = LITTLE_ENDIAN
    }
}

class ByteBuffer private constructor(private val bytes: ByteArray, private val offset: Int, private val cap: Int) {
    private val view = DataView(bytes.unsafeCast<Int8Array>().buffer, bytes.unsafeCast<Int8Array>().byteOffset + offset, cap)
    private var pos = 0
    private var lim = cap
    private var little = false

    companion object {
        fun allocate(n: Int) = ByteBuffer(ByteArray(n), 0, n)
        fun allocateDirect(n: Int) = allocate(n)
        fun wrap(b: ByteArray) = ByteBuffer(b, 0, b.size)
    }

    fun order(o: ByteOrder): ByteBuffer { little = o.little; return this }
    fun order(): ByteOrder = if (little) ByteOrder.LITTLE_ENDIAN else ByteOrder.BIG_ENDIAN
    fun capacity() = cap
    fun position() = pos
    fun position(p: Int): ByteBuffer { pos = p; return this }
    fun limit() = lim
    fun limit(l: Int): ByteBuffer { lim = l; if (pos > l) pos = l; return this }
    fun remaining() = lim - pos
    fun hasRemaining() = pos < lim
    fun flip(): ByteBuffer { lim = pos; pos = 0; return this }
    fun clear(): ByteBuffer { pos = 0; lim = cap; return this }
    fun rewind(): ByteBuffer { pos = 0; return this }
    fun array(): ByteArray = bytes
    fun hasArray() = true
    fun arrayOffset() = offset

    private fun at(n: Int): Int { val p = pos; if (p + n > lim) throw IndexOutOfBoundsException("buffer overflow"); pos += n; return p }

    fun get(): Byte = view.getInt8(at(1))
    fun get(i: Int): Byte = view.getInt8(i)
    fun get(to: ByteArray): ByteBuffer { for (k in to.indices) to[k] = get(); return this }
    fun get(to: ByteArray, from: Int, n: Int): ByteBuffer { for (k in 0 until n) to[from + k] = get(); return this }
    fun put(v: Byte): ByteBuffer { view.setInt8(at(1), v); return this }
    fun put(i: Int, v: Byte): ByteBuffer { view.setInt8(i, v); return this }
    fun put(from: ByteArray): ByteBuffer = put(from, 0, from.size)
    fun put(from: ByteArray, start: Int, n: Int): ByteBuffer {
        val p = at(n)
        Int8Array(view.buffer, view.byteOffset + p, n).set(from.unsafeCast<Int8Array>().subarray(start, start + n))
        return this
    }
    fun put(from: ByteBuffer): ByteBuffer { while (from.hasRemaining()) put(from.get()); return this }
    fun getShort(): Short = view.getInt16(at(2), little)
    fun getShort(i: Int): Short = view.getInt16(i, little)
    fun putShort(v: Short): ByteBuffer { view.setInt16(at(2), v, little); return this }
    fun putShort(i: Int, v: Short): ByteBuffer { view.setInt16(i, v, little); return this }
    fun getInt(): Int = view.getInt32(at(4), little)
    fun getInt(i: Int): Int = view.getInt32(i, little)
    fun putInt(v: Int): ByteBuffer { view.setInt32(at(4), v, little); return this }
    fun putInt(i: Int, v: Int): ByteBuffer { view.setInt32(i, v, little); return this }
    fun getLong(i: Int): Long = if (little) (getInt(i).toLong() and 0xffffffffL) or (getInt(i + 4).toLong() shl 32)
        else (getInt(i).toLong() shl 32) or (getInt(i + 4).toLong() and 0xffffffffL)
    fun getLong(): Long { val v = getLong(pos); at(8); return v }
    fun putLong(i: Int, v: Long): ByteBuffer {
        if (little) { putInt(i, v.toInt()); putInt(i + 4, (v ushr 32).toInt()) } else { putInt(i, (v ushr 32).toInt()); putInt(i + 4, v.toInt()) }
        return this
    }
    fun putLong(v: Long): ByteBuffer { val p = at(8); return putLong(p, v) }
    fun getFloat(): Float = view.getFloat32(at(4), little)
    fun getFloat(i: Int): Float = view.getFloat32(i, little)
    fun putFloat(v: Float): ByteBuffer { view.setFloat32(at(4), v, little); return this }
    fun putFloat(i: Int, v: Float): ByteBuffer { view.setFloat32(i, v, little); return this }
    fun getDouble(): Double = view.getFloat64(at(8), little)
    fun getDouble(i: Int): Double = view.getFloat64(i, little)
    fun putDouble(v: Double): ByteBuffer { view.setFloat64(at(8), v, little); return this }
    fun putDouble(i: Int, v: Double): ByteBuffer { view.setFloat64(i, v, little); return this }

    /** The bytes from the position to the limit, as the GPU takes them: a view, not a copy. */
    fun window(): Uint8Array = Uint8Array(view.buffer, view.byteOffset + pos, lim - pos)
}
