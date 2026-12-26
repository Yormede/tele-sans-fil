package fr.yormede.zappette

import fr.yormede.zappette.core.FileServer
import org.junit.After
import org.junit.Assert.*
import org.junit.Before
import org.junit.Test
import java.io.File
import java.io.RandomAccessFile
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.Executors

class FileServerTest {
    private val data = ByteArray(1_500_000) { (it * 31 + it / 251).toByte() }
    private lateinit var file: File
    private lateinit var server: FileServer
    private var closed = 0

    @Before fun start() {
        file = File.createTempFile("zappette", ".mkv").apply { writeBytes(data) }
        server = FileServer(RandomAccessFile(file, "r").channel, data.size.toLong(), "video/x-matroska", "Été 1.mkv") { closed++ }
    }
    @After fun stop() { server.close(); file.delete() }

    private fun open(url: String = server.url("127.0.0.1"), range: String? = null, method: String = "GET") =
        (URL(url).openConnection() as HttpURLConnection).apply {
            requestMethod = method
            range?.let { setRequestProperty("Range", it) }
        }

    @Test fun wholeFile() = open().run {
        assertEquals(200, responseCode)
        assertEquals("video/x-matroska", contentType)
        assertEquals("bytes", getHeaderField("Accept-Ranges"))
        assertArrayEquals(data, inputStream.readBytes())
    }

    @Test fun ranges() {
        val n = data.size
        for ((h, r) in mapOf("bytes=0-99" to 0..99, "bytes=1000-" to (1000 until n), "bytes=-500" to (n - 500 until n), "bytes=${n - 1}-99999999" to (n - 1 until n))) open(range = h).run {
            assertEquals(h, 206, responseCode)
            assertEquals("bytes ${r.first}-${r.last}/$n", getHeaderField("Content-Range"))
            assertArrayEquals(h, data.copyOfRange(r.first, r.last + 1), inputStream.readBytes())
        }
        open(range = "bytes=$n-").run { assertEquals(416, responseCode); assertEquals("bytes */$n", getHeaderField("Content-Range")) }
        assertEquals(200, open(range = "items=1-2").responseCode)
    }

    @Test fun headAndRefusals() {
        open(method = "HEAD").run { assertEquals(200, responseCode); assertEquals(data.size, contentLength) }
        assertEquals(405, open(method = "DELETE").responseCode)
        val url = server.url("127.0.0.1")
        val base = url.substringBefore("/", "").let { url.split('/').take(3).joinToString("/") }
        for (p in listOf("/", "/x/%C3%89t%C3%A9%201.mkv", "/../" + file.name)) assertEquals(p, 404, open(base + p).responseCode)
    }

    @Test fun parallelReadsDoNotMix() {
        val pool = Executors.newFixedThreadPool(8)
        (0 until 24).map { i -> pool.submit { val a = i * 50_000; assertArrayEquals(data.copyOfRange(a, a + 200_000), open(range = "bytes=$a-${a + 199_999}").inputStream.readBytes()) } }.forEach { it.get() }
        pool.shutdown()
    }

    @Test fun closing() {
        val url = server.url("127.0.0.1")
        assertTrue(server.idleMs() < 10_000)
        server.close(); server.close()
        assertEquals(1, closed)
        assertThrows(java.io.IOException::class.java) { open(url).responseCode }
    }
}
