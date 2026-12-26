package fr.yormede.zappette.core

import java.io.Closeable
import java.io.OutputStream
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket
import java.nio.ByteBuffer
import java.nio.channels.FileChannel
import java.security.MessageDigest
import java.security.SecureRandom
import java.util.concurrent.SynchronousQueue
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger

/** Sert un seul fichier en HTTP sur le réseau local, avec requêtes Range et jeton dans le chemin. */
class FileServer(
    private val channel: FileChannel,
    private val size: Long,
    private val mime: String,
    fileName: String,
    private val onClose: () -> Unit = {},
) : Closeable {
    private val path = "/" + ByteArray(24).also { SecureRandom().nextBytes(it) }.toHex() + "/" + LinkRouter.encode(fileName)
    private val server = ServerSocket(0)
    private val active = AtomicInteger()
    private val pool = ThreadPoolExecutor(0, 12, 30, TimeUnit.SECONDS, SynchronousQueue())
    @Volatile private var lastUse = System.nanoTime()
    @Volatile var closed = false
        private set

    init {
        Thread({ acceptLoop() }, "zappette-http").apply { isDaemon = true }.start()
    }

    fun url(host: String) = "http://$host:${server.localPort}$path"

    /** Temps écoulé sans aucune requête en cours. */
    fun idleMs(): Long = if (active.get() > 0) 0 else TimeUnit.NANOSECONDS.toMillis(System.nanoTime() - lastUse)

    private fun acceptLoop() {
        while (!closed) {
            val socket = try { server.accept() } catch (_: Exception) { break }
            if (!isLocal(socket.inetAddress)) { socket.close(); continue }
            try { pool.execute { serve(socket) } } catch (_: Exception) { runCatching { socket.close() } }
        }
    }

    private fun isLocal(a: InetAddress) = a.isSiteLocalAddress || a.isLoopbackAddress || a.isLinkLocalAddress

    private fun serve(socket: Socket) {
        active.incrementAndGet()
        try {
            socket.use {
                it.soTimeout = 10_000
                val head = readHead(it) ?: return
                respond(head, it.getOutputStream())
            }
        } catch (_: Exception) {
            // La télé coupe la connexion à chaque déplacement dans la vidéo : c'est normal.
        } finally {
            lastUse = System.nanoTime()
            active.decrementAndGet()
        }
    }

    private fun readHead(socket: Socket): List<String>? {
        val input = socket.getInputStream().buffered()
        val text = StringBuilder()
        while (!text.endsWith("\r\n\r\n")) {
            val b = input.read()
            if (b < 0 || text.length > 16_384) return null
            text.append(b.toChar())
        }
        return text.trim().lines()
    }

    private fun respond(head: List<String>, out: OutputStream) {
        val request = head.first().split(' ')
        val method = request[0]
        if (method != "GET" && method != "HEAD") return status(out, "405 Method Not Allowed", "Allow: GET, HEAD")
        // Comparaison du jeton à temps constant.
        if (!MessageDigest.isEqual(request.getOrElse(1) { "" }.toByteArray(), path.toByteArray())) return status(out, "404 Not Found")
        val rangeHeader = head.drop(1).firstOrNull { it.startsWith("range:", true) }?.substringAfter(':')?.trim()
        val range = parseRange(rangeHeader, size) ?: return status(out, "416 Range Not Satisfiable", "Content-Range: bytes */$size")
        val headers = mutableListOf(
            "Content-Type: $mime", "Accept-Ranges: bytes", "Content-Length: ${range.end - range.start + 1}", "Cache-Control: no-store",
        )
        if (range.partial) headers += "Content-Range: bytes ${range.start}-${range.end}/$size"
        header(out, if (range.partial) "206 Partial Content" else "200 OK", headers)
        if (method == "GET") copy(range.start, range.end, out)
        out.flush()
    }

    private fun copy(start: Long, end: Long, out: OutputStream) {
        val buffer = ByteBuffer.allocate(256 * 1024)
        var pos = start
        while (pos <= end && !closed) {
            buffer.clear()
            if (end - pos + 1 < buffer.capacity()) buffer.limit((end - pos + 1).toInt())
            // Lecture à une position donnée : plusieurs requêtes partagent le fichier sans se gêner.
            val n = channel.read(buffer, pos)
            if (n <= 0) break
            out.write(buffer.array(), 0, n)
            pos += n
        }
    }

    private fun status(out: OutputStream, status: String, vararg extra: String) {
        header(out, status, extra.toList() + "Content-Length: 0")
        out.flush()
    }

    private fun header(out: OutputStream, status: String, headers: List<String>) = out.write(
        ("HTTP/1.1 $status\r\n" + headers.joinToString("") { "$it\r\n" } + "Connection: close\r\n\r\n").toByteArray(Charsets.ISO_8859_1),
    )

    override fun close() {
        if (closed) return
        closed = true
        runCatching { server.close() }
        pool.shutdownNow()
        runCatching { channel.close() }
        onClose()
    }

    data class Range(val start: Long, val end: Long, val partial: Boolean)

    companion object {
        /** null si la plage est hors du fichier. Une syntaxe inconnue est ignorée, comme le veut HTTP. */
        fun parseRange(header: String?, size: Long): Range? {
            val all = Range(0, size - 1, false)
            val m = Regex("bytes=(\\d*)-(\\d*)").matchEntire(header?.replace(" ", "") ?: return all) ?: return all
            val (a, b) = m.destructured
            if (a.isEmpty()) {
                val n = b.toLongOrNull() ?: return all
                return if (n == 0L || size == 0L) null else Range(maxOf(0, size - n), size - 1, true)
            }
            val start = a.toLongOrNull() ?: return null
            val end = if (b.isEmpty()) size - 1 else minOf(b.toLongOrNull() ?: return null, size - 1)
            return if (start >= size || end < start) null else Range(start, end, true)
        }
    }
}
