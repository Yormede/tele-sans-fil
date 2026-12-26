package fr.yormede.zappette

import android.annotation.SuppressLint
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.os.Bundle
import android.webkit.CookieManager
import android.webkit.PermissionRequest
import android.webkit.WebChromeClient
import android.webkit.WebResourceRequest
import android.webkit.WebResourceResponse
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.activity.ComponentActivity
import androidx.activity.addCallback
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import fr.yormede.zappette.core.LinkRouter
import fr.yormede.zappette.core.Route
import fr.yormede.zappette.ui.ZappetteTheme
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONTokener

data class Stream(val url: String, val mime: String, val headers: Map<String, String>) {
    val label get() = when (mime) { "application/x-mpegURL" -> "Flux HLS"; "application/dash+xml" -> "Flux DASH"; else -> "Fichier vidéo" }
}

/** Navigateur qui repère les vidéos non protégées de la page. Il ne modifie aucune requête. */
class BrowserActivity : ComponentActivity() {
    private lateinit var web: WebView
    private var address by mutableStateOf("")
    private var pageUrl by mutableStateOf("")
    private var loading by mutableStateOf(false)
    private var protectedPage by mutableStateOf(false)
    private val streams = mutableStateListOf<Stream>()

    @SuppressLint("SetJavaScriptEnabled")
    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        web = WebView(this).apply {
            settings.javaScriptEnabled = true
            settings.domStorageEnabled = true
            settings.allowFileAccess = false
            settings.allowContentAccess = false
            settings.useWideViewPort = true
            settings.loadWithOverviewMode = true
            CookieManager.getInstance().setAcceptThirdPartyCookies(this, true)
            webViewClient = Client(settings.userAgentString)
            webChromeClient = object : WebChromeClient() {
                override fun onPermissionRequest(request: PermissionRequest) {
                    // La page demande un module DRM : on le dit et on refuse, comme toute autre autorisation.
                    if (PermissionRequest.RESOURCE_PROTECTED_MEDIA_ID in request.resources) runOnUiThread { protectedPage = true }
                    request.deny()
                }
            }
        }
        onBackPressedDispatcher.addCallback(this) { if (web.canGoBack()) web.goBack() else finish() }
        setContent {
            ZappetteTheme {
                BrowserScreen(
                    address, loading, streams, protectedPage, (LinkRouter.route(pageUrl) as? Route.App)?.service?.label,
                    onAddress = { address = it }, onGo = { go(address) }, onClose = ::finish, onReload = { web.reload() },
                    onSend = { ShareActivity.start(this, Item(it.url, title(), it.headers, it.mime)) },
                    onOpenApp = { ShareActivity.start(this, Item(pageUrl, title())) },
                ) { AndroidView({ web }, it) }
            }
        }
        lifecycleScope.launch { repeatOnLifecycle(Lifecycle.State.RESUMED) { while (true) { delay(2000); inspectVideoTags() } } }
        go(intent.getStringExtra(URL).orEmpty())
    }

    private fun title() = web.title?.takeIf { it.isNotBlank() } ?: LinkRouter.host(pageUrl) ?: "Vidéo"

    private fun go(text: String) {
        val t = text.trim()
        web.loadUrl(
            when {
                t.isEmpty() -> "https://duckduckgo.com/"
                t.startsWith("http://", true) || t.startsWith("https://", true) -> t
                ' ' !in t && '.' in t -> "https://$t"
                else -> "https://duckduckgo.com/?q=" + LinkRouter.encode(t)
            },
        )
    }

    private fun found(stream: Stream) {
        if (streams.size < 30 && streams.none { it.url == stream.url }) {
            // Un manifeste contient toutes les qualités : il passe avant les fichiers isolés.
            if (stream.mime.startsWith("application/")) streams.add(streams.count { it.mime.startsWith("application/") }, stream) else streams.add(stream)
        }
    }

    private fun inspectVideoTags() {
        val js = "JSON.stringify([...document.querySelectorAll('video,video source')].map(v=>v.currentSrc||v.src||'').filter(u=>/^https?:/.test(u)))"
        val page = pageUrl
        val agent = web.settings.userAgentString
        web.evaluateJavascript(js) { result ->
            runCatching {
                val list = JSONArray(JSONTokener(result).nextValue() as String)
                for (i in 0 until list.length()) list.getString(i).let { found(Stream(it, LinkRouter.streamMime(it) ?: "video/mp4", mapOf("Referer" to page, "User-Agent" to agent))) }
            }
        }
    }

    private inner class Client(private val agent: String) : WebViewClient() {
        override fun shouldInterceptRequest(view: WebView, request: WebResourceRequest): WebResourceResponse? {
            val url = request.url.toString()
            val mime = LinkRouter.streamMime(url)
            if (mime != null && request.method == "GET") {
                val sent = request.requestHeaders
                fun header(name: String) = sent.entries.firstOrNull { it.key.equals(name, true) }?.value
                val headers = buildMap {
                    (header("Referer") ?: pageUrl.takeIf { it.isNotEmpty() })?.let { put("Referer", it) }
                    header("Origin")?.let { put("Origin", it) }
                    put("User-Agent", header("User-Agent") ?: agent)
                }
                runOnUiThread { found(Stream(url, mime, headers)) }
            }
            return null
        }

        override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest): Boolean =
            request.url.scheme?.lowercase() !in setOf("http", "https", "about", "blob", "data")

        override fun onPageStarted(view: WebView, url: String, favicon: Bitmap?) {
            streams.clear(); protectedPage = false; loading = true; pageUrl = url; address = url
        }
        override fun onPageFinished(view: WebView, url: String) { loading = false }
        override fun doUpdateVisitedHistory(view: WebView, url: String, isReload: Boolean) {
            // Les sites à page unique changent de vidéo sans recharger.
            if (url != pageUrl) { if (!loading) streams.clear(); pageUrl = url; address = url }
        }
    }

    override fun onPause() { web.onPause(); super.onPause() }
    override fun onResume() { super.onResume(); web.onResume() }
    override fun onDestroy() { web.destroy(); super.onDestroy() }

    companion object {
        private const val URL = "url"
        fun open(context: Context, url: String = "") = context.startActivity(Intent(context, BrowserActivity::class.java).putExtra(URL, url))
    }
}

@Composable
fun BrowserScreen(
    address: String, loading: Boolean, streams: List<Stream>, protectedPage: Boolean, app: String?,
    onAddress: (String) -> Unit, onGo: () -> Unit, onClose: () -> Unit, onReload: () -> Unit,
    onSend: (Stream) -> Unit, onOpenApp: () -> Unit, page: @Composable (Modifier) -> Unit,
) = Surface(Modifier.fillMaxSize()) {
    val focus = LocalFocusManager.current
    Column(Modifier.fillMaxSize().safeDrawingPadding()) {
        Row(Modifier.fillMaxWidth().padding(4.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClose) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Quitter le navigateur") }
            OutlinedTextField(
                address, onAddress, Modifier.weight(1f), singleLine = true, placeholder = { Text("Adresse ou recherche") },
                textStyle = MaterialTheme.typography.bodyMedium,
                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri, imeAction = ImeAction.Go),
                keyboardActions = KeyboardActions { focus.clearFocus(); onGo() },
            )
            IconButton(onReload) { Icon(Icons.Filled.Refresh, "Recharger") }
        }
        if (loading) LinearProgressIndicator(Modifier.fillMaxWidth())
        page(Modifier.weight(1f).fillMaxWidth())
        Surface(color = MaterialTheme.colorScheme.surfaceContainer) {
            Column(Modifier.fillMaxWidth().padding(16.dp, 12.dp)) {
                when {
                    app != null -> Button(onOpenApp, Modifier.fillMaxWidth()) { Text("Ouvrir dans $app sur la télé") }
                    streams.size == 1 -> Button({ onSend(streams[0]) }, Modifier.fillMaxWidth()) { Text("Envoyer à la télé") }
                    streams.isNotEmpty() -> {
                        Text("${streams.size} vidéos repérées. Touche celle à envoyer.", style = MaterialTheme.typography.titleSmall)
                        LazyColumn(Modifier.heightIn(max = 180.dp)) {
                            items(streams, key = { it.url }) { s ->
                                Column(Modifier.fillMaxWidth().clickable { onSend(s) }.padding(vertical = 10.dp)) {
                                    Text(s.label, style = MaterialTheme.typography.bodyLarge)
                                    Text(s.url.substringAfter("://"), style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis, color = MaterialTheme.colorScheme.onSurfaceVariant)
                                }
                            }
                        }
                    }
                    !protectedPage -> Text("Lance la vidéo dans la page : elle apparaîtra ici.", style = MaterialTheme.typography.bodyMedium)
                }
                if (protectedPage) Text("Cette page protège ses vidéos (DRM). Celles-là ne peuvent pas être envoyées : utilise l'appli officielle sur la télé.", style = MaterialTheme.typography.bodyMedium)
            }
        }
    }
}
