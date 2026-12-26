package fr.yormede.zappette

import fr.yormede.zappette.core.*
import org.junit.Assert.*
import org.junit.Test
import java.util.Base64
import java.util.Date
import java.util.Properties

/** Compare nos octets à ceux produits par androidtvremote2 0.3.3 (tools/valeurs_reference.py). */
class ProtocolTest {
    private val ref = Properties().apply { load(ProtocolTest::class.java.getResourceAsStream("/reference.properties")) }
    private fun hex(k: String) = ref.getProperty(k).trim()
    private fun key(k: String) = Identity.parseCertificate(Base64.getDecoder().decode(hex(k))).publicKey

    @Test fun pairingMessages() {
        assertEquals(hex("request"), PairingMessages.request("Zappette é").toHex())
        assertEquals(hex("options"), PairingMessages.options().toHex())
        assertEquals(hex("configuration"), PairingMessages.configuration().toHex())
        assertEquals(hex("secret"), PairingMessages.secret(hex("hash").chunked(2).map { it.toInt(16).toByte() }.toByteArray()).toHex())
    }

    @Test fun remoteMessages() {
        assertEquals(hex("configure"), RemoteMessages.configure(RemoteMessages.FEATURES).toHex())
        assertEquals(hex("active"), RemoteMessages.setActive(RemoteMessages.FEATURES).toHex())
        assertEquals(hex("pong"), RemoteMessages.pong(300).toHex())
        assertEquals(hex("key"), RemoteMessages.key(Keys.MUTE).toHex())
        assertEquals(hex("link"), RemoteMessages.appLink("https://www.youtube.com/watch?v=dQw4w9WgXcQ&t=42s").toHex())
    }

    @Test fun pairingSecret() {
        val code = hex("code")
        assertEquals(hex("hash"), PairingSecret.compute(key("client"), key("server"), code)?.toHex())
        assertEquals(hex("hash"), PairingSecret.compute(key("client"), key("server"), code.lowercase())?.toHex())
        val wrong = "%02X".format((code.take(2).toInt(16) + 1) and 255) + code.drop(2)
        for (bad in listOf(wrong, "", "12345", "GGGGGG", "1234567")) assertNull(bad, PairingSecret.compute(key("client"), key("server"), bad))
        assertNull(PairingSecret.compute(key("server"), key("client"), code))
    }

    @Test fun framingRoundTrip() {
        for (n in listOf(0, 1, 127, 128, 300, 70_000)) {
            val data = ByteArray(n) { it.toByte() }
            assertArrayEquals(data, Framing.read(Framing.frame(data).inputStream()))
        }
        assertThrows(java.io.EOFException::class.java) { Framing.read(byteArrayOf(5, 1, 2).inputStream()) }
        assertThrows(java.io.IOException::class.java) { Framing.read(ByteArray(8) { -1 }.inputStream()) }
        assertThrows(java.io.IOException::class.java) { ProtoMessage.parse(byteArrayOf(0x0a, 0x7f, 1)) }
    }

    @Test fun certificateIsValidAndReloads() {
        val id = Identity.generate("Zappette é")
        id.certificate.verify(id.certificate.publicKey)
        id.certificate.checkValidity(Date())
        assertEquals("CN=Zappette é", id.certificate.subjectX500Principal.name)
        assertEquals(0, id.certificate.basicConstraints)
        val again = Identity.load(id.certificate.encoded, id.privateKey.encoded)
        assertEquals(id.certificate.fingerprint(), again.certificate.fingerprint())
        assertEquals(id.privateKey, again.privateKey)
    }
}
