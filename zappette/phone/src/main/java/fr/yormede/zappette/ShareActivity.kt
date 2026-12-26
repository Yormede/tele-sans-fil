package fr.yormede.zappette

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.core.content.IntentCompat
import androidx.lifecycle.lifecycleScope
import fr.yormede.zappette.core.LinkRouter
import fr.yormede.zappette.core.Route
import fr.yormede.zappette.core.TvError
import fr.yormede.zappette.ui.ZappetteTheme
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

sealed interface SendState {
    data object Sending : SendState
    data class Done(val sent: Sent) : SendState
    data class Failed(val message: String, val needPairing: Boolean = false) : SendState
}

/** Carte affichée par « Partager > Zappette » et par tous les envois de l'appli. */
class ShareActivity : ComponentActivity() {
    private var state by mutableStateOf<SendState>(SendState.Sending)
    private var item by mutableStateOf<Item?>(null)

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        val read = read(intent)
        item = read
        if (read != null && !read.isLocal && read.mime == null && LinkRouter.route(read.uri) is Route.WebPage) {
            BrowserActivity.open(this, read.uri)
            finish()
            return
        }
        setContent {
            ZappetteTheme {
                SendCard(
                    title = item?.title.orEmpty(), tv = Store.tv.value.name, state = state,
                    canBrowse = item?.isLocal == false,
                    onRetry = ::send,
                    onPair = { startActivity(MainActivity.tvIntent(this)); finish() },
                    onBrowse = { item?.let { BrowserActivity.open(this, it.uri) }; finish() },
                    onClose = ::finish,
                )
            }
        }
        if (read == null) state = SendState.Failed("Il n'y a ni lien ni vidéo dans ce partage.") else send()
    }

    private fun read(intent: Intent): Item? {
        if (intent.action == INTERNAL) return pending.also { pending = null }
        if (intent.action != Intent.ACTION_SEND) return null
        val stream = IntentCompat.getParcelableExtra(intent, Intent.EXTRA_STREAM, Uri::class.java)
        if (stream != null && stream.scheme == "content") return Item(stream.toString(), LocalShare.name(this, stream))
        val text = intent.getStringExtra(Intent.EXTRA_TEXT) ?: return null
        val url = LinkRouter.extractUrl(text) ?: return null
        val rest = text.replace(url, "").trim().lines().firstOrNull { it.isNotBlank() }?.trim()
        return Item(url, intent.getStringExtra(Intent.EXTRA_SUBJECT)?.takeIf { it.isNotBlank() } ?: rest ?: LinkRouter.host(url) ?: url)
    }

    private fun send() {
        val item = item ?: return
        state = SendState.Sending
        lifecycleScope.launch {
            state = try {
                SendState.Done(Sender.send(applicationContext, item))
            } catch (e: CancellationException) {
                throw e
            } catch (e: TvError) {
                SendState.Failed(e.message!!, e is TvError.NeedPairing || e is TvError.CertificateChanged)
            } catch (e: SendError) {
                SendState.Failed(e.message!!)
            } catch (e: Exception) {
                SendState.Failed("L'envoi a échoué (${e.javaClass.simpleName}).")
            }
            if ((state as? SendState.Done)?.sent?.confirmed == true) { delay(2500); finish() }
        }
    }

    companion object {
        private const val INTERNAL = "fr.yormede.zappette.ENVOI"
        /** Transmis en mémoire : une autre appli ne peut pas fabriquer un envoi interne. */
        private var pending: Item? = null

        fun start(context: Context, item: Item) {
            pending = item
            context.startActivity(Intent(context, ShareActivity::class.java).setAction(INTERNAL))
        }
    }
}

@Composable
fun SendCard(title: String, tv: String, state: SendState, canBrowse: Boolean, onRetry: () -> Unit, onPair: () -> Unit, onBrowse: () -> Unit, onClose: () -> Unit) {
    Box(Modifier.fillMaxSize().safeDrawingPadding().padding(16.dp), contentAlignment = Alignment.BottomCenter) {
        Surface(Modifier.widthIn(max = 480.dp).fillMaxWidth(), shape = MaterialTheme.shapes.extraLarge, color = MaterialTheme.colorScheme.surfaceContainerHigh) {
            Column(Modifier.padding(24.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(16.dp)) {
                    if (state is SendState.Sending) CircularProgressIndicator(Modifier.size(24.dp), strokeWidth = 3.dp)
                    Text(
                        when (state) {
                            SendState.Sending -> "Envoi vers $tv"
                            is SendState.Done -> if (state.sent.confirmed) "Ouvert dans ${state.sent.target}" else "Envoyé à $tv"
                            is SendState.Failed -> "Rien n'a été envoyé"
                        },
                        style = MaterialTheme.typography.titleLarge,
                    )
                }
                if (title.isNotEmpty()) Text(title, style = MaterialTheme.typography.bodyLarge, maxLines = 2, overflow = TextOverflow.Ellipsis)
                val detail = when (state) { is SendState.Failed -> state.message; is SendState.Done -> state.sent.hint; else -> null }
                if (detail != null) Text(detail, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                if (state !is SendState.Sending) FlowRow(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End)) {
                    TextButton(onClose) { Text("Fermer") }
                    val confirmed = (state as? SendState.Done)?.sent?.confirmed == true
                    val pairing = (state as? SendState.Failed)?.needPairing == true
                    if (!confirmed && !pairing && canBrowse) TextButton(onBrowse) { Text("Ouvrir dans le navigateur") }
                    when {
                        pairing -> Button(onPair) { Text("Associer la télé") }
                        !confirmed && title.isNotEmpty() -> Button(onRetry) { Text("Réessayer") }
                    }
                }
            }
        }
    }
}
