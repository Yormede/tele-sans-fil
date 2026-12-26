package fr.yormede.zappette.core

import java.io.ByteArrayOutputStream
import java.io.EOFException
import java.io.IOException
import java.io.InputStream

/** Écriture minimale du format protobuf : varints et champs préfixés par leur longueur. */
class ProtoWriter {
    private val out = ByteArrayOutputStream()

    fun varint(field: Int, value: Long) = apply { raw((field.toLong() shl 3)); raw(value) }
    fun varint(field: Int, value: Int) = varint(field, value.toLong())
    fun bytes(field: Int, value: ByteArray) = apply {
        raw((field.toLong() shl 3) or 2)
        raw(value.size.toLong())
        out.write(value, 0, value.size)
    }
    fun string(field: Int, value: String) = bytes(field, value.toByteArray())
    fun message(field: Int, build: ProtoWriter.() -> Unit = {}) = bytes(field, ProtoWriter().apply(build).toByteArray())
    fun toByteArray(): ByteArray = out.toByteArray()

    private fun raw(v: Long) = writeVarint(out::write, v)

    companion object {
        fun writeVarint(sink: (Int) -> Unit, value: Long) {
            var v = value
            while (v and 0x7FL.inv() != 0L) {
                sink(((v and 0x7F) or 0x80).toInt())
                v = v ushr 7
            }
            sink(v.toInt())
        }
    }
}

/** Message protobuf décodé : numéro de champ vers valeurs (Long ou ByteArray). */
class ProtoMessage private constructor(private val fields: Map<Int, List<Any>>) {
    fun has(field: Int) = field in fields
    fun long(field: Int): Long = fields[field]?.lastOrNull() as? Long ?: 0L
    fun int(field: Int): Int = long(field).toInt()
    fun bool(field: Int): Boolean = long(field) != 0L
    fun bytes(field: Int): ByteArray = fields[field]?.lastOrNull() as? ByteArray ?: ByteArray(0)
    fun string(field: Int): String = bytes(field).decodeToString()
    fun message(field: Int): ProtoMessage = parse(bytes(field))

    companion object {
        fun parse(data: ByteArray): ProtoMessage {
            val fields = HashMap<Int, MutableList<Any>>()
            var pos = 0
            fun varint(): Long {
                var result = 0L
                var shift = 0
                while (shift < 64) {
                    if (pos >= data.size) throw IOException("Message tronqué")
                    val b = data[pos++].toInt()
                    result = result or ((b and 0x7F).toLong() shl shift)
                    if (b and 0x80 == 0) return result
                    shift += 7
                }
                throw IOException("Varint invalide")
            }
            fun take(n: Long): ByteArray {
                if (n < 0 || n > data.size - pos) throw IOException("Message tronqué")
                return data.copyOfRange(pos, pos + n.toInt()).also { pos += n.toInt() }
            }
            while (pos < data.size) {
                val tag = varint()
                val value: Any = when ((tag and 7).toInt()) {
                    0 -> varint()
                    1 -> take(8)
                    2 -> take(varint())
                    5 -> take(4)
                    else -> throw IOException("Type de champ inconnu")
                }
                fields.getOrPut((tag ushr 3).toInt()) { mutableListOf() } += value
            }
            return ProtoMessage(fields)
        }
    }
}

object Framing {
    private const val MAX = 4 * 1024 * 1024

    fun frame(message: ByteArray): ByteArray {
        val out = ByteArrayOutputStream(message.size + 5)
        ProtoWriter.writeVarint(out::write, message.size.toLong())
        out.write(message, 0, message.size)
        return out.toByteArray()
    }

    /** Lit un message complet, ou lève EOFException si la connexion est fermée. */
    fun read(input: InputStream): ByteArray {
        var size = 0L
        var shift = 0
        while (true) {
            val b = input.read()
            if (b < 0) throw EOFException("Connexion fermée")
            size = size or ((b and 0x7F).toLong() shl shift)
            if (b and 0x80 == 0) break
            shift += 7
            if (shift > 28) throw IOException("Longueur invalide")
        }
        if (size > MAX) throw IOException("Message trop grand")
        val data = ByteArray(size.toInt())
        var off = 0
        while (off < data.size) {
            val n = input.read(data, off, data.size - off)
            if (n < 0) throw EOFException("Connexion fermée")
            off += n
        }
        return data
    }
}
