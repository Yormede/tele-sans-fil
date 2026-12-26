package fr.yormede.zappette.core

/** Messages d'association (polo.proto, port 6467). */
object PairingMessages {
    const val STATUS_OK = 200
    const val STATUS_BAD_SECRET = 402
    const val REQUEST = 10
    const val REQUEST_ACK = 11
    const val OPTIONS = 20
    const val CONFIGURATION = 30
    const val CONFIGURATION_ACK = 31
    const val SECRET = 40
    const val SECRET_ACK = 41
    private const val HEXADECIMAL = 3
    private const val ROLE_INPUT = 1

    fun outer(status: Int = STATUS_OK, build: ProtoWriter.() -> Unit): ByteArray =
        ProtoWriter().varint(1, 2).varint(2, status).apply(build).toByteArray()

    fun request(clientName: String) = outer { message(REQUEST) { string(1, "atvremote"); string(2, clientName) } }
    fun options() = outer {
        message(OPTIONS) {
            message(1) { varint(1, HEXADECIMAL); varint(2, 6) }
            varint(3, ROLE_INPUT)
        }
    }
    fun configuration() = outer {
        message(CONFIGURATION) {
            message(1) { varint(1, HEXADECIMAL); varint(2, 6) }
            varint(2, ROLE_INPUT)
        }
    }
    fun secret(value: ByteArray) = outer { message(SECRET) { bytes(1, value) } }
}

/** Messages de commande (remotemessage.proto, port 6466). */
object RemoteMessages {
    const val CONFIGURE = 1
    const val SET_ACTIVE = 2
    const val ERROR = 3
    const val PING_REQUEST = 8
    const val PING_RESPONSE = 9
    const val KEY_INJECT = 10
    const val IME_KEY_INJECT = 20
    const val START = 40
    const val SET_VOLUME = 50
    const val APP_LINK = 90

    const val FEATURE_APP_LINK = 1 shl 9
    /** PING, KEY, IME (donne l'appli affichée), POWER, VOLUME, APP_LINK. */
    const val FEATURES = 1 or 2 or 4 or 32 or 64 or FEATURE_APP_LINK

    private fun msg(build: ProtoWriter.() -> Unit) = ProtoWriter().apply(build).toByteArray()

    fun configure(features: Int) = msg {
        message(CONFIGURE) {
            varint(1, features)
            message(2) { varint(3, 1); string(4, "1"); string(5, "atvremote"); string(6, "1.0.0") }
        }
    }
    fun setActive(features: Int) = msg { message(SET_ACTIVE) { varint(1, features) } }
    fun pong(value: Long) = msg { message(PING_RESPONSE) { varint(1, value) } }
    fun key(code: Int) = msg { message(KEY_INJECT) { varint(1, code); varint(2, 3) } }
    fun appLink(link: String) = msg { message(APP_LINK) { string(1, link) } }
}

object Keys {
    const val HOME = 3
    const val BACK = 4
    const val UP = 19
    const val DOWN = 20
    const val LEFT = 21
    const val RIGHT = 22
    const val CENTER = 23
    const val VOLUME_UP = 24
    const val VOLUME_DOWN = 25
    const val POWER = 26
    const val PLAY_PAUSE = 85
    const val REWIND = 89
    const val FAST_FORWARD = 90
    const val MUTE = 164
}
