package fr.yormede.zappette

import android.Manifest
import android.content.ContentUris
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.MediaStore
import android.util.Size
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.padding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.Star
import androidx.compose.material3.Icon
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.platform.LocalContext
import androidx.core.content.ContextCompat
import androidx.lifecycle.compose.LifecycleResumeEffect
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import fr.yormede.zappette.core.LinkRouter
import fr.yormede.zappette.core.PairingClient
import fr.yormede.zappette.ui.HomeScreen
import fr.yormede.zappette.ui.PairState
import fr.yormede.zappette.ui.RemoteScreen
import fr.yormede.zappette.ui.TvScreen
import fr.yormede.zappette.ui.Video
import fr.yormede.zappette.ui.VideosScreen
import fr.yormede.zappette.ui.ZappetteTheme
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.catch
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

class MainActivity : ComponentActivity() {
    private var tab by mutableIntStateOf(0)

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        tab = savedInstanceState?.getInt(TAB) ?: if (Store.tv.value.pin == null) TV else intent.getIntExtra(TAB, 0)
        setContent { ZappetteTheme { Main(tab) { tab = it } } }
    }

    override fun onNewIntent(intent: Intent) { super.onNewIntent(intent); if (intent.hasExtra(TAB)) tab = intent.getIntExtra(TAB, 0) }
    override fun onSaveInstanceState(outState: Bundle) { super.onSaveInstanceState(outState); outState.putInt(TAB, tab) }

    companion object {
        private const val TAB = "onglet"
        const val TV = 3
        fun tvIntent(context: Context): Intent = Intent(context, MainActivity::class.java).putExtra(TAB, TV)
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP)
    }
}

@Composable
private fun Main(tab: Int, onTab: (Int) -> Unit) {
    Scaffold(bottomBar = {
        NavigationBar {
            listOf("Envoyer" to Icons.Filled.Home, "Vidéos" to Icons.Filled.PlayArrow, "Télécommande" to Icons.Filled.Star, "Télé" to Icons.Filled.Settings)
                .forEachIndexed { i, (label, icon) -> NavigationBarItem(tab == i, { onTab(i) }, { Icon(icon, null) }, label = { Text(label) }) }
        }
    }) { padding ->
        val modifier = Modifier.padding(padding)
        when (tab) {
            0 -> HomeTab(modifier)
            1 -> VideosTab(modifier)
            2 -> RemoteTab(modifier) { onTab(MainActivity.TV) }
            else -> TvTab(modifier)
        }
    }
}

@Composable
private fun HomeTab(modifier: Modifier) {
    val context = LocalContext.current
    val history by Store.history.collectAsStateWithLifecycle()
    HomeScreen(
        history, modifier,
        onSend = { text ->
            val url = LinkRouter.extractUrl(text) ?: text.trim().takeIf { '.' in it && ' ' !in it }?.let { LinkRouter.extractUrl("https://$it") }
            if (url != null) ShareActivity.start(context, Item(url, LinkRouter.host(url) ?: url))
            url != null
        },
        onBrowser = { BrowserActivity.open(context) },
        onAgain = { ShareActivity.start(context, it) },
        onRemove = Store::removeHistory,
        onClear = Store::clearHistory,
    )
}

private val videoPermissions = when {
    Build.VERSION.SDK_INT >= 34 -> arrayOf(Manifest.permission.READ_MEDIA_VIDEO, Manifest.permission.READ_MEDIA_VISUAL_USER_SELECTED)
    Build.VERSION.SDK_INT >= 33 -> arrayOf(Manifest.permission.READ_MEDIA_VIDEO)
    else -> arrayOf(Manifest.permission.READ_EXTERNAL_STORAGE)
}

@Composable
private fun VideosTab(modifier: Modifier) {
    val context = LocalContext.current
    fun granted() = videoPermissions.any { ContextCompat.checkSelfPermission(context, it) == PackageManager.PERMISSION_GRANTED }
    var allowed by remember { mutableStateOf(granted()) }
    var refresh by remember { mutableIntStateOf(0) }
    LifecycleResumeEffect(Unit) { allowed = granted(); refresh++; onPauseOrDispose { } }
    val ask = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { allowed = granted(); refresh++ }
    val pick = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) {
            // Garde l'accès pour pouvoir relancer la vidéo depuis l'historique.
            runCatching { context.contentResolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION) }
            ShareActivity.start(context, Item(uri.toString(), LocalShare.name(context, uri)))
        }
    }
    val videos by produceState<List<Video>?>(null, allowed, refresh) { value = if (allowed) withContext(Dispatchers.IO) { videos(context) } else null }
    VideosScreen(
        allowed, videos, modifier,
        onAllow = { ask.launch(videoPermissions) },
        onPick = { pick.launch(arrayOf("video/*")) },
        onSend = { ShareActivity.start(context, Item(it.uri, it.name)) },
        thumbnail = { v ->
            val image by produceState<Bitmap?>(null, v.uri) {
                value = if (Build.VERSION.SDK_INT < 29) null
                else withContext(Dispatchers.IO) { runCatching { context.contentResolver.loadThumbnail(Uri.parse(v.uri), Size(320, 180), null) }.getOrNull() }
            }
            image?.asImageBitmap()
        },
    )
}

private fun videos(context: Context): List<Video> {
    val columns = arrayOf(MediaStore.Video.Media._ID, MediaStore.Video.Media.DISPLAY_NAME, MediaStore.Video.Media.DURATION, MediaStore.Video.Media.SIZE)
    val base = MediaStore.Video.Media.EXTERNAL_CONTENT_URI
    return runCatching {
        context.contentResolver.query(base, columns, null, null, "${MediaStore.Video.Media.DATE_ADDED} DESC")?.use { c ->
            buildList { while (c.moveToNext()) add(Video(ContentUris.withAppendedId(base, c.getLong(0)).toString(), c.getString(1) ?: "Vidéo", c.getLong(2), c.getLong(3))) }
        }
    }.getOrNull() ?: emptyList()
}

@Composable
private fun RemoteTab(modifier: Modifier, onSetup: () -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val client by TvLink.client.collectAsStateWithLifecycle()
    val state by (remember(client) { client?.state ?: flowOf(null) }).collectAsStateWithLifecycle(null)
    var error by remember { mutableStateOf<String?>(null) }
    val connected = state?.open == true
    var attempt by remember { mutableIntStateOf(0) }
    LifecycleResumeEffect(Unit) { attempt++; onPauseOrDispose { } }
    LaunchedEffect(attempt) { error = runCatching { TvLink.connect(context) }.exceptionOrNull()?.message }
    RemoteScreen(
        Store.tv.collectAsStateWithLifecycle().value, state, connected, error, modifier,
        onKey = { code -> scope.launch { error = runCatching { TvLink.key(context, code) }.exceptionOrNull()?.message } },
        onRetry = { error = null; attempt++ },
        onSetup = onSetup,
    )
}

@Composable
private fun TvTab(modifier: Modifier) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val tv by Store.tv.collectAsStateWithLifecycle()
    val regie by Store.regie.collectAsStateWithLifecycle()
    val found = remember { mutableStateListOf<FoundTv>() }
    var state by remember { mutableStateOf<PairState>(PairState.Idle()) }
    var pairing by remember { mutableStateOf<PairingClient?>(null) }
    val notifications = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { }
    LaunchedEffect(Unit) { TvFinder.search(context).catch { }.collect { if (it !in found) found += it } }
    androidx.compose.runtime.DisposableEffect(Unit) { onDispose { pairing?.close() } }
    TvScreen(
        tv, found, state, modifier,
        onStart = { host, name ->
            state = PairState.Connecting
            scope.launch {
                state = try {
                    pairing?.close()
                    pairing = TvLink.startPairing(host)
                    PairState.Code(host, name)
                } catch (e: java.io.IOException) { PairState.Idle(e.message) }
            }
        },
        onCode = { code ->
            val current = state as? PairState.Code
            val session = pairing
            if (current != null && session != null) scope.launch {
                state = current.copy(busy = true, error = null)
                state = try {
                    TvLink.finishPairing(session, code, current.host, current.name)
                    pairing = null
                    if (Build.VERSION.SDK_INT >= 33) notifications.launch(Manifest.permission.POST_NOTIFICATIONS)
                    PairState.Idle(done = true)
                } catch (e: fr.yormede.zappette.core.TvError.BadCode) {
                    current.copy(error = e.message)
                } catch (e: java.io.IOException) { PairState.Idle(e.message) }
            }
        },
        onCancel = { pairing?.close(); pairing = null; state = PairState.Idle() },
        regie = regie,
        onWatch = { url ->
            Store.saveRegie(url)
            try { context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)).addCategory(Intent.CATEGORY_BROWSABLE)); true }
            catch (_: android.content.ActivityNotFoundException) { false }
        },
    )
}
