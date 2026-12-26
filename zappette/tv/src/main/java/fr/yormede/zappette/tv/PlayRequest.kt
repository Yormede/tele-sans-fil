package fr.yormede.zappette.tv

import java.net.URI
import java.net.URLDecoder

/** Contenu d'un lien zappette://play?u=…&t=…&m=…&id=…&h=Nom: valeur */
data class PlayRequest(val url: String, val title: String?, val mime: String?, val resumeId: String, val headers: Map<String, String>) {
    val host: String = URI(url).host.lowercase()

    companion object {
        private val allowedHeaders = setOf("referer", "user-agent", "cookie", "origin")

        /** null si le lien est invalide ou vise autre chose que http(s). */
        fun parse(link: String): PlayRequest? = runCatching {
            if (!link.startsWith("zappette://play?")) return null
            val params = link.substringAfter('?').split('&').filter { '=' in it }
                .map { it.substringBefore('=') to URLDecoder.decode(it.substringAfter('='), "UTF-8") }
            fun first(k: String) = params.firstOrNull { it.first == k }?.second?.takeIf { it.isNotBlank() }
            val url = encodeIllegal(first("u") ?: return null)
            val uri = URI(url)
            if (uri.scheme?.lowercase() !in setOf("http", "https") || uri.host == null) return null
            val headers = params.filter { it.first == "h" && ':' in it.second }
                .associate { it.second.substringBefore(':').trim() to it.second.substringAfter(':').trim() }
                .filter { (k, v) -> k.lowercase() in allowedHeaders && v.none { it < ' ' } }
            PlayRequest(url, first("t"), first("m"), first("id") ?: url.substringBefore('?'), headers)
        }.getOrNull()

        private fun encodeIllegal(url: String) =
            url.map { if (it in "|{}[]^`\\ \"<>") "%%%02X".format(it.code) else it.toString() }.joinToString("")
    }
}
