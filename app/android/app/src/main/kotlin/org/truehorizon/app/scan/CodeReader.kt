package org.truehorizon.app.scan

import com.google.zxing.BarcodeFormat
import com.google.zxing.BinaryBitmap
import com.google.zxing.DecodeHintType
import com.google.zxing.PlanarYUVLuminanceSource
import com.google.zxing.ReaderException
import com.google.zxing.common.HybridBinarizer
import com.google.zxing.qrcode.QRCodeReader

/**
 * Reads the square code on the panel's Phone page out of one camera picture. It works on the
 * picture's brightness alone, on the phone itself: nothing is kept and nothing is sent anywhere.
 * One reader belongs to one thread.
 */
class CodeReader {
    private val reader = QRCodeReader()
    private val quick = mapOf(DecodeHintType.POSSIBLE_FORMATS to listOf(BarcodeFormat.QR_CODE), DecodeHintType.CHARACTER_SET to "ISO-8859-1")
    private val careful = quick + (DecodeHintType.TRY_HARDER to true)
    private var pictures = 0
    private var packed = ByteArray(0)

    /**
     * The text of the code in a picture, or null when there is none to read. `brightness` holds
     * `height` rows of `width` values, each row starting `rowStride` after the last (a camera's
     * rows are often longer than the picture).
     */
    fun read(brightness: ByteArray, width: Int, height: Int, rowStride: Int = width): String? {
        if (width <= 0 || height <= 0 || rowStride < width || brightness.size < rowStride * (height - 1) + width) return null
        val data = if (rowStride == width) brightness else pack(brightness, width, height, rowStride)
        val source = PlanarYUVLuminanceSource(data, width, height, 0, 0, width, height, false)
        // Most pictures hold no code: look quickly. Every third picture, look harder, and every
        // sixth, for a code that is light on dark.
        val n = pictures++
        return attempt(BinaryBitmap(HybridBinarizer(source)), if (n % 3 == 2) careful else quick)
            ?: if (n % 6 == 5) attempt(BinaryBitmap(HybridBinarizer(source.invert())), quick) else null
    }

    private fun attempt(picture: BinaryBitmap, hints: Map<DecodeHintType, Any>): String? = try {
        reader.decode(picture, hints).text
    } catch (_: ReaderException) {
        null
    } finally {
        reader.reset()
    }

    private fun pack(from: ByteArray, width: Int, height: Int, rowStride: Int): ByteArray {
        if (packed.size != width * height) packed = ByteArray(width * height)
        for (row in 0 until height) System.arraycopy(from, row * rowStride, packed, row * width, width)
        return packed
    }
}
