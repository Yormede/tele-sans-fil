package fr.telesansfil.recepteur;

import android.app.Activity;
import android.content.Context;
import android.graphics.Color;
import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.net.wifi.WifiManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.Display;
import android.view.KeyEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.NetworkInterface;
import java.util.Collections;

/** Un seul écran : l'accueil avec le code d'association, puis l'image du PC en plein écran. */
public final class MainActivity extends Activity implements SurfaceHolder.Callback {
    static { System.loadLibrary("recepteur"); }

    private static native boolean start(Surface s, String dir, String name);
    private static native void stop();
    private static native void caps(int c);   // 1 : HDR10 accepté
    private static native void detach();
    /** Pour débloquer l'image : 1 recréer la surface, 2 refaire la vue entière. */
    private static native int ask();
    private static native void journal(String dir);
    private static native void note(String s);
    private static native void health(int uiLate, int dbm, int mbps, int mhz, int heat);
    private static native void measureSound();
    /** Essais contre le gel : voir essai_file.hpp. */
    private static native void testQueue(android.view.SurfaceControl view, int layer, int skip, int now);
    private static native void testBlock(int seconds, int heal);
    private static native void testSound(int ms);
    private static native void sound(int usage, int content, int bursts, int perf, int exclusive);
    private static native void command(int c);   // 1 accepter, 2 refuser, 3 arrêter, 5 continuer sans son, 11 à 13 touches transmises au PC, qui dessine le menu dans l'image : OK, Retour, son coupé, gauche, droite, haut, bas
    /** connecté;association;code;PC;image;son;verrouillé;texte des mesures;affichage (0 bon, 1 relance, 2 bloqué);attente du départ commun;coupé sans avoir été arrêté;silence du PC en ms;son de la télé perdu depuis (ms);continue sans son;image qui défile */
    private static native String[] status();
    private static native void wish(int mode, int sync, int hdr, int volume, int go);   // choix fait sur l'accueil, envoyé au PC

    private final Handler ui = new Handler(Looper.getMainLooper());
    private Accueil home;
    private static android.graphics.Bitmap last;   // dernière image, gardée pendant une coupure
    private static long lostAt;
    private boolean soundGone;   // plus de son depuis 5 s : OK continue sans lui
    private static boolean copying;
    private android.widget.ImageView still;
    private boolean pc;   // liaison d'accueil avec le PC ouverte
    private String lastShow = "";
    private static MainActivity owner;   // celle qui tient le récepteur
    private SurfaceView view;
    private boolean running, flowing, watching, connected, front;
    private long toldAt;
    private int pairing;
    private long backAt;
    private WifiManager.WifiLock lowLatency;
    private WifiManager.MulticastLock multicast;

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);
        view = new SurfaceView(this);
        view.getHolder().addCallback(this);
        root.addView(view, new FrameLayout.LayoutParams(-1, -1));

        Accueil.journal = getIntent().getBooleanExtra("touches", false);
        lastShow = getPreferences(MODE_PRIVATE).getString("derniere", "");
        home = new Accueil(this, new Accueil.Choix() {
            @Override public void choisi(int mode, int sync, int hdr, int volume, boolean go) { wish(mode, sync, hdr, volume, go ? 1 : 0); }
            @Override public void bouton(int n) { button(n); }
        });
        still = new android.widget.ImageView(this);
        still.setScaleType(android.widget.ImageView.ScaleType.FIT_XY);
        still.setVisibility(View.GONE);
        root.addView(still, new FrameLayout.LayoutParams(-1, -1));
        root.addView(home, new FrameLayout.LayoutParams(-1, -1));

        setContentView(root);

        WifiManager w = getApplicationContext().getSystemService(WifiManager.class);
        if (w != null) {
            int mode = getIntent().getIntExtra("wifi", WifiManager.WIFI_MODE_FULL_LOW_LATENCY);   // essais : 3 hautes performances, 0 aucun
            if (mode != 0) lowLatency = w.createWifiLock(mode, "ecran-sans-fil");
            multicast = w.createMulticastLock("ecran-sans-fil");
            if (lowLatency != null) lowLatency.setReferenceCounted(false);
            multicast.setReferenceCounted(false);
        }
    }

    // HDR10 seulement si l'écran ET le décodeur l'annoncent en 4K à 60 images par seconde.
    private int hdr10() {
        boolean ok = false;
        Display.HdrCapabilities h = getDisplay() == null ? null : getDisplay().getHdrCapabilities();
        if (h != null) for (int t : h.getSupportedHdrTypes()) ok |= t == Display.HdrCapabilities.HDR_TYPE_HDR10;
        if (!ok) return 0;
        for (MediaCodecInfo i : new MediaCodecList(MediaCodecList.REGULAR_CODECS).getCodecInfos()) {
            if (i.isEncoder() || !i.isHardwareAccelerated()) continue;
            for (String t : i.getSupportedTypes()) if (t.equalsIgnoreCase("video/hevc")) {
                MediaCodecInfo.CodecCapabilities c = i.getCapabilitiesForType(t);
                if (!c.getVideoCapabilities().areSizeAndRateSupported(3840, 2160, 60)) continue;
                for (MediaCodecInfo.CodecProfileLevel p : c.profileLevels) if (p.profile == MediaCodecInfo.CodecProfileLevel.HEVCProfileMain10HDR10) return 1;
            }
        }
        return 0;
    }

    @Override public void surfaceCreated(SurfaceHolder h) {
        String name = Settings.Global.getString(getContentResolver(), "device_name");
        if (lowLatency != null) lowLatency.acquire();
        if (multicast != null) multicast.acquire();
        int[] o = getIntent().getIntArrayExtra("son");
        if (o != null && o.length == 5) sound(o[0], o[1], o[2], o[3], o[4]);
        testQueue(android.os.Build.VERSION.SDK_INT >= 34 ? view.getSurfaceControl() : null, getIntent().getIntExtra("couche", 2), getIntent().getIntExtra("saute", 0), getIntent().getIntExtra("tout_de_suite", 0));
        int[] t = getIntent().getIntArrayExtra("bloque");
        if (t != null && t.length == 2) { testBlock(t[0], t[1]); getIntent().removeExtra("bloque"); }
        int cut = getIntent().getIntExtra("son_coupe", 0);   // essai : service son bloqué 3 s, tant de secondes après l'ouverture
        if (cut > 0) { getIntent().removeExtra("son_coupe"); ui.postDelayed(() -> testSound(3000), cut * 1000L); }
        if (getIntent().getBooleanExtra("mesure_son", false)) new Thread(() -> { measureSound(); measureTracks(); android.util.Log.i("EcranSansFil", "mesure du son : fini"); }).start();
        getIntent().removeExtra("mesure_son");
        ui.removeCallbacks(leave);
        owner = this;
        java.io.File dir = getExternalFilesDir(null);
        if (dir != null) journal(dir.getAbsolutePath());
        watchOver(getApplicationContext());
        caps(hdr10());
        running = start(h.getSurface(), getFilesDir().getAbsolutePath(), name == null ? "Télé" : name);
        ui.removeCallbacks(refresh);
        ui.post(refresh);
    }

    @Override public void surfaceChanged(SurfaceHolder h, int f, int w, int he) {}

    @Override public void surfaceDestroyed(SurfaceHolder h) {
        if (h != view.getHolder()) return;
        ui.removeCallbacks(refresh);
        if (owner != this) return;
        detach();
        // Simple passage (surface recréée, autre écran un instant) : on garde la liaison 3 s avant de quitter pour de bon.
        ui.removeCallbacks(leave);
        if (isFinishing()) leave.run(); else ui.postDelayed(leave, 3000);
    }

    private final Runnable leave = () -> {
        if (owner != this) return;
        owner = null;
        last = null;
        lostAt = 0;
        stop();
        running = false;
        if (lowLatency != null) lowLatency.release();
        if (multicast != null) multicast.release();
    };

    @Override protected void onDestroy() {
        ui.removeCallbacks(refresh);
        ui.removeCallbacks(leave);
        leave.run();
        super.onDestroy();
    }

    /** L'image est bloquée : nouvelle surface, ou vue refaite en entier. */
    private void unblock(int how) {
        if (how == 1) {
            view.setVisibility(View.GONE);
            ui.postDelayed(() -> view.setVisibility(View.VISIBLE), 150);
        } else if (how == 2) {
            // Tout l'affichage de la vidéo est refait sur place : l'appli ne se ferme jamais d'elle-même.
            FrameLayout root = (FrameLayout) view.getParent();
            root.removeView(view);
            ui.postDelayed(() -> {
                view = new SurfaceView(this);
                front = false;
                view.getHolder().addCallback(this);
                root.addView(view, 0, new FrameLayout.LayoutParams(-1, -1));
            }, 400);
        }
    }

    /** Copie l'image encore à l'écran avant que le décodeur ne soit fermé. */
    private void keepLast() {
        if (copying || !view.getHolder().getSurface().isValid()) return;
        copying = true;
        android.graphics.Bitmap b = android.graphics.Bitmap.createBitmap(1920, 1080, android.graphics.Bitmap.Config.ARGB_8888);
        try {
            android.view.PixelCopy.request(view, b, r -> { copying = false; if (r == android.view.PixelCopy.SUCCESS) last = b; else note("dernière image non copiée : " + r); }, ui);
        } catch (IllegalArgumentException e) { copying = false; }
    }

    private static volatile long uiSeen;
    private static Thread watcher;
    /** Pour le journal : le fil d'écran répond-il, et sinon où est-il arrêté ? Force du Wi-Fi, chaleur. */
    private static synchronized void watchOver(Context c) {
        if (watcher != null) return;
        Handler h = new Handler(Looper.getMainLooper());
        WifiManager w = c.getSystemService(WifiManager.class);
        android.os.PowerManager p = c.getSystemService(android.os.PowerManager.class);
        uiSeen = android.os.SystemClock.uptimeMillis();
        watcher = new Thread(() -> {
            int dbm = 0, mbps = 0, mhz = 0, heat = -1, said = 0;
            for (int n = 0; ; ++n) {
                long late = android.os.SystemClock.uptimeMillis() - uiSeen;
                if (n % 10 == 0) try {
                    android.net.wifi.WifiInfo i = w.getConnectionInfo();
                    dbm = i.getRssi(); mbps = i.getLinkSpeed(); mhz = i.getFrequency(); heat = p.getCurrentThermalStatus();
                } catch (RuntimeException e) { dbm = 0; }
                health((int) Math.max(0, late - 500), dbm, mbps, mhz, heat);
                if (late > 1500 && said < 3) {   // trois photos de l'endroit où il attend
                    ++said;
                    StringBuilder b = new StringBuilder("fil d'écran arrêté depuis " + late + " ms :");
                    StackTraceElement[] t = Looper.getMainLooper().getThread().getStackTrace();
                    for (int i = 0; i < Math.min(9, t.length); ++i) b.append(' ').append(t[i].getClassName().replaceAll(".*\\.", "")).append('.').append(t[i].getMethodName()).append(" <");
                    note(b.toString());
                } else if (late < 1000 && said > 0) { said = 0; note("fil d'écran reparti"); }
                h.post(() -> uiSeen = android.os.SystemClock.uptimeMillis());
                try { Thread.sleep(500); } catch (InterruptedException e) { return; }
            }
        }, "veille");
        watcher.setDaemon(true);
        watcher.start();
    }

    private final Runnable refresh = new Runnable() {
        @Override public void run() {
            show();
            ui.postDelayed(this, 250);
        }
    };

    private void panel(String title, String text, String code, String... buttons) { home.panneau(title, text, code, buttons); home.setVisibility(View.VISIBLE); }

    private void show() {
        if (!running) { home.derniereImage(null); panel("L’appli n’a pas pu démarrer", "Le port réseau est peut-être déjà pris. Ferme l’appli et rouvre-la.", ""); return; }
        unblock(ask());
        String[] s = status();
        layers(s);
        connected = s[0].equals("1");
        pairing = Integer.parseInt(s[1]);
        boolean image = s[4].equals("1"), sound = s[5].equals("1");
        watching = connected && image;
        flowing = connected && image && s[14].equals("1");
        pc = connected && !image && !sound && !s[15].isEmpty();
        boolean stuck = connected && s[8].equals("2");
        boolean waiting = connected && image && s[9].equals("1");
        boolean lost = s[10].equals("1"), silent = connected && image && Integer.parseInt(s[11]) > 1000;
        if (!s[16].isEmpty() && flowing) {   // vraies mesures, montrées ensuite sur l'accueil
            String[] m = s[16].split(";");
            lastShow = (m[1].equals("2160") ? "4K" : m[1] + "p") + ", " + m[2] + " Hz, image " + m[3] + " ms, son " + m[4] + " ms";
        }
        if ((silent || s[8].equals("1")) && last == null) keepLast();
        // Garde-fou : tant que personne n'a arrêté la diffusion, on ne revient jamais à l'accueil.
        boolean cut = pairing != 2 && !pc && (lost || last != null && !(connected && image && !waiting && !silent && s[8].equals("0")));
        if (cut && lostAt == 0) { lostAt = System.currentTimeMillis(); note("coupure : dernière image gardée"); }
        if (!cut && lostAt != 0) { note("fin de la coupure après " + (System.currentTimeMillis() - lostAt) + " ms"); lostAt = 0; }
        if (!cut) last = null;
        still.setImageBitmap(last);
        still.setVisibility(cut && last != null ? View.VISIBLE : View.GONE);
        int mute = Integer.parseInt(s[12]);
        boolean without = s[13].equals("1");
        soundGone = !cut && mute > 5000 && !without;
        if (!cut && !silent && flowing && (mute > 700 || without)) {   // jamais rien par-dessus une vidéo qui défile
            if (System.currentTimeMillis() - toldAt > 5000) { toldAt = System.currentTimeMillis(); command(13); }
        }
        if (cut && !stuck) {
            if (System.currentTimeMillis() - lostAt < 1500) { if (last != null) home.setVisibility(View.GONE); return; }   // une coupure brève se répare toute seule
            home.derniereImage(last);
            panel("Le PC ne répond plus", "La télé réessaie toute seule. Le son et l’image reprendront ensemble.", "", "Réessayer maintenant", "Accueil");
            return;
        }
        home.derniereImage(null);
        home.pc(pc, s[15], "", lastShow);
        if (stuck) panel("L’image reste bloquée", "La télé reçoit le PC mais n’affiche plus rien. Appuie sur Accueil, puis rouvre l’appli.", "");
        else if (waiting) panel("Connexion au PC", "Le son et l’image se calent ensemble, quelques secondes…", "");
        else if (soundGone && !flowing) panel("Le son de la télé ne revient pas", "L’image peut continuer sans lui.", "", "Continuer sans son", "Arrêter");
        else if (connected && image) home.setVisibility(View.GONE);
        else if (connected && sound) panel("Haut-parleur du PC", "Le son du PC sort sur cette télé.", "", "Arrêter");
        else if (!connected && pairing == 2) panel("Associer « " + s[3] + " » ?", "Tape ce code sur le PC, puis appuie sur Accepter.", s[2], "Accepter", "Refuser");
        else panel("", "", "");
    }

    /** Boutons des panneaux, de gauche à droite. */
    private void button(int n) {
        if (lostAt != 0) {
            if (n == 0) { note("nouvel essai demandé"); unblock(2); } else { command(3); last = null; }
        } else if (!connected && pairing == 2) command(n == 0 ? 1 : 2);
        else if (soundGone && !flowing) command(n == 0 ? 5 : 3);
        else if (connected) command(3);
    }

    /** La vidéo passe devant la fenêtre dès qu'elle est seule à l'écran (--ei plan 0 : jamais). Avec une fenêtre devant elle, le système de la télé
        empile un dessin par image et prend du retard : à la première touche de volume, il doit tout vider et l'image se fige. */
    private void layers(String[] s) {
        if (getIntent().getIntExtra("plan", 1) != 1) return;
        boolean alone = s[0].equals("1") && s[4].equals("1") && s[8].equals("0") && !s[9].equals("1") && !s[10].equals("1") && Integer.parseInt(s[11]) <= 1000 && last == null && lostAt == 0;
        if (alone == front) return;
        front = alone;
        view.setZOrderOnTop(alone);
        note(alone ? "vidéo devant" : "vidéo derrière");
    }

    /** Essai : retard d'AudioTrack selon les réglages, en jouant du silence. Résultats dans le journal. */
    private static void measureTracks() {
        int[][] v = {{1, 3, 1}, {1, 0, 1}, {14, 0, 1}, {14, 4, 1}, {1, 3, 0}, {14, 0, 0}};   // usage, contenu, faible latence
        for (int[] c : v) {
            int min = android.media.AudioTrack.getMinBufferSize(48000, android.media.AudioFormat.CHANNEL_OUT_STEREO, android.media.AudioFormat.ENCODING_PCM_16BIT);
            android.media.AudioTrack t = new android.media.AudioTrack.Builder()
                .setAudioAttributes(new android.media.AudioAttributes.Builder().setUsage(c[0]).setContentType(c[1]).build())
                .setAudioFormat(new android.media.AudioFormat.Builder().setSampleRate(48000).setEncoding(android.media.AudioFormat.ENCODING_PCM_16BIT).setChannelMask(android.media.AudioFormat.CHANNEL_OUT_STEREO).build())
                .setBufferSizeInBytes(min).setPerformanceMode(c[2]).build();
            t.play();
            short[] z = new short[480];
            android.media.AudioTimestamp s = new android.media.AudioTimestamp();
            java.util.ArrayList<Double> d = new java.util.ArrayList<>();
            long n = 0, end = System.nanoTime() + 5000000000L;
            while (System.nanoTime() < end) {
                int w = t.write(z, 0, z.length);
                if (w <= 0) break;
                n += w / 2;
                if (n > 96000 && t.getTimestamp(s)) d.add((n - s.framePosition) / 48.0 - (System.nanoTime() - s.nanoTime) / 1e6);
            }
            Collections.sort(d);
            android.util.Log.i("EcranSansFil", "AudioTrack usage " + c[0] + ", contenu " + c[1] + ", mode demandé " + c[2] + " obtenu " + t.getPerformanceMode() + ", tampon " + t.getBufferSizeInFrames() + " : médiane " + (d.isEmpty() ? "?" : Math.round(d.get(d.size() / 2) * 10) / 10.0) + " ms, manques " + t.getUnderrunCount());
            t.stop();
            t.release();
        }
    }

    private static String address() {
        try {
            for (NetworkInterface n : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                if (!n.isUp() || n.isLoopback() || n.isPointToPoint()) continue;
                for (InetAddress a : Collections.list(n.getInetAddresses())) if (a instanceof Inet4Address && a.isSiteLocalAddress()) return a.getHostAddress();
            }
        } catch (java.net.SocketException e) { /* affiché comme inconnu */ }
        return "pas de réseau";
    }

    @Override protected void onStop() { getPreferences(MODE_PRIVATE).edit().putString("derniere", lastShow).apply(); super.onStop(); }

    @Override public boolean onKeyDown(int k, KeyEvent e) {
        if (home.getVisibility() == View.VISIBLE && home.touche(k, e.getRepeatCount() == 0)) return true;
        boolean ok = k == KeyEvent.KEYCODE_DPAD_CENTER || k == KeyEvent.KEYCODE_ENTER || k == KeyEvent.KEYCODE_BUTTON_A || k == KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE;
        if (ok && e.getRepeatCount() == 0) {
            if (watching) command(11);
            backAt = 0;
            return true;
        }
        int way = k == KeyEvent.KEYCODE_DPAD_LEFT ? 14 : k == KeyEvent.KEYCODE_DPAD_RIGHT ? 15 : k == KeyEvent.KEYCODE_DPAD_UP ? 16 : k == KeyEvent.KEYCODE_DPAD_DOWN ? 17 : 0;
        if (way != 0 && watching) {
            if (e.getRepeatCount() % 3 == 0) command(way);
            backAt = 0;
            return true;
        }
        if (k == KeyEvent.KEYCODE_BACK) {
            if (!connected && pairing == 2) { command(2); return true; }
            if (connected && !pc || lostAt != 0) {
                long now = System.currentTimeMillis();
                if (!watching || now - backAt < 1200) { command(3); last = null; }   // devant une vidéo, Retour ouvre et ferme aussi le menu
                else command(12);
                backAt = now;
                return true;
            }
        }
        return super.onKeyDown(k, e);
    }
}
