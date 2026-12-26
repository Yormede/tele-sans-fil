package fr.yormede.zappette

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import android.webkit.CookieManager
import fr.yormede.zappette.core.FileServer
import fr.yormede.zappette.core.LinkRouter
import fr.yormede.zappette.core.PlayLink
import fr.yormede.zappette.core.Route
import fr.yormede.zappette.core.StreamInspector
import fr.yormede.zappette.core.toHex
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.FileInputStream
import java.net.DatagramSocket
import java.net.HttpURLConnection
import java.net.InetAddress
import java.net.URL
import java.security.MessageDigest

class SendError(message: String) : Exception(message)

/** Résultat d'un envoi. [confirmed] : la télé a annoncé que la bonne appli est à l'écran. */
data class Sent(val target: String, val confirmed: Boolean, val hint: String? = null)

object Sender {
    suspend fun send(context: Context, item: Item): Sent {
        if (item.isLocal) return sendFile(context, item)
        return when (val route = LinkRouter.route(item.uri)) {
            is Route.App -> {
                val ok = TvLink.connect(context).openLink(route.url, route.service.pkg)
                Store.addHistory(item.copy(uri = route.url))
                val name = route.service.label
                Sent(name, ok, if (ok) null else "Lien envoyé, mais la télé n'a pas confirmé l'ouverture de $name. Vérifie que l'appli y est installée, ou essaie le navigateur Zappette.")
            }
            is Route.Stream -> sendStream(context, item, route.mime)
            is Route.WebPage -> if (item.mime != null) sendStream(context, item, item.mime)
                else throw SendError("Cette page n'est pas une vidéo. Ouvre-la dans le navigateur Zappette pour repérer la vidéo.")
        }
    }

    private suspend fun sendStream(context: Context, item: Item, mime: String?): Sent {
        if (mime == "application/x-mpegURL" || mime == "application/dash+xml") {
            val protected = withContext(Dispatchers.IO) { manifest(item)?.let(StreamInspector::isProtected) ?: false }
            if (protected) throw SendError("Cette vidéo est protégée (DRM) : seule l'appli officielle du site peut la lire.")
        }
        val link = PlayLink(item.uri, item.title, mime, headers = item.headers + cookies(item.uri))
        val ok = TvLink.connect(context).openLink(link.toString(), PlayLink.TV_PACKAGE)
        Store.addHistory(item.copy(mime = mime))
        return played(ok)
    }

    private fun played(ok: Boolean) = Sent("Zappette TV", ok, if (ok) null else "Vidéo envoyée, mais la télé n'a pas confirmé l'ouverture. Vérifie que Zappette TV y est installée.")

    /** Relus à chaque envoi et jamais gardés dans l'historique : ils peuvent ouvrir un compte. */
    private fun cookies(url: String): Map<String, String> =
        runCatching { CookieManager.getInstance().getCookie(url) }.getOrNull()?.takeIf { it.isNotBlank() }?.let { mapOf("Cookie" to it) } ?: emptyMap()

    private fun manifest(item: Item): String? = runCatching {
        val c = URL(item.uri).openConnection() as HttpURLConnection
        c.connectTimeout = 4000; c.readTimeout = 4000
        (item.headers + cookies(item.uri)).forEach(c::setRequestProperty)
        try {
            c.inputStream.use { s ->
                val buffer = ByteArray(512 * 1024)
                var n = 0
                while (n < buffer.size) { val r = s.read(buffer, n, buffer.size - n); if (r < 0) break; n += r }
                String(buffer, 0, n)
            }
        } finally { c.disconnect() }
    }.getOrNull()

    private suspend fun sendFile(context: Context, item: Item): Sent {
        val client = TvLink.connect(context)
        val link = withContext(Dispatchers.IO) {
            val local = LocalShare.open(context, Uri.parse(item.uri))
            PlayLink(local.server.url(localAddress(Store.tv.value.host)), item.title, local.mime, local.id).toString()
        }
        ShareService.start(context, item.title)
        val ok = try { client.openLink(link, PlayLink.TV_PACKAGE) } catch (e: Exception) { LocalShare.stop(); throw e }
        Store.addHistory(item)
        return played(ok)
    }

    /** Adresse du téléphone vue de la télé, même si un VPN est actif. Aucun paquet n'est envoyé. */
    private fun localAddress(tv: String): String = DatagramSocket().use {
        it.connect(InetAddress.getByName(tv), 9)
        it.localAddress.hostAddress?.takeIf { a -> a != "0.0.0.0" && a != "::" } ?: throw SendError("Le téléphone n'est pas connecté au Wi-Fi.")
    }
}

/** L'unique vidéo du téléphone servie à la télé. */
object LocalShare {
    class Local(val server: FileServer, val mime: String, val id: String)
    @Volatile var current: Local? = null
        private set

    @Synchronized fun open(context: Context, uri: Uri): Local {
        stop()
        val name = name(context, uri)
        val pfd = try {
            context.contentResolver.openFileDescriptor(uri, "r")
        } catch (e: Exception) {
            null
        } ?: throw SendError("Je n'ai plus accès à cette vidéo. Choisis-la à nouveau dans l'onglet Vidéos.")
        val size = pfd.statSize
        if (size <= 0) {
            pfd.close()
            throw SendError("Cette vidéo n'est pas encore sur le téléphone. Télécharge-la d'abord.")
        }
        val mime = LinkRouter.mimeForExtension(name.substringAfterLast('.', "").lowercase())
            ?: context.contentResolver.getType(uri)?.takeIf { it.startsWith("video/") && '*' !in it } ?: "video/mp4"
        val id = MessageDigest.getInstance("SHA-256").digest("$name:$size".toByteArray()).toHex().take(16)
        return Local(FileServer(FileInputStream(pfd.fileDescriptor).channel, size, mime, name) { pfd.close() }, mime, id).also { current = it }
    }

    @Synchronized fun stop() { current?.server?.close(); current = null }

    fun name(context: Context, uri: Uri): String = runCatching {
        context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { if (it.moveToFirst()) it.getString(0) else null }
    }.getOrNull() ?: uri.lastPathSegment?.substringAfterLast('/') ?: "video"
}
