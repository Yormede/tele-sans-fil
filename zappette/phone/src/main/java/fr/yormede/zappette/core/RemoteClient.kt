package fr.yormede.zappette.core

import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import java.io.Closeable
import java.net.SocketTimeoutException
import javax.net.ssl.SSLSocket
import kotlin.concurrent.thread

/** Connexion de commande (port 6466). */
class RemoteClient private constructor(private val socket: SSLSocket) : Closeable {
    data class State(
        val isOn: Boolean = false,
        val app: String = "",
        val volume: Int = 0,
        val volumeMax: Int = 0,
        val muted: Boolean = false,
        val open: Boolean = true,
    )

    private val _state = MutableStateFlow(State())
    val state: StateFlow<State> = _state
    private val started = CompletableDeferred<Unit>()
    @Volatile private var features = RemoteMessages.FEATURES

    private fun readLoop() {
        var received = false
        var cause: TvError = TvError.Closed()
        try {
            // La télé envoie un ping toutes les 5 s : 16 s de silence valent une coupure.
            socket.soTimeout = 16_000
            while (true) {
                val msg = ProtoMessage.parse(Framing.read(socket.inputStream))
                received = true
                handle(msg)
            }
        } catch (e: Exception) {
            // En TLS 1.3, le refus de notre certificat n'arrive qu'à la première lecture : une alerte ou une coupure nette.
            if (!received && e !is SocketTimeoutException) cause = TvError.NeedPairing()
        }
        started.completeExceptionally(cause)
        close()
    }

    private fun handle(msg: ProtoMessage) {
        when {
            msg.has(RemoteMessages.CONFIGURE) -> {
                features = RemoteMessages.FEATURES and msg.message(RemoteMessages.CONFIGURE).int(1)
                write(RemoteMessages.configure(features))
            }
            msg.has(RemoteMessages.SET_ACTIVE) -> write(RemoteMessages.setActive(features))
            msg.has(RemoteMessages.PING_REQUEST) ->
                write(RemoteMessages.pong(msg.message(RemoteMessages.PING_REQUEST).long(1)))
            msg.has(RemoteMessages.START) -> {
                _state.update { it.copy(isOn = msg.message(RemoteMessages.START).bool(1)) }
                started.complete(Unit)
            }
            msg.has(RemoteMessages.IME_KEY_INJECT) -> {
                val app = msg.message(RemoteMessages.IME_KEY_INJECT).message(1).string(12)
                if (app.isNotEmpty()) _state.update { it.copy(app = app) }
            }
            msg.has(RemoteMessages.SET_VOLUME) -> msg.message(RemoteMessages.SET_VOLUME).let { v ->
                _state.update { it.copy(volume = v.int(7), volumeMax = v.int(6), muted = v.bool(8)) }
            }
        }
    }

    private fun write(message: ByteArray) {
        val frame = Framing.frame(message)
        synchronized(socket) { socket.outputStream.run { write(frame); flush() } }
    }

    private suspend fun send(message: ByteArray) = withContext(Dispatchers.IO) {
        try {
            write(message)
        } catch (e: Exception) {
            close()
            throw TvError.Closed()
        }
    }

    suspend fun key(code: Int) = send(RemoteMessages.key(code))

    /**
     * Allume la télé si besoin puis ouvre [link].
     * Le protocole n'a pas d'accusé de réception : renvoie true si la télé annonce
     * ensuite [expectedPackage] à l'écran, false si elle n'a rien confirmé.
     */
    suspend fun openLink(link: String, expectedPackage: String?, confirmMs: Long = 6000): Boolean {
        if (features and RemoteMessages.FEATURE_APP_LINK == 0) throw TvError.NoAppLink()
        if (!state.value.isOn) {
            key(Keys.POWER)
            withTimeoutOrNull(10_000) { state.first { it.isOn || !it.open } } ?: throw TvError.NoAnswer()
        }
        if (!state.value.open) throw TvError.Closed()
        send(RemoteMessages.appLink(link))
        if (expectedPackage == null) return false
        return withTimeoutOrNull(confirmMs) { state.first { it.app == expectedPackage || !it.open }.open } ?: false
    }

    override fun close() {
        _state.update { it.copy(open = false) }
        runCatching { socket.close() }
    }

    companion object {
        suspend fun connect(host: String, identity: Identity, pin: String, port: Int = 6466): RemoteClient {
            val client = withContext(Dispatchers.IO) { RemoteClient(TvSocket.open(host, port, identity, pin)) }
            thread(name = "zappette-remote", isDaemon = true) { client.readLoop() }
            try {
                withTimeoutOrNull(8000) { client.started.await() } ?: throw TvError.NoAnswer()
            } catch (e: Throwable) {
                client.close()
                throw e
            }
            return client
        }
    }
}
