package fr.telesansfil.recepteur;

import android.app.Activity;
import android.content.Context;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.wifi.WifiManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.NetworkInterface;
import java.util.Collections;

/** Un seul écran : l'accueil avec le code d'association, puis l'image du PC en plein écran. */
public final class MainActivity extends Activity implements SurfaceHolder.Callback {
    static { System.loadLibrary("recepteur"); }

    private static native boolean start(Surface s, String dir, String name);
    private static native void stop();
    private static native void detach();
    /** Pour débloquer l'image : 1 recréer la surface, 2 refaire la vue entière. */
    private static native int ask();
    private static native void journal(String dir);
    private static native void note(String s);
    private static native void health(int uiLate, int dbm, int mbps, int mhz, int heat);
    private static native void measureSound();
    private static native void testBlock(int seconds, int heal);
    private static native void testSound(int ms);
    private static native void sound(int usage, int content, int bursts, int perf, int exclusive);
    private static native void command(int c);   // 1 accepter, 2 refuser, 3 arrêter, 5 continuer sans son, 11 à 13 touches transmises au PC, qui dessine le menu dans l'image : OK, Retour, son coupé, gauche, droite, haut, bas
    /** connecté;association;code;PC;image;son;verrouillé;texte des mesures;affichage (0 bon, 1 relance, 2 bloqué);attente du départ commun;coupé sans avoir été arrêté;silence du PC en ms;son de la télé perdu depuis (ms);continue sans son;image qui défile */
    private static native String[] status();

    private final Handler ui = new Handler(Looper.getMainLooper());
    private LinearLayout home;
    private TextView title, text, code, hint, stats;
    private static android.graphics.Bitmap last;   // dernière image, gardée pendant une coupure
    private static long lostAt;
    private boolean soundGone;   // plus de son depuis 5 s : OK continue sans lui
    private static boolean copying;
    private android.widget.ImageView still;
    private TextView banner;
    private static MainActivity owner;   // celle qui tient le récepteur
    private SurfaceView view;
    private boolean running, flowing, watching, connected;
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

        home = new LinearLayout(this);
        home.setOrientation(LinearLayout.VERTICAL);
        home.setGravity(Gravity.CENTER);
        home.setBackgroundColor(Color.rgb(16, 20, 28));
        home.setPadding(dp(80), dp(40), dp(80), dp(40));
        title = label(34, Color.WHITE, true);
        text = label(20, Color.rgb(200, 208, 220), false);
        code = label(64, Color.WHITE, true);
        code.setLetterSpacing(0.25f);
        hint = label(18, Color.rgb(150, 200, 255), false);
        for (TextView t : new TextView[] {title, text, code, hint}) home.addView(t);
        still = new android.widget.ImageView(this);
        still.setScaleType(android.widget.ImageView.ScaleType.FIT_XY);
        still.setVisibility(View.GONE);
        root.addView(still, new FrameLayout.LayoutParams(-1, -1));
        root.addView(home, new FrameLayout.LayoutParams(-1, -1));

        stats = label(14, Color.WHITE, false);
        stats.setGravity(Gravity.START);
        stats.setTypeface(Typeface.MONOSPACE);
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(Color.argb(190, 0, 0, 0));
        bg.setCornerRadius(dp(8));
        stats.setBackground(bg);
        stats.setPadding(dp(14), dp(10), dp(14), dp(10));
        FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.START);
        p.setMargins(dp(24), dp(24), 0, 0);
        root.addView(stats, p);
        stats.setVisibility(View.GONE);
        banner = label(18, Color.WHITE, false);
        banner.setBackground(bg.getConstantState().newDrawable().mutate());
        banner.setPadding(dp(18), dp(10), dp(18), dp(10));
        FrameLayout.LayoutParams q = new FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        q.setMargins(0, 0, 0, dp(48));
        root.addView(banner, q);
        banner.setVisibility(View.GONE);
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

    private int dp(int v) { return Math.round(v * getResources().getDisplayMetrics().density); }

    private TextView label(int sp, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setTextSize(sp);
        t.setTextColor(color);
        t.setGravity(Gravity.CENTER);
        t.setPadding(0, dp(8), 0, dp(8));
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }

    @Override public void surfaceCreated(SurfaceHolder h) {
        String name = Settings.Global.getString(getContentResolver(), "device_name");
        if (lowLatency != null) lowLatency.acquire();
        if (multicast != null) multicast.acquire();
        int[] o = getIntent().getIntArrayExtra("son");
        if (o != null && o.length == 5) sound(o[0], o[1], o[2], o[3], o[4]);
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

    /** Ne redessine que ce qui change. */
    private static void put(TextView t, String s) { if (!s.contentEquals(t.getText())) t.setText(s); }

    private void show() {
        if (!running) {
            put(title, "L'appli n'a pas pu démarrer");
            put(text, "Le port réseau est peut-être déjà pris. Ferme l'appli et rouvre-la.");
            put(code, "");
            put(hint, "");
            return;
        }
        unblock(ask());
        String[] s = status();
        connected = s[0].equals("1");
        pairing = Integer.parseInt(s[1]);
        boolean image = s[4].equals("1");
        watching = connected && image;
        flowing = connected && image && s[14].equals("1");
        boolean stuck = connected && s[8].equals("2");
        boolean waiting = connected && image && s[9].equals("1");
        boolean lost = s[10].equals("1"), silent = connected && image && Integer.parseInt(s[11]) > 1000;
        if ((silent || s[8].equals("1")) && last == null) keepLast();
        // Garde-fou : tant que personne n'a arrêté la diffusion, on ne revient jamais à la page d'attente.
        boolean cut = pairing != 2 && (lost || last != null && !(connected && image && !waiting && !silent && s[8].equals("0")));
        if (cut && lostAt == 0) { lostAt = System.currentTimeMillis(); note("coupure : dernière image gardée"); }
        if (!cut && lostAt != 0) { note("fin de la coupure après " + (System.currentTimeMillis() - lostAt) + " ms"); lostAt = 0; }
        if (!cut) last = null;
        still.setImageBitmap(last);
        still.setVisibility(cut && last != null ? View.VISIBLE : View.GONE);
        boolean longer = cut && System.currentTimeMillis() - lostAt > 20000;
        banner.setVisibility(cut || silent ? View.VISIBLE : View.GONE);
        put(banner, longer ? "Le PC ne répond plus. La télé se reconnecte seule dès son retour.      Retour, deux fois : arrêter" : "Reconnexion…");
        int mute = Integer.parseInt(s[12]);
        boolean without = s[13].equals("1");
        soundGone = !cut && mute > 5000 && !without;
        if (!cut && !silent && flowing && (mute > 700 || without)) {   // jamais rien par-dessus une vidéo qui défile
            if (System.currentTimeMillis() - toldAt > 5000) { toldAt = System.currentTimeMillis(); command(13); }
        } else if (!cut && !silent && (mute > 700 || without)) {
            banner.setVisibility(View.VISIBLE);
            put(banner, without ? "Sans son. Il reviendra tout seul." : soundGone ? "Le son de la télé ne revient pas.      OK : continuer sans son      Retour, deux fois : arrêter" : "Son de la télé coupé, reprise en cours…");
        }
        if (cut && !stuck) { home.setVisibility(View.GONE); stats.setVisibility(View.GONE); return; }
        home.setVisibility(connected && image && !stuck && !waiting ? View.GONE : View.VISIBLE);
        stats.setVisibility(connected && !image ? View.VISIBLE : View.GONE);
        put(stats, s[7]);
        code.setVisibility(!connected && pairing == 2 ? View.VISIBLE : View.GONE);
        if (stuck) {
            put(title, "L'image reste bloquée");
            put(text, "La télé reçoit le PC mais n'affiche plus rien. Appuie sur Accueil, puis rouvre l'appli.");
            put(hint, "");
        } else if (waiting) {
            put(title, "Connexion au PC");
            put(text, "Le son et l'image se calent ensemble, quelques secondes…");
            put(hint, "");
        } else if (connected) {
            put(title, "Haut-parleur du PC");
            put(text, s[5].equals("1") ? "Le son du PC sort sur cette télé." : "Connexion en cours…");
            put(hint, "Retour, deux fois : arrêter");
        } else if (pairing == 2) {
            put(title, "Associer « " + s[3] + " » ?");
            put(text, "Tape ce code sur le PC, puis appuie sur OK ici.");
            put(code, s[2]);
            put(hint, "OK : accepter      Retour : refuser");
        } else {
            put(title, "Écran sans fil");
            put(text, pairing == 3 ? "PC associé. Clique sur Démarrer dans l'appli du PC." : "Ouvre l'appli Écran sans fil sur ton PC, sur le même réseau.");
            put(hint, "Adresse de cette télé : " + address());
        }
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

    @Override public boolean onKeyDown(int k, KeyEvent e) {
        boolean ok = k == KeyEvent.KEYCODE_DPAD_CENTER || k == KeyEvent.KEYCODE_ENTER || k == KeyEvent.KEYCODE_BUTTON_A || k == KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE;
        if (ok && e.getRepeatCount() == 0) {
            if (!connected && pairing == 2) command(1); else if (soundGone && !flowing) command(5); else if (watching) command(11);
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
            if (connected || lostAt != 0) {
                long now = System.currentTimeMillis();
                if (now - backAt < (watching ? 1200 : 2500))   // devant une vidéo, Retour ouvre et ferme aussi le menu
                    { command(3); last = null; }
                else if (watching) command(12);
                else android.widget.Toast.makeText(this, "Appuie encore sur Retour pour arrêter", android.widget.Toast.LENGTH_SHORT).show();
                backAt = now;
                return true;
            }
        }
        return super.onKeyDown(k, e);
    }
}
