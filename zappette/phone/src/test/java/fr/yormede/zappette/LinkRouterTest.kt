package fr.yormede.zappette

import fr.yormede.zappette.core.*
import org.junit.Assert.*
import org.junit.Test

class LinkRouterTest {
    private val id = "dQw4w9WgXcQ"
    private val yt = "https://www.youtube.com/watch?v=$id"
    private fun app(url: String) = (LinkRouter.route(url) as Route.App).let { it.service to it.url }

    @Test fun youtube() {
        val cases = mapOf(
            "https://youtu.be/$id" to yt,
            "https://youtu.be/$id?si=AbCdEf" to yt,
            "https://youtu.be/$id?si=x&t=90" to "$yt&t=90s",
            "https://m.youtube.com/watch?v=$id&feature=share" to yt,
            "http://youtube.com/watch?app=desktop&v=$id&t=1h2m3s" to "$yt&t=3723s",
            "https://www.youtube.com/shorts/$id?feature=share" to yt,
            "https://www.youtube.com/live/$id?t=5s" to "$yt&t=5s",
            "https://www.youtube.com/embed/$id?start=12" to "$yt&t=12s",
            "https://music.youtube.com/watch?v=$id&list=RD1" to "$yt&list=RD1",
            "https://www.youtube.com/playlist?list=PL123&si=z" to "https://www.youtube.com/playlist?list=PL123",
            "https://www.youtube.com/@Arte" to "https://www.youtube.com/@Arte",
        )
        cases.forEach { (from, to) -> assertEquals(from, Service.YOUTUBE to to, app(from)) }
    }

    @Test fun otherServices() {
        assertEquals(Service.NETFLIX to "https://www.netflix.com/title/81234567", app("https://www.netflix.com/fr/title/81234567?s=a&trkid=1&vlang=fr"))
        assertEquals(Service.NETFLIX to "https://www.netflix.com/title/81234567", app("https://www.netflix.com/fr-en/title/81234567"))
        assertEquals(Service.NETFLIX to "https://www.netflix.com/watch/70143836", app("https://netflix.com/watch/70143836"))
        assertEquals(Service.PRIME to "https://www.primevideo.com/detail/0ABCDEF", app("https://www.primevideo.com/region/eu/detail/0ABCDEF/ref=atv_dp_share"))
        assertEquals(Service.PRIME to "https://app.primevideo.com/detail?gti=amzn1.dv.gti.1-2", app("https://watch.amazon.com/detail?gti=amzn1.dv.gti.1-2&ref=x"))
        assertEquals(Service.PRIME to "https://www.primevideo.com/detail/B0XYZ", app("https://www.amazon.fr/gp/video/detail/B0XYZ/ref=x"))
        assertEquals(Service.DISNEY to "https://www.disneyplus.com/fr-fr/browse/entity-1", app("https://www.disneyplus.com/fr-fr/browse/entity-1?sharesource=Android"))
        assertEquals(Service.CRUNCHYROLL to "https://www.crunchyroll.com/fr/watch/G1/titre", app("https://www.crunchyroll.com/fr/watch/G1/titre?utm=1"))
        assertEquals(Service.TWITCH to "https://www.twitch.tv/zerator", app("https://m.twitch.tv/zerator?desktop-redirect=true"))
        assertEquals(Service.ARTE, app("https://www.arte.tv/fr/videos/1/x/").first)
    }

    @Test fun lookalikeHostsAreNotServices() {
        for (u in listOf("https://notyoutube.com/watch?v=$id", "https://youtube.com.evil.example/watch?v=$id", "https://www.amazon.fr/dp/B0XYZ", "https://example.org/?u=netflix.com"))
            assertEquals(u, Route.WebPage(u), LinkRouter.route(u))
    }

    @Test fun streams() {
        assertEquals(Route.Stream("http://a.b/f/film.MKV?x=1", "video/x-matroska"), LinkRouter.route("http://a.b/f/film.MKV?x=1"))
        assertEquals("application/x-mpegURL", LinkRouter.streamMime("https://cdn.x/live|1/index.m3u8?t={a}"))
        assertEquals("application/dash+xml", LinkRouter.streamMime("https://cdn.x/m.mpd#t"))
        assertNull(LinkRouter.streamMime("https://x.y/page.html"))
        assertNull(LinkRouter.streamMime("https://x.mp4/"))
    }

    @Test fun extractsUrlFromSharedText() {
        assertEquals("https://youtu.be/$id?si=a", LinkRouter.extractUrl("Regarde « Titre » sur YouTube\nhttps://youtu.be/$id?si=a."))
        assertEquals("https://x.y/a", LinkRouter.extractUrl("(voir https://x.y/a), merci"))
        assertEquals("https://x.y/a_(b)", LinkRouter.extractUrl("https://x.y/a_(b)"))
        for (t in listOf("aucun lien", "", "https://", "javascript:alert(1)", "file:///etc/hosts")) assertNull(t, LinkRouter.extractUrl(t))
    }

    @Test fun playLink() {
        assertEquals(
            "zappette://play?u=http%3A%2F%2F192.168.1.2%3A8080%2Fa%2Fb%2520c.mkv%3Fx%3D1%262&t=%C3%89t%C3%A9%20%26%20%2B&m=video%2Fx-matroska&id=k1&h=Referer%3A%20https%3A%2F%2Fa.b%2F",
            PlayLink("http://192.168.1.2:8080/a/b%20c.mkv?x=1&2", "Été & +", "video/x-matroska", "k1", mapOf("Referer" to "https://a.b/")).toString(),
        )
    }

    @Test fun protectedManifests() {
        assertTrue(StreamInspector.isProtected("""<MPD><ContentProtection schemeIdUri="urn:uuid:edef8ba9"/></MPD>"""))
        assertTrue(StreamInspector.isProtected("#EXTM3U\n#EXT-X-KEY:METHOD=SAMPLE-AES,URI=\"skd://1\""))
        assertTrue(StreamInspector.isProtected("#EXTM3U\n#EXT-X-SESSION-KEY:METHOD=AES-128,URI=\"d\",KEYFORMAT=\"com.widevine\""))
        assertFalse(StreamInspector.isProtected("#EXTM3U\n#EXT-X-KEY:METHOD=AES-128,URI=\"https://a/k\"\n#EXT-X-KEY:METHOD=NONE"))
        assertFalse(StreamInspector.isProtected("#EXTM3U\n#EXTINF:4,\na.ts"))
    }
}
