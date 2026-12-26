package fr.yormede.zappette.core

import java.io.ByteArrayInputStream
import java.math.BigInteger
import java.security.KeyFactory
import java.security.KeyPairGenerator
import java.security.MessageDigest
import java.security.PrivateKey
import java.security.PublicKey
import java.security.Signature
import java.security.cert.CertificateFactory
import java.security.cert.X509Certificate
import java.security.interfaces.RSAPublicKey
import java.security.spec.PKCS8EncodedKeySpec
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone

/** Clé RSA et certificat auto-signé qui identifient ce téléphone auprès de la télé. */
class Identity(val certificate: X509Certificate, val privateKey: PrivateKey) {
    companion object {
        fun generate(commonName: String, now: Date = Date()): Identity {
            val pair = KeyPairGenerator.getInstance("RSA").apply { initialize(2048) }.generateKeyPair()
            return Identity(SelfSigned.create(commonName, pair.public, pair.private, now), pair.private)
        }

        fun load(cert: ByteArray, pkcs8: ByteArray) = Identity(
            parseCertificate(cert),
            KeyFactory.getInstance("RSA").generatePrivate(PKCS8EncodedKeySpec(pkcs8)),
        )

        fun parseCertificate(der: ByteArray): X509Certificate =
            CertificateFactory.getInstance("X.509").generateCertificate(ByteArrayInputStream(der)) as X509Certificate
    }
}

fun X509Certificate.fingerprint(): String = MessageDigest.getInstance("SHA-256").digest(encoded).toHex()
fun ByteArray.toHex(): String = joinToString("") { "%02x".format(it) }

/** Android n'a pas d'API publique pour créer un certificat hors du Keystore : encodage DER direct. */
private object SelfSigned {
    fun create(cn: String, public: PublicKey, private: PrivateKey, now: Date): X509Certificate {
        val day = 86_400_000L
        val algorithm = seq(oid(1, 2, 840, 113549, 1, 1, 11), tlv(0x05))
        val name = seq(tlv(0x31, seq(oid(2, 5, 4, 3), tlv(0x0C, cn.toByteArray()))))
        val basicConstraints = seq(oid(2, 5, 29, 19), tlv(0x04, seq(tlv(0x01, byteArrayOf(-1)), int(0))))
        val altName = seq(oid(2, 5, 29, 17), tlv(0x04, seq(tlv(0x82, "zappette".toByteArray()))))
        val tbs = seq(
            tlv(0xA0, int(2)),
            int(now.time),
            algorithm,
            name,
            seq(time(Date(now.time - day)), time(Date(now.time + 3650 * day))),
            name,
            public.encoded,
            tlv(0xA3, seq(basicConstraints, altName)),
        )
        val signature = Signature.getInstance("SHA256withRSA").run { initSign(private); update(tbs); sign() }
        return Identity.parseCertificate(seq(tbs, algorithm, tlv(0x03, byteArrayOf(0) + signature)))
    }

    private fun tlv(tag: Int, vararg parts: ByteArray): ByteArray {
        val body = parts.fold(ByteArray(0)) { a, b -> a + b }
        val n = body.size
        val length = when {
            n < 0x80 -> byteArrayOf(n.toByte())
            n < 0x100 -> byteArrayOf(0x81.toByte(), n.toByte())
            else -> byteArrayOf(0x82.toByte(), (n shr 8).toByte(), n.toByte())
        }
        return byteArrayOf(tag.toByte()) + length + body
    }
    private fun seq(vararg parts: ByteArray) = tlv(0x30, *parts)
    private fun int(v: Long) = tlv(0x02, BigInteger.valueOf(v).toByteArray())
    private fun time(d: Date) = tlv(
        0x17,
        SimpleDateFormat("yyMMddHHmmss'Z'", Locale.ROOT).apply { timeZone = TimeZone.getTimeZone("UTC") }.format(d).toByteArray(),
    )
    private fun oid(vararg v: Int): ByteArray {
        val out = mutableListOf((v[0] * 40 + v[1]).toByte())
        for (n in v.drop(2)) {
            val chunk = mutableListOf((n and 0x7F).toByte())
            var rest = n ushr 7
            while (rest > 0) { chunk.add(0, ((rest and 0x7F) or 0x80).toByte()); rest = rest ushr 7 }
            out += chunk
        }
        return tlv(0x06, out.toByteArray())
    }
}

object PairingSecret {
    /** Renvoie le secret, ou null si le code ne correspond pas à ces deux certificats. */
    fun compute(client: PublicKey, server: PublicKey, code: String): ByteArray? {
        if (!code.matches(Regex("[0-9A-Fa-f]{6}"))) return null
        val raw = code.chunked(2).map { it.toInt(16).toByte() }
        val hash = MessageDigest.getInstance("SHA-256").run {
            for (key in listOf(client as RSAPublicKey, server as RSAPublicKey)) {
                update(unsigned(key.modulus))
                update(unsigned(key.publicExponent))
            }
            update(raw[1]); update(raw[2])
            digest()
        }
        return hash.takeIf { it[0] == raw[0] }
    }

    private fun unsigned(v: BigInteger): ByteArray =
        v.toByteArray().let { if (it.size > 1 && it[0] == 0.toByte()) it.copyOfRange(1, it.size) else it }
}
