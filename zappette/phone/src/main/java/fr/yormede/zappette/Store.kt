package fr.yormede.zappette

import android.content.Context
import android.content.SharedPreferences
import android.util.Base64
import androidx.core.content.edit
import fr.yormede.zappette.core.Identity
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import org.json.JSONArray
import org.json.JSONObject

data class Tv(val host: String, val name: String, val pin: String?)

/** Ce qu'on envoie à la télé. [uri] : lien web, ou adresse content:// d'une vidéo du téléphone. */
data class Item(val uri: String, val title: String, val headers: Map<String, String> = emptyMap(), val mime: String? = null, val time: Long = 0) {
    val isLocal get() = uri.startsWith("content://")
}

object Store {
    private const val DEFAULT_HOST = BuildConfig.TELE
    private const val DEFAULT_NAME = "Télé"
    /** Page de la régie sur le PC, accessible par Tailscale. */
    private const val DEFAULT_REGIE = BuildConfig.REGIE
    private const val HISTORY_SIZE = 30
    private lateinit var prefs: SharedPreferences
    private val _tv = MutableStateFlow(Tv(DEFAULT_HOST, DEFAULT_NAME, null))
    val tv: StateFlow<Tv> = _tv
    private val _regie = MutableStateFlow(DEFAULT_REGIE)
    val regie: StateFlow<String> = _regie
    private val _history = MutableStateFlow<List<Item>>(emptyList())
    val history: StateFlow<List<Item>> = _history

    fun init(context: Context) {
        prefs = context.getSharedPreferences("zappette", Context.MODE_PRIVATE)
        _tv.value = Tv(prefs.getString("host", null) ?: DEFAULT_HOST, prefs.getString("name", null) ?: DEFAULT_NAME, prefs.getString("pin", null))
        _regie.value = prefs.getString("regie", null) ?: DEFAULT_REGIE
        _history.value = runCatching { read(JSONArray(prefs.getString("history", "[]"))) }.getOrDefault(emptyList())
    }

    fun saveTv(tv: Tv) {
        _tv.value = tv
        prefs.edit { putString("host", tv.host); putString("name", tv.name); putString("pin", tv.pin) }
    }

    fun saveRegie(url: String) { _regie.value = url; prefs.edit { putString("regie", url) } }

    /** Créée au premier usage, gardée dans l'espace privé de l'appli, exclue des sauvegardes. */
    @Synchronized fun identity(): Identity {
        val cert = prefs.getString("cert", null)
        val key = prefs.getString("key", null)
        if (cert != null && key != null) {
            runCatching { return Identity.load(Base64.decode(cert, Base64.NO_WRAP), Base64.decode(key, Base64.NO_WRAP)) }
        }
        return Identity.generate("Zappette").also {
            prefs.edit(commit = true) {
                putString("cert", Base64.encodeToString(it.certificate.encoded, Base64.NO_WRAP))
                putString("key", Base64.encodeToString(it.privateKey.encoded, Base64.NO_WRAP))
            }
        }
    }

    fun addHistory(item: Item) = setHistory(
        (listOf(item.copy(time = System.currentTimeMillis())) + _history.value.filter { it.uri != item.uri }).take(HISTORY_SIZE),
    )
    fun removeHistory(item: Item) = setHistory(_history.value.filter { it.uri != item.uri })
    fun clearHistory() = setHistory(emptyList())

    private fun setHistory(items: List<Item>) {
        _history.value = items
        val json = JSONArray()
        items.forEach { json.put(JSONObject().put("u", it.uri).put("t", it.title).put("h", JSONObject(it.headers as Map<*, *>)).put("m", it.mime ?: "").put("d", it.time)) }
        prefs.edit { putString("history", json.toString()) }
    }

    private fun read(json: JSONArray) = (0 until json.length()).map { i ->
        val o = json.getJSONObject(i)
        val h = o.getJSONObject("h")
        Item(o.getString("u"), o.getString("t"), h.keys().asSequence().associateWith { h.getString(it) }, o.getString("m").ifEmpty { null }, o.getLong("d"))
    }
}
