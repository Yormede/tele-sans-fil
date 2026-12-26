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
    private static native void command(int c);   // 1 accepter, 2 refuser, 3 arrêter
    /** connecté;association;code;PC;image;son;verrouillé;texte des mesures;appareil prêt */
    private static native String[] status();

    private final Handler ui = new Handler(Looper.getMainLooper());
    private LinearLayout home;
    private TextView title, text, code, hint, stats;
    private boolean running, details, connected;
    private int pairing;
    private long backAt;
    private WifiManager.WifiLock lowLatency;
    private WifiManager.MulticastLock multicast;

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);
        SurfaceView v = new SurfaceView(this);
        v.getHolder().addCallback(this);
        root.addView(v, new FrameLayout.LayoutParams(-1, -1));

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
        setContentView(root);

        WifiManager w = getApplicationContext().getSystemService(WifiManager.class);
        if (w != null) {
            lowLatency = w.createWifiLock(WifiManager.WIFI_MODE_FULL_LOW_LATENCY, "ecran-sans-fil");
            multicast = w.createMulticastLock("ecran-sans-fil");
            lowLatency.setReferenceCounted(false);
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
        if (lowLatency != null) { lowLatency.acquire(); multicast.acquire(); }
        running = start(h.getSurface(), getFilesDir().getAbsolutePath(), name == null ? "Télé" : name);
        ui.removeCallbacks(refresh);
        ui.post(refresh);
    }

    @Override public void surfaceChanged(SurfaceHolder h, int f, int w, int he) {}

    @Override public void surfaceDestroyed(SurfaceHolder h) {
        ui.removeCallbacks(refresh);
        stop();
        running = false;
        if (lowLatency != null) { lowLatency.release(); multicast.release(); }
    }

    private final Runnable refresh = new Runnable() {
        @Override public void run() {
            show();
            ui.postDelayed(this, 250);
        }
    };

    private void show() {
        if (!running) {
            title.setText("L'appli n'a pas pu démarrer");
            text.setText("Le port réseau est peut-être déjà pris. Ferme l'appli et rouvre-la.");
            code.setText("");
            hint.setText("");
            return;
        }
        String[] s = status();
        connected = s[0].equals("1");
        pairing = Integer.parseInt(s[1]);
        boolean image = s[4].equals("1");
        home.setVisibility(connected && image ? View.GONE : View.VISIBLE);
        stats.setVisibility(connected && (details || s[4].equals("0")) ? View.VISIBLE : View.GONE);
        stats.setText(s[7]);
        code.setVisibility(View.GONE);
        if (connected) {
            title.setText("Haut-parleur du PC");
            text.setText(s[5].equals("1") ? "Le son du PC sort sur cette télé." : "Connexion en cours…");
            hint.setText("Retour, deux fois : arrêter");
        } else if (pairing == 2) {
            title.setText("Associer « " + s[3] + " » ?");
            text.setText("Tape ce code sur le PC, puis appuie sur OK ici.");
            code.setText(s[2]);
            code.setVisibility(View.VISIBLE);
            hint.setText("OK : accepter      Retour : refuser");
        } else {
            title.setText("Écran sans fil");
            text.setText(pairing == 3 ? "PC associé. Clique sur Démarrer dans l'appli du PC." : "Ouvre l'appli Écran sans fil sur ton PC, sur le même réseau.");
            hint.setText("Adresse de cette télé : " + address());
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
        boolean ok = k == KeyEvent.KEYCODE_DPAD_CENTER || k == KeyEvent.KEYCODE_ENTER || k == KeyEvent.KEYCODE_BUTTON_A;
        if (ok && e.getRepeatCount() == 0) {
            if (!connected && pairing == 2) command(1); else details = !details;
            return true;
        }
        if (k == KeyEvent.KEYCODE_BACK) {
            if (!connected && pairing == 2) { command(2); return true; }
            if (connected) {
                long now = System.currentTimeMillis();
                if (now - backAt < 2500) command(3);
                else android.widget.Toast.makeText(this, "Appuie encore sur Retour pour arrêter", android.widget.Toast.LENGTH_SHORT).show();
                backAt = now;
                return true;
            }
        }
        return super.onKeyDown(k, e);
    }
}
