package org.truehorizon.app.link

/**
 * What the code on the panel's Phone page holds: the panel's Wi-Fi network and its password, the
 * secret that signs commands, and the panel's id.
 */
class Pairing(val network: String, val password: String, val secret: ByteArray, val panelId: String) {
    fun text(): String = "TH1:$network;$password;${secret.joinToString("") { "%02x".format(it) }};$panelId"

    companion object {
        const val NETWORK_PREFIX = "TH-Panel-"

        /** Null when the text is not a panel's code. */
        fun parse(text: String): Pairing? {
            val t = text.trim()
            if (!t.startsWith("TH1:")) return null
            val parts = t.substring(4).split(';')
            if (parts.size != 4) return null
            val (network, password, hex, id) = parts
            if (!network.startsWith(NETWORK_PREFIX) || password.length < 8 || hex.length != 32 || id.isEmpty()) return null
            val secret = ByteArray(16)
            for (i in 0 until 16) secret[i] = (hex.substring(2 * i, 2 * i + 2).toIntOrNull(16) ?: return null).toByte()
            return Pairing(network, password, secret, id)
        }
    }
}
