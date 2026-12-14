package org.truehorizon.app.scan

import com.google.zxing.BarcodeFormat
import com.google.zxing.EncodeHintType
import com.google.zxing.qrcode.QRCodeWriter
import com.google.zxing.qrcode.decoder.ErrorCorrectionLevel
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test
import org.truehorizon.app.link.Pairing

/** The path from a camera picture to a pairing: a code is drawn as the camera would see it, and read back. */
class CodeReaderTest {
    private val text = "TH1:TH-Panel-4F2A;k7m2pqrs9xwz3abc;00112233445566778899aabbccddeeff;9C4F2A"

    /**
     * A camera picture of the code: `across` by `down`, rows `stride` long, the code `side` wide
     * with its corner at (left, top), dark on light unless `inverted`, the room around it a dull grey.
     */
    private fun picture(across: Int, down: Int, stride: Int, side: Int, left: Int, top: Int, inverted: Boolean = false, turned: Boolean = false): ByteArray {
        val code = QRCodeWriter().encode(text, BarcodeFormat.QR_CODE, side, side,
            mapOf(EncodeHintType.ERROR_CORRECTION to ErrorCorrectionLevel.M, EncodeHintType.MARGIN to 4))
        val out = ByteArray(stride * down) { 0x55 }  // Whatever the camera's row padding holds.
        for (y in 0 until down) for (x in 0 until across) {
            val cx = x - left
            val cy = y - top
            val value = if (cx in 0 until side && cy in 0 until side) {
                val dark = if (turned) code.get(cy, side - 1 - cx) else code.get(cx, cy)
                if (dark != inverted) 24 else 232
            } else 96 + ((x * 7 + y * 13) % 23)
            out[y * stride + x] = value.toByte()
        }
        return out
    }

    private fun readUntilFound(reader: CodeReader, picture: ByteArray, across: Int, down: Int, stride: Int): String? {
        repeat(6) { reader.read(picture, across, down, stride)?.let { return it } }
        return null
    }

    @Test fun readsTheCodeAndThePairingInIt() {
        val found = readUntilFound(CodeReader(), picture(1280, 720, 1280, 420, 430, 150), 1280, 720, 1280)
        assertEquals(text, found)
        val pairing = Pairing.parse(found!!)
        assertNotNull(pairing)
        assertEquals("TH-Panel-4F2A", pairing!!.network)
        assertEquals("k7m2pqrs9xwz3abc", pairing.password)
        assertEquals("9C4F2A", pairing.panelId)
        assertArrayEquals(ByteArray(16) { (it * 0x11).toByte() }, pairing.secret)
        assertEquals(text, pairing.text())
    }

    @Test fun readsRowsLongerThanThePicture() {
        assertEquals(text, readUntilFound(CodeReader(), picture(640, 480, 704, 300, 40, 90), 640, 480, 704))
    }

    @Test fun readsASmallCodeOffToOneSide() {
        assertEquals(text, readUntilFound(CodeReader(), picture(1280, 720, 1280, 190, 980, 470), 1280, 720, 1280))
    }

    @Test fun readsTheCodeTurnedOnItsSide() {
        assertEquals(text, readUntilFound(CodeReader(), picture(1280, 720, 1344, 400, 300, 200, turned = true), 1280, 720, 1344))
    }

    @Test fun readsACodeThatIsLightOnDark() {
        assertEquals(text, readUntilFound(CodeReader(), picture(1280, 720, 1280, 420, 430, 150, inverted = true), 1280, 720, 1280))
    }

    @Test fun aPictureWithNoCodeReadsAsNothing() {
        val empty = ByteArray(640 * 480) { (96 + it % 23).toByte() }
        assertNull(readUntilFound(CodeReader(), empty, 640, 480, 640))
    }

    @Test fun aPictureThatIsTooShortReadsAsNothing() {
        assertNull(CodeReader().read(ByteArray(100), 640, 480, 640))
    }

    @Test fun anotherCodeIsNotAPairing() {
        assertNull(Pairing.parse("https://example.com/"))
        assertNull(Pairing.parse("TH1:Home-Network;password;00112233445566778899aabbccddeeff;9C4F2A"))
    }
}
