package fr.yormede.zappette.core

import java.io.Closeable
import java.net.SocketTimeoutException
import java.security.cert.X509Certificate
import javax.net.ssl.SSLSocket

/** Association avec la télé. Appels bloquants, à lancer hors du fil principal. */
class PairingClient private constructor(private val socket: SSLSocket, private val identity: Identity) : Closeable {
    private val server = socket.session.peerCertificates.first() as X509Certificate

    /** Valide le code affiché et renvoie l'empreinte du certificat à retenir. Un code faux peut être retapé. */
    fun finish(code: String): String {
        val secret = PairingSecret.compute(identity.certificate.publicKey, server.publicKey, code.trim())
            ?: throw TvError.BadCode()
        exchange(PairingMessages.secret(secret), PairingMessages.SECRET_ACK)
        return server.fingerprint()
    }

    private fun exchange(message: ByteArray, expected: Int) {
        try {
            socket.outputStream.run { write(Framing.frame(message)); flush() }
            val reply = ProtoMessage.parse(Framing.read(socket.inputStream))
            when {
                reply.int(2) == PairingMessages.STATUS_BAD_SECRET -> throw TvError.BadCode()
                reply.int(2) != PairingMessages.STATUS_OK || !reply.has(expected) -> throw TvError.Closed()
            }
        } catch (e: TvError) {
            close(); throw e
        } catch (e: SocketTimeoutException) {
            close(); throw TvError.NoAnswer()
        } catch (e: Exception) {
            close(); throw TvError.Closed()
        }
    }

    override fun close() { runCatching { socket.close() } }

    companion object {
        /** Au retour, la télé affiche le code. */
        fun start(host: String, identity: Identity, clientName: String, port: Int = 6467): PairingClient {
            val client = PairingClient(TvSocket.open(host, port, identity, pin = null, timeoutMs = 10_000), identity)
            client.exchange(PairingMessages.request(clientName), PairingMessages.REQUEST_ACK)
            client.exchange(PairingMessages.options(), PairingMessages.OPTIONS)
            client.exchange(PairingMessages.configuration(), PairingMessages.CONFIGURATION_ACK)
            return client
        }
    }
}
