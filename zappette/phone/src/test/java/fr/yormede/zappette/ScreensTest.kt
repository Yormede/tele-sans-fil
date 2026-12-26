package fr.yormede.zappette

import android.content.Intent
import android.graphics.Bitmap
import android.graphics.Canvas
import android.view.View
import androidx.activity.ComponentActivity
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performTextInput
import androidx.compose.ui.test.performTextReplacement
import fr.yormede.zappette.core.Keys
import fr.yormede.zappette.core.RemoteClient
import fr.yormede.zappette.ui.*
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import java.io.File

/** Ouvre les vrais écrans et enregistre des captures dans phone/build/captures. */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "w411dp-h891dp-420dpi")
class ScreensTest {
    @get:Rule val rule = createAndroidComposeRule<ComponentActivity>()

    private fun shot(name: String, night: Boolean = false, content: @Composable () -> Unit) {
        if (night) RuntimeEnvironment.setQualifiers("+night")
        rule.setContent { ZappetteTheme { androidx.compose.material3.Surface { content() } } }
        rule.waitForIdle()
        val view: View = rule.activity.window.decorView
        val bitmap = Bitmap.createBitmap(view.width, view.height, Bitmap.Config.ARGB_8888)
        rule.runOnUiThread { view.draw(Canvas(bitmap)) }
        File("build/captures").mkdirs()
        File("build/captures/$name.png").outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }
    private val tv = Tv("192.168.1.50", "TCL 75Q7C", "x")
    private val history = listOf(Item("https://www.youtube.com/watch?v=dQw4w9WgXcQ", "Un titre de vidéo assez long pour être coupé à la fin de la ligne"), Item("content://media/1", "VID_20261224.mp4"))

    @Test fun home() {
        var sent = ""
        shot("accueil") { HomeScreen(history, Modifier, { sent = it; false }, {}, {}, {}, {}) }
        rule.onNodeWithText("Lien de la vidéo").performTextInput("bonjour")
        rule.onNodeWithText("Envoyer").performClick()
        assertEquals("bonjour", sent)
        rule.onNodeWithText("Ce texte ne contient pas de lien.").assertIsDisplayed()
    }
    @Test fun remote() {
        val keys = mutableListOf<Int>()
        shot("telecommande", night = true) { RemoteScreen(tv, RemoteClient.State(true, "", 14, 100), true, null, Modifier, { keys += it }, {}, {}) }
        rule.onNodeWithText("OK").performClick(); rule.onNodeWithText("Couper le son").performClick()
        assertEquals(listOf(Keys.CENTER, Keys.MUTE), keys)
    }
    @Test fun pairingCode() {
        var code = ""
        shot("code") { TvScreen(tv, emptyList(), PairState.Code("h", "n", "Ce code ne correspond pas à celui affiché sur la télé."), Modifier, { _, _ -> }, { code = it }, {}, "", {}) }
        rule.onNodeWithText("Code affiché").performTextInput("e2 a1-b2zz")
        rule.onNodeWithText("Valider").performClick()
        assertEquals("E2A1B2", code)
    }
    @Test fun watchScreen() {
        val opened = mutableListOf<String>()
        shot("tele") { TvScreen(tv, emptyList(), PairState.Idle(), Modifier, { _, _ -> }, {}, {}, "https://pc.exemple.ts.net:8443/", { opened += it }) }
        rule.onNodeWithText("Voir l'écran").performClick()
        rule.onNodeWithText("Adresse de la régie").performTextReplacement("intent://x")
        rule.onNodeWithText("Voir l'écran").performClick()
        rule.onNodeWithText("Cette adresse n'est pas valable.").assertIsDisplayed()
        rule.onNodeWithText("Adresse de la régie").performTextReplacement("pc:8443")
        rule.onNodeWithText("Voir l'écran").performClick()
        assertEquals(listOf("https://pc.exemple.ts.net:8443/", "https://pc:8443"), opened)
    }
    @Test fun regieWithoutTailscale() {
        var tailscale = 0; var retry = 0
        shot("regie_tailscale", night = true) { RegieProblem(RegieFailure.TAILSCALE, true, { tailscale++ }, { retry++ }, {}) }
        rule.onNodeWithText("Tailscale n'est pas connecté").assertIsDisplayed()
        rule.onNodeWithText("Ouvrir Tailscale").performClick(); rule.onNodeWithText("Réessayer").performClick()
        assertEquals(1, tailscale); assertEquals(1, retry)
    }
    @Test fun regiePcOff() {
        shot("regie_pc") { RegieProblem(RegieFailure.PC, true, {}, {}, {}) }
        rule.onNodeWithText("Le PC ne répond pas").assertIsDisplayed(); rule.onNodeWithText("Ouvrir Tailscale").assertDoesNotExist()
    }
    @Test fun videos() = shot("videos", night = true) { VideosScreen(true, listOf(Video("a", "Vacances.mkv", 5_025_000, 4_200_000_000)), Modifier, {}, {}, {}) { null } }
    @Test fun sendFailure() = shot("envoi") { SendCard("Un titre", "TCL 75Q7C", SendState.Failed("La télé ne connaît pas encore ce téléphone. Il faut l'associer.", true), true, {}, {}, {}, {}) }
    @Test fun sendUnconfirmed() = shot("non_confirme") { SendCard("Un titre", "TCL 75Q7C", SendState.Done(Sent("Netflix", false, "Lien envoyé, mais la télé n'a pas confirmé l'ouverture de Netflix.")), true, {}, {}, {}, {}) }
    @Test fun browser() = shot("navigateur") { BrowserScreen("https://exemple.fr/film", false, listOf(Stream("https://cdn.exemple.fr/master.m3u8", "application/x-mpegURL", emptyMap()), Stream("https://cdn.exemple.fr/a.mp4", "video/mp4", emptyMap())), true, null, {}, {}, {}, {}, {}, {}) { androidx.compose.foundation.layout.Box(it) } }
}

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class ActivitiesTest {
    private val context get() = RuntimeEnvironment.getApplication()

    @Test fun mainOpensOnTvTabWhenNotPaired() {
        Robolectric.buildActivity(MainActivity::class.java).setup().use { assertFalse(it.get().isFinishing) }
    }
    @Test fun sharedWebPageGoesToBrowser() {
        val intent = Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, "Un article https://exemple.fr/film")
        Robolectric.buildActivity(ShareActivity::class.java, intent).create().use {
            assertTrue(it.get().isFinishing)
            assertEquals(BrowserActivity::class.java.name, shadowOf(it.get()).nextStartedActivity.component!!.className)
        }
    }
    @Test fun sharedYoutubeLinkStaysOnCard() {
        val intent = Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, "https://youtu.be/dQw4w9WgXcQ")
        Robolectric.buildActivity(ShareActivity::class.java, intent).setup().use { assertFalse(it.get().isFinishing) }
    }
    @Test fun internalSendCannotBeForged() {
        val intent = Intent(context, ShareActivity::class.java).setAction("fr.yormede.zappette.ENVOI").putExtra("u", "content://x")
        Robolectric.buildActivity(ShareActivity::class.java, intent).setup().use { assertNull(shadowOf(it.get()).nextStartedActivity) }
    }
    @Test fun regieOpensInsideTheApp() {
        RegieActivity.open(context, "https://pc.exemple.ts.net:8443/")
        val intent = shadowOf(context).nextStartedActivity
        assertEquals(RegieActivity::class.java.name, intent.component!!.className)
        Robolectric.buildActivity(RegieActivity::class.java, intent).setup().use {
            assertFalse(it.get().isFinishing)
            assertEquals("https://pc.exemple.ts.net:8443/", shadowOf(it.get().web).lastLoadedUrl)
            assertTrue(it.get().web.settings.userAgentString.contains("Zappette/"))
        }
    }
    @Test fun regieLinks() {
        val regie = "https://pc.exemple.ts.net:8443/"
        assertEquals(RegieLink.STAY, regieLink(regie, "https://pc.exemple.ts.net:8443/x"))
        assertEquals(RegieLink.BROWSER, regieLink(regie, "zappette:navigateur"))
        assertEquals(RegieLink.OUTSIDE, regieLink(regie, "https://www.netflix.com/"))
        assertEquals(RegieLink.OUTSIDE, regieLink(regie, "https://pc.exemple.ts.net/"))
        for (u in listOf("intent://x#Intent;end", "file:///data/x", "javascript:alert(1)", "http://www.netflix.com/")) assertEquals(u, RegieLink.REFUSED, regieLink(regie, u))
    }
    @Test fun regieFailures() {
        assertEquals(RegieFailure.TAILSCALE, regieFailure("https://pc.exemple.ts.net:8443/", vpn = false))
        assertEquals(RegieFailure.PC, regieFailure("https://pc.exemple.ts.net:8443/", vpn = true))
        assertEquals(RegieFailure.PC, regieFailure("http://192.168.1.50:8790/", vpn = false))
        assertEquals(RegieFailure.TAILSCALE, regieFailure("https://100.64.1.2:8443/", vpn = false))
    }
    @Test fun browserOpens() { Robolectric.buildActivity(BrowserActivity::class.java).setup().use { assertFalse(it.get().isFinishing) } }
    @Test fun identityAndHistorySurviveRestart() {
        val id = Store.identity().certificate
        Store.addHistory(Item("https://a.b/v.m3u8", "Été", mapOf("Referer" to "https://a.b/"), "application/x-mpegURL"))
        Store.saveRegie("https://autre:1/")
        Store.init(context)
        assertEquals(id, Store.identity().certificate)
        assertEquals("https://autre:1/", Store.regie.value)
        assertEquals("Été", Store.history.value.first().title)
        assertEquals("https://a.b/", Store.history.value.first().headers["Referer"])
        assertEquals("application/x-mpegURL", Store.history.value.first().mime)
    }
}
