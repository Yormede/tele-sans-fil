package fr.yormede.zappette.ui

import android.text.format.Formatter
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.automirrored.filled.KeyboardArrowLeft
import androidx.compose.material.icons.automirrored.filled.KeyboardArrowRight
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material.icons.filled.KeyboardArrowUp
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import fr.yormede.zappette.FoundTv
import fr.yormede.zappette.Item
import fr.yormede.zappette.Tv
import fr.yormede.zappette.core.Keys
import fr.yormede.zappette.core.LinkRouter
import fr.yormede.zappette.core.RemoteClient
import fr.yormede.zappette.core.Route

data class Video(val uri: String, val name: String, val durationMs: Long, val size: Long)

sealed interface PairState {
    data class Idle(val error: String? = null, val done: Boolean = false) : PairState
    data object Connecting : PairState
    data class Code(val host: String, val name: String, val error: String? = null, val busy: Boolean = false) : PairState
}

@Composable private fun Title(text: String) = Text(text, style = MaterialTheme.typography.headlineMedium, modifier = Modifier.padding(top = 16.dp))
@Composable private fun Quiet(text: String, modifier: Modifier = Modifier) = Text(text, modifier, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
@Composable private fun Problem(text: String) = Text(text, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.error)

@Composable
fun HomeScreen(history: List<Item>, modifier: Modifier, onSend: (String) -> Boolean, onBrowser: () -> Unit, onAgain: (Item) -> Unit, onRemove: (Item) -> Unit, onClear: () -> Unit) {
    var text by rememberSaveable { mutableStateOf("") }
    var invalid by rememberSaveable { mutableStateOf(false) }
    fun send() { invalid = !onSend(text); if (!invalid) text = "" }
    LazyColumn(modifier.fillMaxSize(), contentPadding = PaddingValues(20.dp, 0.dp, 20.dp, 20.dp)) {
        item {
            Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                Title("Envoyer à la télé")
                Quiet("Depuis YouTube, Netflix ou la galerie : Partager, puis Zappette. Ou colle un lien ici.")
                OutlinedTextField(
                    text, { text = it; invalid = false }, Modifier.fillMaxWidth(), label = { Text("Lien de la vidéo") }, singleLine = true, isError = invalid,
                    supportingText = if (invalid) ({ Text("Ce texte ne contient pas de lien.") }) else null,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri, imeAction = ImeAction.Send), keyboardActions = KeyboardActions { send() },
                )
                Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    Button(::send, enabled = text.isNotBlank()) { Text("Envoyer") }
                    OutlinedButton(onBrowser) { Text("Ouvrir le navigateur") }
                }
                Row(Modifier.fillMaxWidth().padding(top = 16.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text("Derniers envois", Modifier.weight(1f), style = MaterialTheme.typography.titleMedium)
                    if (history.isNotEmpty()) TextButton(onClear) { Text("Tout effacer") }
                }
                if (history.isEmpty()) Quiet("Tes envois apparaîtront ici, pour les relancer d'une touche.")
            }
        }
        items(history, key = { it.uri }) { item ->
            Row(Modifier.fillMaxWidth().padding(vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text(item.title, style = MaterialTheme.typography.bodyLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Quiet(source(item))
                }
                TextButton({ onAgain(item) }) { Text("Relancer") }
                IconButton({ onRemove(item) }) { Icon(Icons.Filled.Close, "Retirer ${item.title}") }
            }
        }
    }
}

private fun source(item: Item): String = when {
    item.isLocal -> "Vidéo du téléphone"
    else -> (LinkRouter.route(item.uri) as? Route.App)?.service?.label ?: LinkRouter.host(item.uri) ?: "Web"
}

@Composable
fun VideosScreen(allowed: Boolean, videos: List<Video>?, modifier: Modifier, onAllow: () -> Unit, onPick: () -> Unit, onSend: (Video) -> Unit, thumbnail: @Composable (Video) -> ImageBitmap?) {
    val context = LocalContext.current
    LazyColumn(modifier.fillMaxSize(), contentPadding = PaddingValues(20.dp, 0.dp, 20.dp, 20.dp)) {
        item {
            Column(Modifier.padding(bottom = 12.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                Title("Vidéos du téléphone")
                Quiet("La télé lit le fichier d'origine, sans perte de qualité.")
                Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    if (!allowed) Button(onAllow) { Text("Afficher mes vidéos") }
                    OutlinedButton(onPick) { Text("Choisir un fichier") }
                }
                if (allowed && videos?.isEmpty() == true) Quiet("Aucune vidéo trouvée sur le téléphone.")
            }
        }
        items(videos.orEmpty(), key = { it.uri }) { v ->
            Row(Modifier.fillMaxWidth().clip(MaterialTheme.shapes.medium).clickable(onClickLabel = "Envoyer à la télé") { onSend(v) }.padding(vertical = 8.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(16.dp)) {
                Box(Modifier.size(112.dp, 63.dp).clip(MaterialTheme.shapes.small).background(MaterialTheme.colorScheme.surfaceVariant)) {
                    thumbnail(v)?.let { Image(it, null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop) }
                }
                Column(Modifier.weight(1f)) {
                    Text(v.name, style = MaterialTheme.typography.bodyLarge, maxLines = 2, overflow = TextOverflow.Ellipsis)
                    Quiet("${duration(v.durationMs)}, ${Formatter.formatShortFileSize(context, v.size)}")
                }
            }
        }
    }
}

private fun duration(ms: Long): String {
    val s = ms / 1000
    return if (s >= 3600) "%d:%02d:%02d".format(s / 3600, s / 60 % 60, s % 60) else "%d:%02d".format(s / 60, s % 60)
}

@Composable
fun RemoteScreen(tv: Tv, state: RemoteClient.State?, connected: Boolean, error: String?, modifier: Modifier, onKey: (Int) -> Unit, onRetry: () -> Unit, onSetup: () -> Unit) {
    Column(modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 20.dp).padding(bottom = 20.dp), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(20.dp)) {
        Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Title(tv.name)
            when {
                tv.pin == null -> { Quiet("Associe d'abord la télé."); Button(onSetup) { Text("Associer la télé") } }
                connected -> Quiet(if (state?.isOn == true) "Allumée" else "En veille")
                error != null -> { Problem(error); OutlinedButton(onRetry) { Text("Réessayer") } }
                else -> Quiet("Connexion en cours")
            }
        }
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Labeled("Marche", connected) { onKey(Keys.POWER) }
            RoundIcon(Icons.AutoMirrored.Filled.ArrowBack, "Retour", connected) { onKey(Keys.BACK) }
            RoundIcon(Icons.Filled.Home, "Accueil", connected) { onKey(Keys.HOME) }
        }
        Surface(shape = CircleShape, color = MaterialTheme.colorScheme.surfaceContainer) {
            Box(Modifier.size(264.dp)) {
                Arrow(Icons.Filled.KeyboardArrowUp, "Haut", Alignment.TopCenter, connected) { onKey(Keys.UP) }
                Arrow(Icons.Filled.KeyboardArrowDown, "Bas", Alignment.BottomCenter, connected) { onKey(Keys.DOWN) }
                Arrow(Icons.AutoMirrored.Filled.KeyboardArrowLeft, "Gauche", Alignment.CenterStart, connected) { onKey(Keys.LEFT) }
                Arrow(Icons.AutoMirrored.Filled.KeyboardArrowRight, "Droite", Alignment.CenterEnd, connected) { onKey(Keys.RIGHT) }
                Button({ onKey(Keys.CENTER) }, Modifier.size(96.dp).align(Alignment.Center), enabled = connected, shape = CircleShape) { Text("OK", style = MaterialTheme.typography.titleLarge) }
            }
        }
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Labeled("Recul", connected) { onKey(Keys.REWIND) }
            Labeled("Lecture / pause", connected) { onKey(Keys.PLAY_PAUSE) }
            Labeled("Avance", connected) { onKey(Keys.FAST_FORWARD) }
        }
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Labeled("Son −", connected) { onKey(Keys.VOLUME_DOWN) }
            Labeled(if (state?.muted == true) "Remettre le son" else "Couper le son", connected) { onKey(Keys.MUTE) }
            Labeled("Son +", connected) { onKey(Keys.VOLUME_UP) }
        }
        if (connected && state != null && state.volumeMax > 0) Quiet(if (state.muted) "Son coupé" else "Volume ${state.volume} sur ${state.volumeMax}")
    }
}

@Composable private fun Labeled(text: String, enabled: Boolean, onClick: () -> Unit) =
    FilledTonalButton(onClick, Modifier.heightIn(min = 52.dp), enabled = enabled, contentPadding = PaddingValues(horizontal = 18.dp)) { Text(text) }

@Composable private fun RoundIcon(icon: ImageVector, label: String, enabled: Boolean, onClick: () -> Unit) =
    FilledTonalIconButton(onClick, Modifier.size(52.dp), enabled = enabled) { Icon(icon, label) }

@Composable private fun BoxScope.Arrow(icon: ImageVector, label: String, align: Alignment, enabled: Boolean, onClick: () -> Unit) =
    IconButton(onClick, Modifier.align(align).size(80.dp), enabled = enabled) { Icon(icon, label, Modifier.size(40.dp)) }

/** Adresse complète si le texte en est une, sinon null. Sans préfixe, on suppose https. */
fun regieUrl(text: String): String? {
    val t = text.trim()
    val url = if ("://" in t) t else "https://$t"
    val uri = runCatching { java.net.URI(url) }.getOrNull() ?: return null
    return url.takeIf { uri.scheme in setOf("http", "https") && !uri.host.isNullOrEmpty() }
}

@Composable
private fun WatchSection(regie: String, onWatch: (String) -> Boolean) {
    var address by rememberSaveable(regie) { mutableStateOf(regie) }
    var error by rememberSaveable { mutableStateOf<String?>(null) }
    fun open() {
        val url = regieUrl(address)
        error = when { url == null -> "Cette adresse n'est pas valable."; onWatch(url) -> null; else -> "Aucun navigateur trouvé sur le téléphone." }
    }
    Column(Modifier.padding(vertical = 8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text("Écran à distance", style = MaterialTheme.typography.titleMedium)
        Quiet("Le PC doit être allumé, et Tailscale actif sur ce téléphone.")
        Button(::open) { Text("Voir l'écran") }
        OutlinedTextField(
            address, { address = it; error = null }, Modifier.fillMaxWidth(), label = { Text("Adresse de la régie") }, placeholder = { Text("https://mon-pc.exemple.ts.net:8443/") }, singleLine = true, isError = error != null,
            supportingText = error?.let { { Text(it) } }, keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri, imeAction = ImeAction.Go), keyboardActions = KeyboardActions { open() },
        )
    }
}

@Composable
fun TvScreen(tv: Tv, found: List<FoundTv>, state: PairState, modifier: Modifier, onStart: (String, String) -> Unit, onCode: (String) -> Unit, onCancel: () -> Unit, regie: String, onWatch: (String) -> Boolean) {
    var host by rememberSaveable(tv.host) { mutableStateOf(tv.host) }
    var code by rememberSaveable(state is PairState.Code) { mutableStateOf("") }
    Column(modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 20.dp).padding(bottom = 20.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Title("Ta télé")
        if (state is PairState.Code) {
            Text("La télé affiche un code à 6 caractères. Recopie-le ici.", style = MaterialTheme.typography.bodyLarge)
            OutlinedTextField(
                code, { v -> code = v.uppercase().filter { it in '0'..'9' || it in 'A'..'F' }.take(6) }, Modifier.fillMaxWidth(), label = { Text("Code affiché") }, singleLine = true, isError = state.error != null,
                supportingText = state.error?.let { { Text(it) } }, textStyle = MaterialTheme.typography.headlineMedium.copy(textAlign = TextAlign.Center),
                keyboardOptions = KeyboardOptions(KeyboardCapitalization.Characters, autoCorrectEnabled = false, keyboardType = KeyboardType.Ascii, imeAction = ImeAction.Done),
                keyboardActions = KeyboardActions { if (code.length == 6) onCode(code) },
            )
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                Button({ onCode(code) }, enabled = code.length == 6 && !state.busy) { Text(if (state.busy) "Vérification" else "Valider") }
                TextButton(onCancel) { Text("Annuler") }
            }
            return@Column
        }
        val idle = state as? PairState.Idle
        when {
            idle?.done == true -> Text("C'est associé. Tu peux envoyer des vidéos à ${tv.name}.", style = MaterialTheme.typography.bodyLarge)
            tv.pin != null -> Quiet("${tv.name} est associée (${tv.host}).")
            else -> Quiet("Allume la télé, puis associe-la une seule fois à ce téléphone. Un code s'affichera à l'écran.")
        }
        idle?.error?.let { Problem(it) }
        WatchSection(regie, onWatch)
        val busy = state is PairState.Connecting
        OutlinedTextField(host, { host = it.trim() }, Modifier.fillMaxWidth(), label = { Text("Adresse IP de la télé") }, placeholder = { Text("192.168.1.50") }, singleLine = true, keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri))
        Button({ onStart(host, found.firstOrNull { it.host == host }?.name ?: tv.name) }, enabled = host.isNotBlank() && !busy) {
            Text(if (busy) "Connexion" else if (tv.pin == null) "Associer" else "Associer à nouveau")
        }
        Text("Télés trouvées sur le Wi-Fi", Modifier.padding(top = 16.dp), style = MaterialTheme.typography.titleMedium)
        if (found.isEmpty()) Quiet("Recherche en cours. La télé doit être allumée.")
        found.forEach { f ->
            Row(Modifier.fillMaxWidth().clickable(enabled = !busy, onClickLabel = "Associer") { host = f.host; onStart(f.host, f.name) }.padding(vertical = 10.dp)) {
                Column { Text(f.name, style = MaterialTheme.typography.bodyLarge); Quiet(f.host) }
            }
        }
    }
}
