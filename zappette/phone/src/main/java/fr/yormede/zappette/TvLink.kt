package fr.yormede.zappette

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import fr.yormede.zappette.core.PairingClient
import fr.yormede.zappette.core.RemoteClient
import fr.yormede.zappette.core.TvError
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.flow.catch
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.launch
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import java.net.Inet4Address
import kotlin.coroutines.resume

data class FoundTv(val name: String, val host: String)

object TvFinder {
    /** Télés qui annoncent la télécommande réseau. Le flux dure tant qu'il est écouté. */
    fun search(context: Context): Flow<FoundTv> = callbackFlow {
        val nsd = context.getSystemService(NsdManager::class.java)
        val queue = Channel<NsdServiceInfo>(Channel.UNLIMITED)
        val listener = object : NsdManager.DiscoveryListener {
            override fun onServiceFound(s: NsdServiceInfo) { queue.trySend(s) }
            override fun onServiceLost(s: NsdServiceInfo) = Unit
            override fun onDiscoveryStarted(t: String) = Unit
            override fun onDiscoveryStopped(t: String) = Unit
            override fun onStartDiscoveryFailed(t: String, e: Int) { close() }
            override fun onStopDiscoveryFailed(t: String, e: Int) = Unit
        }
        nsd.discoverServices("_androidtvremote2._tcp", NsdManager.PROTOCOL_DNS_SD, listener)
        // Avant Android 14, une seule résolution à la fois : on les enchaîne.
        launch { for (service in queue) resolve(nsd, service)?.let { send(it) } }
        awaitClose { runCatching { nsd.stopServiceDiscovery(listener) } }
    }

    @Suppress("DEPRECATION")
    private suspend fun resolve(nsd: NsdManager, info: NsdServiceInfo): FoundTv? = withTimeoutOrNull(4000) {
        suspendCancellableCoroutine { c ->
            nsd.resolveService(info, object : NsdManager.ResolveListener {
                override fun onResolveFailed(s: NsdServiceInfo, e: Int) { if (c.isActive) c.resume(null) }
                override fun onServiceResolved(s: NsdServiceInfo) {
                    val host = (s.host as? Inet4Address)?.hostAddress
                    if (c.isActive) c.resume(host?.let { FoundTv(s.serviceName, it) })
                }
            })
        }
    }
}

/** Connexion partagée par tous les écrans, rouverte à la demande. */
object TvLink {
    private val mutex = Mutex()
    private val _client = MutableStateFlow<RemoteClient?>(null)
    val client: StateFlow<RemoteClient?> = _client

    suspend fun connect(context: Context): RemoteClient = mutex.withLock {
        _client.value?.takeIf { it.state.value.open }?.let { return@withLock it }
        _client.value = null
        val tv = Store.tv.value
        val pin = tv.pin ?: throw TvError.NeedPairing()
        val identity = withContext(Dispatchers.IO) { Store.identity() }
        val client = try {
            RemoteClient.connect(tv.host, identity, pin)
        } catch (e: TvError.Unreachable) {
            // La box a pu donner une autre adresse à la télé : on la reconnaît à son certificat.
            findAgain(context, tv, pin) ?: throw e
        }
        _client.value = client
        client
    }

    private suspend fun findAgain(context: Context, tv: Tv, pin: String): RemoteClient? {
        val found = mutableSetOf<FoundTv>()
        withTimeoutOrNull(4000) { TvFinder.search(context).catch { }.collect { found += it } }
        for (other in found.filter { it.host != tv.host }) {
            val client = runCatching { RemoteClient.connect(other.host, Store.identity(), pin) }.getOrNull() ?: continue
            Store.saveTv(tv.copy(host = other.host))
            return client
        }
        return null
    }

    suspend fun key(context: Context, code: Int) = connect(context).key(code)

    fun disconnect() { _client.value?.close(); _client.value = null }

    suspend fun startPairing(host: String): PairingClient = withContext(Dispatchers.IO) {
        PairingClient.start(host, Store.identity(), "Zappette (${android.os.Build.MODEL})")
    }

    suspend fun finishPairing(pairing: PairingClient, code: String, host: String, name: String) {
        val pin = withContext(Dispatchers.IO) { pairing.finish(code) }
        pairing.close()
        disconnect()
        Store.saveTv(Tv(host, name, pin))
    }
}
