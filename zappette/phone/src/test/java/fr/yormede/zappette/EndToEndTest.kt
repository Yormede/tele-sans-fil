package fr.yormede.zappette

import fr.yormede.zappette.core.*
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import org.junit.After
import org.junit.Assert.*
import org.junit.Assume.assumeTrue
import org.junit.Test
import java.net.Socket
import java.security.KeyStore
import java.security.cert.CertificateException
import java.security.cert.X509Certificate
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import javax.net.ssl.*
import kotlin.concurrent.thread

/** Fausse télé TLS : association puis commandes, avec refus des téléphones non associés. */
class FakeTv(private val nonce: String = "a1b2", @Volatile var on: Boolean = true) {
    val identity = Identity.generate("atvremote/tcl/tcl/75Q7C/00:00")
    val paired = CopyOnWriteArrayList<String>()
    val codes = LinkedBlockingQueue<String>()
    val links = LinkedBlockingQueue<String>()
    val keys = LinkedBlockingQueue<Int>()
    val pongs = LinkedBlockingQueue<Long>()
    @Volatile var confirm: String? = null
    private val pairing = listen(true) { pair(it) }
    private val remote = listen(false) { command(it) }
    val pairPort get() = pairing.localPort
    val remotePort get() = remote.localPort

    private fun listen(open: Boolean, handler: (SSLSocket) -> Unit): SSLServerSocket {
        val store = KeyStore.getInstance("PKCS12").apply { load(null); setKeyEntry("tv", identity.privateKey, CharArray(0), arrayOf(identity.certificate)) }
        val keys = KeyManagerFactory.getInstance(KeyManagerFactory.getDefaultAlgorithm()).apply { init(store, CharArray(0)) }
        val trust = object : X509ExtendedTrustManager() {
            fun check(c: Array<out X509Certificate>) { if (!open && c[0].fingerprint() !in paired) throw CertificateException("inconnu") }
            override fun checkClientTrusted(c: Array<out X509Certificate>, a: String) = check(c)
            override fun checkClientTrusted(c: Array<out X509Certificate>, a: String, s: Socket) = check(c)
            override fun checkClientTrusted(c: Array<out X509Certificate>, a: String, e: SSLEngine) = check(c)
            override fun checkServerTrusted(c: Array<out X509Certificate>, a: String) = Unit
            override fun checkServerTrusted(c: Array<out X509Certificate>, a: String, s: Socket) = Unit
            override fun checkServerTrusted(c: Array<out X509Certificate>, a: String, e: SSLEngine) = Unit
            override fun getAcceptedIssuers() = arrayOf(identity.certificate)
        }
        val ctx = SSLContext.getInstance("TLS").apply { init(keys.keyManagers, arrayOf(trust), null) }
        val server = (ctx.serverSocketFactory.createServerSocket(0) as SSLServerSocket).apply { needClientAuth = true }
        thread(isDaemon = true) { while (true) { val s = try { server.accept() as SSLSocket } catch (_: Exception) { break }; thread(isDaemon = true) { runCatching { s.use(handler) } } } }
        return server
    }

    private fun SSLSocket.put(m: ByteArray) { outputStream.write(Framing.frame(m)); outputStream.flush() }
    private fun SSLSocket.take() = ProtoMessage.parse(Framing.read(inputStream))

    private fun pair(s: SSLSocket) {
        val client = s.session.peerCertificates[0] as X509Certificate
        assertEquals("atvremote", s.take().message(PairingMessages.REQUEST).string(1))
        s.put(PairingMessages.outer { message(PairingMessages.REQUEST_ACK) { string(1, "Fausse télé") } })
        s.take(); s.put(PairingMessages.options())
        s.take(); s.put(PairingMessages.outer { message(PairingMessages.CONFIGURATION_ACK) })
        // Le premier octet du code est celui du hachage : on l'obtient en essayant les 256 valeurs.
        val (code, secret) = (0..255).firstNotNullOf { b -> ("%02x".format(b) + nonce).let { c -> PairingSecret.compute(client.publicKey, identity.certificate.publicKey, c)?.let { c to it } } }
        codes.put(code)
        if (s.take().message(PairingMessages.SECRET).bytes(1).contentEquals(secret)) {
            paired += client.fingerprint()
            s.put(PairingMessages.outer { message(PairingMessages.SECRET_ACK) { bytes(1, secret) } })
        } else s.put(PairingMessages.outer(PairingMessages.STATUS_BAD_SECRET) {})
    }

    private fun raw(build: ProtoWriter.() -> Unit) = ProtoWriter().apply(build).toByteArray()
    private fun start() = raw { message(RemoteMessages.START) { varint(1, if (on) 1 else 0) } }

    private fun command(s: SSLSocket) {
        s.startHandshake()
        s.put(raw { message(1) { varint(1, 639); message(2) { string(1, "75Q7C"); string(2, "TCL") } } })
        assertEquals(615, s.take().message(1).int(1))
        s.put(raw { message(2) {} })
        assertEquals(615, s.take().message(2).int(1))
        s.put(start())
        s.put(raw { message(RemoteMessages.SET_VOLUME) { varint(6, 100); varint(7, 14); varint(8, 1) } })
        s.put(raw { message(RemoteMessages.PING_REQUEST) { varint(1, 300) } })
        while (true) {
            val m = s.take()
            when {
                m.has(RemoteMessages.PING_RESPONSE) -> pongs.put(m.message(RemoteMessages.PING_RESPONSE).long(1))
                m.has(RemoteMessages.KEY_INJECT) -> {
                    val k = m.message(RemoteMessages.KEY_INJECT).int(1); keys.put(k)
                    if (k == Keys.POWER) { on = !on; s.put(start()) }
                }
                m.has(RemoteMessages.APP_LINK) -> {
                    links.put(m.message(RemoteMessages.APP_LINK).string(1))
                    confirm?.let { p -> s.put(raw { message(RemoteMessages.IME_KEY_INJECT) { message(1) { string(12, p) } } }) }
                }
            }
        }
    }
    fun close() { pairing.close(); remote.close() }
}

class EndToEndTest {
    private val tv = FakeTv()
    private val phone = Identity.generate("Zappette")
    private val link = "https://www.youtube.com/watch?v=dQw4w9WgXcQ"
    @After fun stop() = tv.close()
    private fun <T> LinkedBlockingQueue<T>.next(): T = poll(5, TimeUnit.SECONDS) ?: throw AssertionError("rien reçu")
    private fun pair(): String = PairingClient.start("127.0.0.1", phone, "Zappette", tv.pairPort).use { it.finish(tv.codes.next()) }

    @Test fun pairThenSendLinkAndKeys() = runBlocking {
        val pin = pair()
        assertEquals(tv.identity.certificate.fingerprint(), pin)
        tv.confirm = Service.YOUTUBE.pkg
        RemoteClient.connect("127.0.0.1", phone, pin, tv.remotePort).use { c ->
            assertEquals(300L, tv.pongs.next())
            withTimeout(3000) { c.state.first { it.volumeMax == 100 } }.let { assertEquals(14, it.volume); assertTrue(it.muted); assertTrue(it.isOn) }
            assertTrue(c.openLink(link, Service.YOUTUBE.pkg))
            assertEquals(link, tv.links.next())
            c.key(Keys.PLAY_PAUSE)
            assertEquals(Keys.PLAY_PAUSE, tv.keys.next())
        }
    }

    @Test fun reportsWhenTvDoesNotConfirm() = runBlocking {
        val pin = pair()
        RemoteClient.connect("127.0.0.1", phone, pin, tv.remotePort).use { assertFalse(it.openLink(link, PlayLink.TV_PACKAGE, 300)) }
    }

    @Test fun turnsTvOnBeforeSending() = runBlocking {
        val pin = pair()
        tv.on = false
        RemoteClient.connect("127.0.0.1", phone, pin, tv.remotePort).use { it.openLink(link, null) }
        assertEquals(Keys.POWER, tv.keys.next())
        assertEquals(link, tv.links.next())
        assertTrue(tv.on)
    }

    @Test fun wrongCodeCanBeRetyped() {
        PairingClient.start("127.0.0.1", phone, "Zappette", tv.pairPort).use { p ->
            val code = tv.codes.next()
            val wrong = "%02x".format((code.take(2).toInt(16) + 1) and 255) + code.drop(2)
            assertThrows(TvError.BadCode::class.java) { p.finish(wrong) }
            assertTrue(tv.paired.isEmpty())
            p.finish(code.uppercase())
        }
        assertEquals(1, tv.paired.size)
    }

    /** Répété : selon l'ordre d'arrivée des paquets, le refus est une alerte TLS ou une coupure. */
    @Test fun unknownPhoneIsToldToPair() = repeat(30) {
        assertThrows(TvError.NeedPairing::class.java) { runBlocking { RemoteClient.connect("127.0.0.1", phone, tv.identity.certificate.fingerprint(), tv.remotePort) } }
    }

    @Test fun otherCertificateIsRefused() {
        val pin = pair()
        val other = FakeTv()
        other.paired += phone.certificate.fingerprint()
        assertThrows(TvError.CertificateChanged::class.java) { runBlocking { RemoteClient.connect("127.0.0.1", phone, pin, other.remotePort) } }
        assertTrue(other.links.isEmpty())
        other.close()
    }

    @Test fun unreachable() {
        val port = java.net.ServerSocket(0).use { it.localPort }
        assertThrows(TvError.Unreachable::class.java) { PairingClient.start("127.0.0.1", phone, "Zappette", port) }
    }

    /** Même parcours contre tools/fausse_tele.py, qui décode avec les classes d'androidtvremote2. */
    @Test fun againstReferenceImplementation() = runBlocking {
        val dir = System.getenv("ZAPPETTE_FAUSSE_TELE")
        assumeTrue("fausse_tele.py non lancé", dir != null)
        val codeFile = java.io.File(dir, "code.txt")
        val pin = PairingClient.start("127.0.0.1", phone, "Zappette", 16467).use { p ->
            withTimeout(5000) { while (!codeFile.exists() || codeFile.length() < 6) kotlinx.coroutines.delay(50) }
            p.finish(codeFile.readText())
        }
        RemoteClient.connect("127.0.0.1", phone, pin, 16466).use { c ->
            assertTrue(c.openLink(link, Service.YOUTUBE.pkg))
            c.key(Keys.HOME)
            withTimeout(5000) { while ("KEYCODE_HOME" !in java.io.File(dir, "recu.txt").readText()) kotlinx.coroutines.delay(50) }
        }
        assertTrue(link in java.io.File(dir, "recu.txt").readText())
    }
}
