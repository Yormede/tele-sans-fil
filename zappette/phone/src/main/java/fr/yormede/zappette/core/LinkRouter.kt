package fr.yormede.zappette.core

import java.net.URI
import java.net.URLDecoder
import java.net.URLEncoder

/** Une appli de streaming de la télé. */
enum class Service(val label: String, val pkg: String, vararg val hosts: String) {
    YOUTUBE("YouTube", "com.google.android.youtube.tv", "youtube.com", "youtu.be", "youtube-nocookie.com"),
    NETFLIX("Netflix", "com.netflix.ninja", "netflix.com"),
    PRIME("Prime Video", "com.amazon.amazonvideo.livingroom", "primevideo.com", "watch.amazon.com"),
    DISNEY("Disney+", "com.disney.disneyplus", "disneyplus.com"),
    CRUNCHYROLL("Crunchyroll", "com.crunchyroll.crunchyroid", "crunchyroll.com"),
    CANAL("Canal+", "com.canal.android.canal", "canalplus.com", "mycanal.fr"),
    TF1("TF1+", "fr.tf1.mytf1", "tf1.fr"),
    M6("M6+", "fr.m6.m6replay", "m6.fr", "6play.fr"),
    FRANCE_TV("france.tv", "fr.francetv.pluzz", "france.tv"),
    ARTE("Arte", "tv.arte.plus7", "arte.tv"),
    TWITCH("Twitch", "tv.twitch.android.app", "twitch.tv"),
}

sealed interface Route {
    val url: String
    data class App(override val url: String, val service: Service) : Route
    data class Stream(override val url: String, val mime: String?) : Route
    data class WebPage(override val url: String) : Route
}

object LinkRouter {
    private val urlPattern = Regex("""https?://[^\s<>"«»]+""", RegexOption.IGNORE_CASE)
    private val videoId = Regex("[A-Za-z0-9_-]{11}")
    private val locale = Regex("[a-z]{2}(-[a-zA-Z]{2,3})?")
    private val amazon = Regex("""(^|\.)amazon\.[a-z.]+$""")

    /** Première adresse http(s) d'un texte partagé, sans la ponctuation qui la suit. */
    fun extractUrl(text: String): String? {
        var url = urlPattern.find(text)?.value ?: return null
        while (url.isNotEmpty() && (url.last() in ".,;:!?'…]}" || (url.last() == ')' && '(' !in url))) url = url.dropLast(1)
        return url.takeIf { host(it) != null }
    }

    fun route(url: String): Route {
        val host = host(url) ?: return Route.WebPage(url)
        val service = if (amazon.containsMatchIn(host) && "/gp/video/" in url) Service.PRIME
        else Service.entries.find { s -> s.hosts.any { host == it || host.endsWith(".$it") } }
        if (service != null) return Route.App(normalize(service, url), service)
        streamMime(url)?.let { return Route.Stream(url, it) }
        return Route.WebPage(url)
    }

    fun host(url: String): String? = parse(url)?.host?.lowercase()

    /** Type MIME d'un flux lisible directement d'après l'extension, sinon null. */
    fun streamMime(url: String): String? =
        parse(url)?.rawPath?.substringAfterLast('/')?.substringAfterLast('.', "")?.lowercase()?.let(::mimeForExtension)

    fun mimeForExtension(ext: String): String? = when (ext) {
        "mp4", "m4v" -> "video/mp4"
        "mkv" -> "video/x-matroska"
        "webm" -> "video/webm"
        "mov" -> "video/quicktime"
        "avi" -> "video/x-msvideo"
        "m3u8" -> "application/x-mpegURL"
        "mpd" -> "application/dash+xml"
        else -> null
    }

    private fun normalize(service: Service, url: String): String {
        val uri = parse(url) ?: return url
        val path = uri.rawPath.orEmpty()
        val parts = path.split('/').filter { it.isNotEmpty() }
        val noLocale = if (parts.firstOrNull()?.matches(locale) == true) parts.drop(1) else parts
        val query = query(uri)
        return when (service) {
            Service.YOUTUBE -> youtube(uri.host.lowercase(), parts, query) ?: url
            // Le partage ajoute une langue et des paramètres de suivi, inutiles à l'appli télé.
            Service.NETFLIX ->
                if (noLocale.size >= 2 && noLocale[0] in setOf("title", "watch")) "https://www.netflix.com/${noLocale[0]}/${noLocale[1]}"
                else "https://www.netflix.com/"
            Service.PRIME -> {
                val gti = query["gti"]
                val id = parts.indexOf("detail").takeIf { it >= 0 }?.let { parts.getOrNull(it + 1) }
                when {
                    gti != null -> "https://app.primevideo.com/detail?gti=${encode(gti)}"
                    id != null -> "https://www.primevideo.com/detail/$id"
                    else -> url
                }
            }
            Service.DISNEY, Service.CRUNCHYROLL -> "https://www.${service.hosts[0]}$path"
            Service.TWITCH -> "https://www.twitch.tv$path"
            else -> url
        }
    }

    private fun youtube(host: String, parts: List<String>, query: Map<String, String>): String? {
        val id = when {
            host.endsWith("youtu.be") -> parts.firstOrNull()
            parts.firstOrNull() in setOf("shorts", "live", "embed", "v") -> parts.getOrNull(1)
            else -> query["v"]
        }?.takeIf { it.matches(videoId) }
        val list = query["list"]
        if (id == null) {
            return list?.takeIf { parts.firstOrNull() == "playlist" }?.let { "https://www.youtube.com/playlist?list=${encode(it)}" }
        }
        val seconds = (query["t"] ?: query["start"])?.let(::seconds) ?: 0
        return "https://www.youtube.com/watch?v=$id" +
            (if (list != null) "&list=${encode(list)}" else "") +
            (if (seconds > 0) "&t=${seconds}s" else "")
    }

    /** « 90 », « 90s » ou « 1h2m3s » en secondes. */
    fun seconds(t: String): Int? {
        t.toIntOrNull()?.let { return it }
        val m = Regex("(?:(\\d{1,3})h)?(?:(\\d{1,4})m)?(?:(\\d{1,6})s)?").matchEntire(t.lowercase()) ?: return null
        val (h, min, s) = m.destructured
        if (h.isEmpty() && min.isEmpty() && s.isEmpty()) return null
        return (h.toIntOrNull() ?: 0) * 3600 + (min.toIntOrNull() ?: 0) * 60 + (s.toIntOrNull() ?: 0)
    }

    private fun query(uri: URI): Map<String, String> = uri.rawQuery.orEmpty().split('&').filter { '=' in it }
        .associate { it.substringBefore('=') to runCatching { URLDecoder.decode(it.substringAfter('='), "UTF-8") }.getOrDefault("") }

    /** URI refuse des caractères que les vraies pages emploient ( | { } ) : on les encode avant. */
    private fun parse(url: String): URI? = runCatching {
        URI(url.map { if (it in "|{}[]^`\\") "%%%02X".format(it.code) else it.toString() }.joinToString(""))
    }.getOrNull()?.takeIf { it.host != null && it.scheme?.lowercase() in setOf("http", "https") }

    fun encode(s: String): String = URLEncoder.encode(s, "UTF-8").replace("+", "%20")
}

/** Lien compris par Zappette TV. */
data class PlayLink(
    val url: String,
    val title: String? = null,
    val mime: String? = null,
    /** Clé stable pour reprendre la lecture, quand l'adresse change à chaque envoi. */
    val resumeId: String? = null,
    val headers: Map<String, String> = emptyMap(),
) {
    override fun toString() = buildString {
        fun add(k: String, v: String?) { if (!v.isNullOrBlank()) append('&').append(k).append('=').append(LinkRouter.encode(v)) }
        append("zappette://play?u=").append(LinkRouter.encode(url))
        add("t", title?.take(200)); add("m", mime); add("id", resumeId)
        headers.forEach { (name, value) -> add("h", "$name: $value") }
    }

    companion object { const val TV_PACKAGE = "fr.yormede.zappette.tv" }
}

/** Repère les flux protégés à partir du texte d'un manifeste HLS ou DASH. */
object StreamInspector {
    fun isProtected(manifest: String): Boolean {
        if ("<ContentProtection" in manifest) return true
        return manifest.lineSequence().filter { it.startsWith("#EXT-X-KEY") || it.startsWith("#EXT-X-SESSION-KEY") }.any { line ->
            // AES-128 avec une clé en accès normal est du HLS standard, lu par tous les lecteurs.
            "METHOD=SAMPLE-AES" in line || (Regex("KEYFORMAT=\"([^\"]*)\"").find(line)?.groupValues?.get(1) ?: "identity") != "identity"
        }
    }
}
