package fr.yormede.zappette.tv

import android.app.Activity
import android.content.Intent
import android.hardware.display.DisplayManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.util.Log
import android.view.KeyEvent
import android.view.Surface
import android.view.SurfaceView
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.widget.TextView
import androidx.annotation.OptIn
import androidx.media3.common.AudioAttributes
import androidx.media3.common.C
import androidx.media3.common.Format
import androidx.media3.common.MediaItem
import androidx.media3.common.MediaMetadata
import androidx.media3.common.PlaybackException
import androidx.media3.common.Player
import androidx.media3.common.Tracks
import androidx.media3.common.util.UnstableApi
import androidx.media3.datasource.DefaultHttpDataSource
import androidx.media3.datasource.ResolvingDataSource
import androidx.media3.exoplayer.DefaultLoadControl
import androidx.media3.exoplayer.DefaultRenderersFactory
import androidx.media3.exoplayer.ExoPlayer
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory
import androidx.media3.exoplayer.trackselection.DefaultTrackSelector
import androidx.media3.session.MediaSession
import androidx.media3.ui.PlayerView

@OptIn(UnstableApi::class)
class PlayerActivity : Activity() {
    private lateinit var view: PlayerView
    private lateinit var titleView: TextView
    private lateinit var message: TextView
    private lateinit var resume: Resume
    private var player: ExoPlayer? = null
    private var session: MediaSession? = null
    private var request: PlayRequest? = null
    private var link: String? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.player)
        resume = Resume(this)
        titleView = findViewById(R.id.title)
        message = findViewById(R.id.message)
        view = findViewById(R.id.player)
        view.controllerShowTimeoutMs = 4000
        view.setControllerVisibilityListener(PlayerView.ControllerVisibilityListener { v ->
            titleView.visibility = if (v == View.VISIBLE && request?.title != null) View.VISIBLE else View.GONE
        })
        if (Build.VERSION.SDK_INT >= 30) window.insetsController?.run {
            systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            hide(WindowInsets.Type.systemBars())
        }
        read(intent)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        release()
        read(intent)
        // onStart ne suit pas toujours onNewIntent quand le lecteur est déjà à l'écran.
        if (started) play()
    }

    private var started = false
    override fun onStart() { super.onStart(); started = true; play() }
    override fun onStop() { started = false; release(); super.onStop() }

    private fun read(intent: Intent) {
        link = intent.dataString
        request = link?.let(PlayRequest::parse)
        titleView.text = request?.title
    }

    private fun play() {
        if (player != null) return
        val request = request ?: return show("Ce lien n'est pas une vidéo lisible par Zappette.")
        message.visibility = View.GONE
        resume.lastLink = link

        val plain = request.headers.filterKeys { !it.equals("cookie", true) && !it.equals("user-agent", true) }
        val cookie = request.headers.entries.firstOrNull { it.key.equals("cookie", true) }?.value
        val http = DefaultHttpDataSource.Factory()
            .setAllowCrossProtocolRedirects(true)
            .setConnectTimeoutMs(10_000)
            .setReadTimeoutMs(20_000)
            .setDefaultRequestProperties(plain)
        request.headers.entries.firstOrNull { it.key.equals("user-agent", true) }?.let { http.setUserAgent(it.value) }
        // Les cookies ne partent que vers le site qui les a posés, pas vers les autres serveurs du flux.
        val source = ResolvingDataSource.Factory(http) { spec ->
            val host = spec.uri.host?.lowercase()
            if (cookie != null && host != null && (host == request.host || host.endsWith("." + request.host)))
                spec.withAdditionalHeaders(mapOf("Cookie" to cookie)) else spec
        }

        val selector = DefaultTrackSelector(this)
        selector.setParameters(
            selector.buildUponParameters()
                // L'interface est en 1080p mais la dalle en 4K : ne pas limiter la définition à l'interface.
                .clearViewportSizeConstraints()
                .clearVideoSizeConstraints()
                .setPreferredAudioLanguages("fr")
                .setPreferredTextLanguage("fr"),
        )
        val load = DefaultLoadControl.Builder()
            .setBufferDurationsMs(20_000, 50_000, 1_500, 3_000)
            // Processus 32 bits : la mémoire tampon est bornée.
            .setTargetBufferBytes(80 * 1024 * 1024)
            .setPrioritizeTimeOverSizeThresholds(false)
            .build()
        val player = ExoPlayer.Builder(this, DefaultRenderersFactory(this).setEnableDecoderFallback(true))
            .setMediaSourceFactory(DefaultMediaSourceFactory(source))
            .setTrackSelector(selector)
            .setLoadControl(load)
            // USAGE_MEDIA + MOVIE laisse ExoPlayer envoyer Dolby/DTS tels quels quand la sortie l'accepte.
            .setAudioAttributes(AudioAttributes.Builder().setUsage(C.USAGE_MEDIA).setContentType(C.AUDIO_CONTENT_TYPE_MOVIE).build(), true)
            .setHandleAudioBecomingNoisy(true)
            .setWakeMode(C.WAKE_MODE_NETWORK)
            .setSeekBackIncrementMs(10_000)
            .setSeekForwardIncrementMs(10_000)
            .build()
        this.player = player
        player.addListener(Listener(player, request))
        view.player = player
        session = MediaSession.Builder(this, player).build()

        val item = MediaItem.Builder().setUri(request.url).setMimeType(request.mime)
            .setMediaMetadata(MediaMetadata.Builder().setTitle(request.title ?: getString(R.string.untitled)).build()).build()
        player.setMediaItem(item, resume.position(request.resumeId).takeIf { it > 0 } ?: C.TIME_UNSET)
        player.playWhenReady = true
        player.prepare()
    }

    private inner class Listener(private val player: ExoPlayer, private val request: PlayRequest) : Player.Listener {
        override fun onIsPlayingChanged(isPlaying: Boolean) {
            view.keepScreenOn = isPlaying
            if (!isPlaying) save()
        }

        override fun onPlaybackStateChanged(state: Int) {
            if (state == Player.STATE_ENDED) { save(); finish() }
        }

        override fun onTracksChanged(tracks: Tracks) {
            if (tracks.isEmpty) return
            matchFrameRate(player.videoFormat ?: selected(tracks, C.TRACK_TYPE_VIDEO))
            val video = tracks.containsType(C.TRACK_TYPE_VIDEO) && !tracks.isTypeSupported(C.TRACK_TYPE_VIDEO, true)
            val audio = tracks.containsType(C.TRACK_TYPE_AUDIO) && !tracks.isTypeSupported(C.TRACK_TYPE_AUDIO, true)
            when {
                video -> show("La télé ne sait pas décoder cette image (${codec(tracks, C.TRACK_TYPE_VIDEO)}).")
                audio -> show("La télé ne sait pas décoder ce son (${codec(tracks, C.TRACK_TYPE_AUDIO)}). La vidéo continue sans le son.", 8000)
            }
        }

        override fun onVideoSizeChanged(size: androidx.media3.common.VideoSize) {
            val f = player.videoFormat
            Log.i(TAG, "video ${size.width}x${size.height} ${f?.sampleMimeType} ${f?.codecs} ${f?.frameRate} i/s, audio ${player.audioFormat?.sampleMimeType} ${player.audioFormat?.channelCount} canaux")
        }

        override fun onPlayerError(error: PlaybackException) {
            Log.w(TAG, "Lecture impossible : ${error.errorCodeName}", error)
            save()
            show(explain(error))
        }

        private fun save() = resume.save(request.resumeId, player.currentPosition, player.duration)
    }

    private fun selected(tracks: Tracks, type: Int): Format? = tracks.groups.firstOrNull { it.type == type && it.isSelected }
        ?.let { g -> (0 until g.length).firstOrNull { g.isTrackSelected(it) }?.let(g::getTrackFormat) }

    private fun codec(tracks: Tracks, type: Int): String = tracks.groups.firstOrNull { it.type == type }?.getTrackFormat(0)
        ?.let { it.codecs ?: it.sampleMimeType }?.substringAfter('/') ?: "format inconnu"

    /**
     * ExoPlayer ne change la fréquence de l'écran que si c'est invisible. Si le réglage de la télé
     * est « toujours », on demande le vrai changement, au prix d'un court écran noir au début.
     */
    private fun matchFrameRate(format: Format?) {
        val player = player ?: return
        val rate = format?.frameRate ?: return
        if (Build.VERSION.SDK_INT < 31 || rate <= 0) return
        val preference = getSystemService(DisplayManager::class.java).matchContentFrameRateUserPreference
        if (preference != DisplayManager.MATCH_CONTENT_FRAMERATE_ALWAYS) return
        player.videoChangeFrameRateStrategy = C.VIDEO_CHANGE_FRAME_RATE_STRATEGY_OFF
        val surface = (view.videoSurfaceView as? SurfaceView)?.holder?.surface?.takeIf { it.isValid } ?: return
        runCatching { surface.setFrameRate(rate, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE, Surface.CHANGE_FRAME_RATE_ALWAYS) }
    }

    private fun explain(e: PlaybackException): String = when (e.errorCode) {
        PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_FAILED, PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_TIMEOUT ->
            "Impossible de joindre la vidéo. Si elle vient du téléphone, vérifie qu'il est sur le même Wi-Fi et renvoie-la."
        PlaybackException.ERROR_CODE_IO_BAD_HTTP_STATUS -> "Le site refuse de donner la vidéo (lien expiré ou réservé). Renvoie-la depuis le téléphone."
        PlaybackException.ERROR_CODE_DECODING_FORMAT_UNSUPPORTED, PlaybackException.ERROR_CODE_DECODER_INIT_FAILED,
        PlaybackException.ERROR_CODE_DECODING_FORMAT_EXCEEDS_CAPABILITIES, PlaybackException.ERROR_CODE_DECODING_FAILED ->
            "La télé ne sait pas décoder cette vidéo."
        PlaybackException.ERROR_CODE_PARSING_CONTAINER_UNSUPPORTED, PlaybackException.ERROR_CODE_PARSING_CONTAINER_MALFORMED,
        PlaybackException.ERROR_CODE_PARSING_MANIFEST_MALFORMED, PlaybackException.ERROR_CODE_PARSING_MANIFEST_UNSUPPORTED ->
            "Ce lien ne contient pas une vidéo lisible."
        in PlaybackException.ERROR_CODE_DRM_UNSPECIFIED..PlaybackException.ERROR_CODE_DRM_LICENSE_EXPIRED ->
            "Cette vidéo est protégée. Ouvre-la dans l'appli officielle du site."
        else -> "Lecture impossible (${e.errorCodeName})."
    }

    private fun show(text: String, hideAfterMs: Long = 0) {
        message.text = if (hideAfterMs > 0) text else "$text\n${getString(R.string.back_hint)}"
        message.visibility = View.VISIBLE
        if (hideAfterMs > 0) message.postDelayed({ message.visibility = View.GONE }, hideAfterMs) else view.hideController()
    }

    /** Commandes masquées : OK met en pause, gauche et droite avancent de 10 s. */
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        val player = player
        if (player != null && !view.isControllerFullyVisible) {
            val handled = when (event.keyCode) {
                KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER -> ({ player.playWhenReady = !player.playWhenReady })
                KeyEvent.KEYCODE_DPAD_LEFT -> ({ player.seekBack() })
                KeyEvent.KEYCODE_DPAD_RIGHT -> ({ player.seekForward() })
                else -> null
            }
            if (handled != null) {
                if (event.action == KeyEvent.ACTION_DOWN) { handled(); view.showController() }
                return true
            }
        }
        if (event.keyCode == KeyEvent.KEYCODE_BACK && view.isControllerFullyVisible && player?.isPlaying == true) {
            if (event.action == KeyEvent.ACTION_UP) view.hideController()
            return true
        }
        return (event.keyCode != KeyEvent.KEYCODE_BACK && view.dispatchKeyEvent(event)) || super.dispatchKeyEvent(event)
    }

    private fun release() {
        val player = player ?: return
        request?.let { resume.save(it.resumeId, player.currentPosition, player.duration) }
        this.player = null
        view.player = null
        session?.release(); session = null
        player.release()
        view.keepScreenOn = false
    }

    private companion object { const val TAG = "Zappette" }
}
