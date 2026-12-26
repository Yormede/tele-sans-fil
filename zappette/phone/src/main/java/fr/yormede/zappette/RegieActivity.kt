package fr.yormede.zappette

import android.annotation.SuppressLint
import android.content.ActivityNotFoundException
import android.content.Context
import android.content.Intent
import android.content.pm.ActivityInfo
import android.graphics.Bitmap
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.net.Uri
import android.net.http.SslError
import android.os.Bundle
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.webkit.SslErrorHandler
import android.webkit.WebChromeClient
import android.webkit.WebResourceError
import android.webkit.WebResourceRequest
import android.webkit.WebResourceResponse
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.activity.ComponentActivity
import androidx.activity.addCallback
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import fr.yormede.zappette.ui.ZappetteTheme

enum class RegieFailure { TAILSCALE, PC }
enum class RegieLink { STAY, OUTSIDE, BROWSER, REFUSED }

/** Sans VPN actif, une adresse Tailscale ne peut pas répondre ; sinon, c'est le PC. */
fun regieFailure(url: String, vpn: Boolean): RegieFailure {
    val host = Uri.parse(url).host.orEmpty()
    val tailscale = host.endsWith(".ts.net") || Regex("""100\.(6[4-9]|[7-9]\d|1[01]\d|12[0-7])\.\d+\.\d+""").matches(host)
    return if (tailscale && !vpn) RegieFailure.TAILSCALE else RegieFailure.PC
}

/** La page reste sur la régie. Les autres liens https s'ouvrent dehors, le reste est refusé. */
fun regieLink(regie: String, url: String): RegieLink {
    val a = Uri.parse(regie)
    val b = Uri.parse(url)
    return when {
        url == "zappette:navigateur" -> RegieLink.BROWSER
        a.scheme == b.scheme && a.host == b.host && a.port == b.port -> RegieLink.STAY
        b.scheme == "https" -> RegieLink.OUTSIDE
        else -> RegieLink.REFUSED
    }
}

/** L'écran de la télé dans l'appli. Si la WebView du téléphone ne décode pas la vidéo, la page demande le navigateur. */
class RegieActivity : ComponentActivity() {
    lateinit var web: WebView
        private set
    private lateinit var regie: String
    private var failure by mutableStateOf<RegieFailure?>(null)
    private var loading by mutableStateOf(true)
    private var fullscreen: View? = null
    private var leaveFullscreen: WebChromeClient.CustomViewCallback? = null

    @SuppressLint("SetJavaScriptEnabled")
    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        regie = intent.getStringExtra(URL) ?: return finish()
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        web = WebView(this).apply {
            settings.javaScriptEnabled = true
            settings.allowFileAccess = false
            settings.allowContentAccess = false
            settings.userAgentString += " Zappette/${BuildConfig.VERSION_NAME}"
            setBackgroundColor(android.graphics.Color.rgb(0x10, 0x14, 0x18))
            webViewClient = Client()
            webChromeClient = Chrome()
        }
        onBackPressedDispatcher.addCallback(this) { if (fullscreen != null) leaveFullscreen?.onCustomViewHidden() else finish() }
        setContent {
            ZappetteTheme {
                Surface(Modifier.fillMaxSize(), color = if (failure == null) Color(0xFF101418) else MaterialTheme.colorScheme.background) {
                    Box(Modifier.safeDrawingPadding()) {
                        AndroidView({ web }, Modifier.fillMaxSize())
                        if (loading && failure == null) CircularProgressIndicator(Modifier.align(Alignment.Center))
                        failure?.let { RegieProblem(it, packageManager.getLaunchIntentForPackage(TAILSCALE) != null, ::openTailscale, ::load, ::finish) }
                    }
                }
            }
        }
        load()
    }

    private fun load() { failure = null; loading = true; web.loadUrl(regie) }

    private fun fail() {
        val manager = getSystemService(ConnectivityManager::class.java)
        @Suppress("DEPRECATION") // la liste complète : le VPN n'est pas toujours le réseau par défaut
        val vpn = manager.allNetworks.any { manager.getNetworkCapabilities(it)?.hasTransport(NetworkCapabilities.TRANSPORT_VPN) == true }
        loading = false
        failure = regieFailure(regie, vpn)
    }

    private fun openTailscale() { packageManager.getLaunchIntentForPackage(TAILSCALE)?.let(::startActivity) }

    private fun outside(url: Uri): Boolean = try {
        startActivity(Intent(Intent.ACTION_VIEW, url).addCategory(Intent.CATEGORY_BROWSABLE)); true
    } catch (_: ActivityNotFoundException) { false }

    private inner class Client : WebViewClient() {
        override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest): Boolean = when (regieLink(regie, request.url.toString())) {
            RegieLink.STAY -> false
            RegieLink.OUTSIDE -> { if (request.hasGesture()) outside(request.url); true }
            RegieLink.BROWSER -> { if (outside(Uri.parse(regie))) finish(); true }
            RegieLink.REFUSED -> true
        }
        override fun onPageStarted(view: WebView, url: String, favicon: Bitmap?) { loading = true }
        override fun onPageFinished(view: WebView, url: String) { loading = false }
        override fun onReceivedError(view: WebView, request: WebResourceRequest, error: WebResourceError) { if (request.isForMainFrame) fail() }
        override fun onReceivedSslError(view: WebView, handler: SslErrorHandler, error: SslError) { handler.cancel(); fail() }
        // Tailscale répond 502 quand la régie est arrêtée sur le PC.
        override fun onReceivedHttpError(view: WebView, request: WebResourceRequest, response: WebResourceResponse) { if (request.isForMainFrame) fail() }
    }

    private inner class Chrome : WebChromeClient() {
        override fun onShowCustomView(view: View, callback: CustomViewCallback) {
            if (fullscreen != null) return callback.onCustomViewHidden()
            fullscreen = view; leaveFullscreen = callback
            (window.decorView as ViewGroup).addView(view, ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
            WindowCompat.getInsetsController(window, view).apply {
                systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
                hide(WindowInsetsCompat.Type.systemBars())
            }
            requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
        }
        override fun onHideCustomView() {
            val view = fullscreen ?: return
            (window.decorView as ViewGroup).removeView(view)
            fullscreen = null; leaveFullscreen = null
            WindowCompat.getInsetsController(window, web).show(WindowInsetsCompat.Type.systemBars())
            requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
        }
    }

    // En pause, la page se dit masquée et la régie arrête la capture.
    override fun onPause() { if (::web.isInitialized) web.onPause(); super.onPause() }
    override fun onResume() {
        super.onResume()
        if (!::web.isInitialized) return
        web.onResume()
        if (failure != null) load() // retour de Tailscale
    }
    override fun onDestroy() { if (::web.isInitialized) web.destroy(); super.onDestroy() }

    companion object {
        private const val URL = "url"
        private const val TAILSCALE = "com.tailscale.ipn"
        fun open(context: Context, url: String) =
            context.startActivity(Intent(context, RegieActivity::class.java).putExtra(URL, url).apply { if (context !is android.app.Activity) addFlags(Intent.FLAG_ACTIVITY_NEW_TASK) })
    }
}

@Composable
fun RegieProblem(failure: RegieFailure, hasTailscale: Boolean, onTailscale: () -> Unit, onRetry: () -> Unit, onClose: () -> Unit) = Surface(Modifier.fillMaxSize()) {
    Column(Modifier.fillMaxSize().padding(24.dp), Arrangement.spacedBy(16.dp, Alignment.CenterVertically), Alignment.CenterHorizontally) {
        val tailscale = failure == RegieFailure.TAILSCALE
        Text(if (tailscale) "Tailscale n'est pas connecté" else "Le PC ne répond pas", style = MaterialTheme.typography.headlineSmall, textAlign = TextAlign.Center)
        Text(
            when {
                tailscale && hasTailscale -> "Ouvre Tailscale, active la connexion, puis reviens ici."
                tailscale -> "Installe Tailscale sur ce téléphone et connecte-toi avec le même compte que sur le PC."
                else -> "Il est peut-être éteint ou en veille, ou la régie n'est pas lancée."
            },
            Modifier.widthIn(max = 420.dp), style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.onSurfaceVariant, textAlign = TextAlign.Center,
        )
        if (tailscale && hasTailscale) { Button(onTailscale) { Text("Ouvrir Tailscale") }; OutlinedButton(onRetry) { Text("Réessayer") } }
        else Button(onRetry) { Text("Réessayer") }
        TextButton(onClose) { Text("Fermer") }
    }
}
