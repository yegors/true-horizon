// java.lang.Float and Double's bit views, which the app's link writes its figures by.
package java.lang

import org.khronos.webgl.DataView
import org.khronos.webgl.ArrayBuffer

private val bits = DataView(ArrayBuffer(8))

object Float {
    fun floatToRawIntBits(v: kotlin.Float): Int { bits.setFloat32(0, v); return bits.getInt32(0) }
    fun intBitsToFloat(v: Int): kotlin.Float { bits.setInt32(0, v); return bits.getFloat32(0) }
}

object Double {
    fun doubleToRawLongBits(v: kotlin.Double): Long = v.toRawBits()
}
