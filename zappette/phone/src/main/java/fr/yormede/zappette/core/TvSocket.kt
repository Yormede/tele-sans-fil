package fr.yormede.zappette.core

import java.io.IOException
import java.net.InetSocketAddress
import java.net.Socket
import java.net.SocketTimeoutException
import java.security.Principal
import java.security.PrivateKey
import java.security.cert.CertificateException
import java.security.cert.X509Certificate
import javax.net.ssl.SSLContext
import javax.net.ssl.SSLEngine
import javax.net.ssl.SSLException
import javax.net.ssl.SSLSocket
import javax.net.ssl.X509ExtendedKeyManager
import javax.net.ssl.X509ExtendedTrustManager

sealed class TvError(message: String) : IOException(message) {
    class Unreachable(host: String) : TvError("La télé ne répond pas à l'adresse $host. Vérifie qu'elle est allumée et sur le même Wi-Fi que le téléphone.")
    class NeedPairing : TvError("La télé ne connaît pas encore ce téléphone. Il faut l'associer.")
    class CertificateChanged : TvError("L'appareil qui répond n'est pas la télé associée. Si tu l'as réinitialisée, refais l'association.")
    class BadCode : TvError("Ce code ne correspond pas à celui affiché sur la télé.")
    class Closed : TvError("La télé a coupé la connexion. Réessaie.")
    class NoAnswer : TvError("La télé est joignable mais ne répond pas. Réessaie dans quelques secondes.")
    class NoAppLink : TvError("La télécommande réseau de cette télé n'accepte pas l'ouverture de liens.")
}

object TvSocket {
    private const val ALIAS = "zappette"

    /**
     * Ouvre une connexion TLS. [pin] est l'empreinte du certificat retenue à l'association ;
     * null seulement pendant l'association, où le code affiché authentifie les deux certificats.
     */
    fun open(host: String, port: Int, identity: Identity, pin: String?, timeoutMs: Int = 5000): SSLSocket {
        val trust = PinnedTrust(pin)
        val context = SSLContext.getInstance("TLS").apply { init(arrayOf(ClientKey(identity)), arrayOf(trust), null) }
        val plain = Socket()
        try {
            plain.connect(InetSocketAddress(host, port), timeoutMs)
        } catch (e: Exception) {
            plain.close()
            throw TvError.Unreachable(host)
        }
        val socket = context.socketFactory.createSocket(plain, host, port, true) as SSLSocket
        try {
            socket.soTimeout = timeoutMs
            socket.tcpNoDelay = true
            socket.startHandshake()
            return socket
        } catch (e: Exception) {
            socket.close()
            throw when {
                trust.mismatch -> TvError.CertificateChanged()
                // La bonne télé a répondu puis coupé : elle refuse notre certificat, avec ou sans alerte TLS.
                e is SSLException || (trust.accepted && e !is SocketTimeoutException) -> TvError.NeedPairing()
                else -> TvError.Closed()
            }
        }
    }

    private class PinnedTrust(private val pin: String?) : X509ExtendedTrustManager() {
        @Volatile var mismatch = false
        @Volatile var accepted = false
        private fun check(chain: Array<out X509Certificate>) {
            if (pin != null && chain.firstOrNull()?.fingerprint() != pin) {
                mismatch = true
                throw CertificateException("Certificat inattendu")
            }
            accepted = true
        }
        override fun checkServerTrusted(c: Array<out X509Certificate>, a: String) = check(c)
        override fun checkServerTrusted(c: Array<out X509Certificate>, a: String, s: Socket) = check(c)
        override fun checkServerTrusted(c: Array<out X509Certificate>, a: String, e: SSLEngine) = check(c)
        private fun refuse(): Nothing = throw CertificateException("Rôle serveur non géré")
        override fun checkClientTrusted(c: Array<out X509Certificate>, a: String) = refuse()
        override fun checkClientTrusted(c: Array<out X509Certificate>, a: String, s: Socket) = refuse()
        override fun checkClientTrusted(c: Array<out X509Certificate>, a: String, e: SSLEngine) = refuse()
        override fun getAcceptedIssuers() = emptyArray<X509Certificate>()
    }

    /** Présente toujours notre certificat, même si la télé annonce une liste d'autorités. */
    private class ClientKey(private val id: Identity) : X509ExtendedKeyManager() {
        override fun chooseClientAlias(t: Array<out String>?, i: Array<out Principal>?, s: Socket?) = ALIAS
        override fun chooseEngineClientAlias(t: Array<out String>?, i: Array<out Principal>?, e: SSLEngine?) = ALIAS
        override fun getClientAliases(t: String?, i: Array<out Principal>?) = arrayOf(ALIAS)
        override fun getCertificateChain(alias: String?): Array<X509Certificate> = arrayOf(id.certificate)
        override fun getPrivateKey(alias: String?): PrivateKey = id.privateKey
        override fun getServerAliases(t: String?, i: Array<out Principal>?): Array<String>? = null
        override fun chooseServerAlias(t: String?, i: Array<out Principal>?, s: Socket?): String? = null
    }
}
