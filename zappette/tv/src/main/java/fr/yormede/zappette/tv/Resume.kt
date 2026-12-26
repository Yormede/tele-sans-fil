package fr.yormede.zappette.tv

import android.content.Context
import androidx.core.content.edit

/** Positions de lecture et dernier lien ouvert. */
class Resume(context: Context) {
    private val positions = context.getSharedPreferences("positions", Context.MODE_PRIVATE)
    private val last = context.getSharedPreferences("dernier", Context.MODE_PRIVATE)

    fun position(id: String): Long = positions.getString(id, null)?.substringBefore(':')?.toLongOrNull() ?: 0

    /** Rien à reprendre au tout début ni pendant le générique de fin. */
    fun save(id: String, position: Long, duration: Long) {
        if (duration <= 0) return
        val keep = position > 15_000 && position < duration - maxOf(30_000, duration / 33)
        positions.edit {
            if (!keep) remove(id) else {
                putString(id, "$position:${System.currentTimeMillis()}")
                val all = positions.all
                if (all.size >= 200) all.minByOrNull { it.value.toString().substringAfter(':').toLongOrNull() ?: 0 }?.let { remove(it.key) }
            }
        }
    }

    var lastLink: String?
        get() = last.getString("lien", null)
        set(v) = last.edit { putString("lien", v) }
}
