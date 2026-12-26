package fr.yormede.zappette.tv

import org.junit.Assert.*
import org.junit.Test

class PlayRequestTest {
    /** Même lien que LinkRouterTest.playLink côté téléphone : les deux applis doivent s'accorder. */
    @Test fun readsPhoneLink() {
        val r = PlayRequest.parse("zappette://play?u=http%3A%2F%2F192.168.1.2%3A8080%2Fa%2Fb%2520c.mkv%3Fx%3D1%262&t=%C3%89t%C3%A9%20%26%20%2B&m=video%2Fx-matroska&id=k1&h=Referer%3A%20https%3A%2F%2Fa.b%2F")!!
        assertEquals("http://192.168.1.2:8080/a/b%20c.mkv?x=1&2", r.url)
        assertEquals("Été & +", r.title)
        assertEquals("video/x-matroska", r.mime)
        assertEquals("k1", r.resumeId)
        assertEquals(mapOf("Referer" to "https://a.b/"), r.headers)
        assertEquals("192.168.1.2", r.host)
    }
    @Test fun refusesOtherSchemes() {
        for (u in listOf("file%3A%2F%2F%2Fdata%2Fx", "content%3A%2F%2Fa%2Fb", "rtsp%3A%2F%2Fa%2Fb", "", "http%3A%2F%2F", "%ZZ")) assertNull(u, PlayRequest.parse("zappette://play?u=$u"))
        assertNull(PlayRequest.parse("https://a.b/?u=http%3A%2F%2Fa.b"))
        assertNull(PlayRequest.parse("zappette://play?t=x"))
    }
    @Test fun filtersHeaders() {
        val r = PlayRequest.parse("zappette://play?u=https%3A%2F%2Fa.b%2Fv.m3u8%3Ft%3D1&h=Cookie%3A%20a%3Db&h=Host%3A%20evil&h=Origin%3A%20x%0D%0AInjecte%3A%201")!!
        assertEquals(mapOf("Cookie" to "a=b"), r.headers)
        assertEquals("https://a.b/v.m3u8", r.resumeId)
    }
}
