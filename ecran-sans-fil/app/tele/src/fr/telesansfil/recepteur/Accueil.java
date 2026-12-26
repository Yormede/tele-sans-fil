package fr.telesansfil.recepteur;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.KeyEvent;
import android.view.View;
import java.util.Arrays;

/** Les écrans de la télé hors vidéo : l'accueil et les panneaux (association, connexion, coupure). Tout se fait aux flèches, OK et Retour. */
final class Accueil extends View {
    interface Choix { void choisi(int mode, int sync, int hdr, int volume, boolean demarrer); void bouton(int n); }

    private static final int BLANC = 0xffffffff, NUIT = 0xff06210f, SOMBRE = 0xff0b2019;
    private static final String[] NOMS = {"Deuxième écran", "Copie", "Haut-parleur"}, SOUS = {"La télé prolonge le bureau du PC.", "La télé montre l’écran du PC.", "Le son seul, image éteinte."};
    private static final String[] CHOIX = {"Rapide", "Verrouillés", "Film", "Oui", "Non", "−", "+"};
    private final Choix choix;
    private final Verre clair = new Verre(), video = new Verre();
    private final Typeface normal, fort;
    private final TextPaint t = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF r = new RectF();
    private final Paint voile = new Paint();
    private Bitmap paysage, derniere;
    // Réglages du PC. pret : la liaison avec le PC est ouverte.
    private boolean pret, jarvis;
    private int mode, sync = 1, hdr = 2, volume = 80;
    private long gardeAt;                       // choix fait ici, pas encore confirmé par le PC
    private int rang, seg = 1;                  // rang 0 : cartes ; 1 : réglages ; seg : bouton visé
    private int avant;                          // carte quittée, encore visible pendant le fondu
    private float fondu = 1;
    private ValueAnimator bouge;
    // Titre, cartes et barre, déjà peints pour chaque choix : pendant un mouvement la télé n'a plus que deux images à superposer.
    private static final Bitmap[] scenes = new Bitmap[3];
    private static boolean peinture;
    static boolean journal;   // essais
    private String bas = "", aide = "";
    // Panneau central ; vide : l'accueil.
    private String titre = "", texte = "", code = "";
    private String[] boutons = {};
    private int vise;

    Accueil(Context c, Choix choix) {
        super(c);
        this.choix = choix;
        Typeface n = Typeface.create("sans-serif", Typeface.NORMAL);
        try { n = Typeface.createFromAsset(c.getAssets(), "Inter.ttf"); } catch (RuntimeException e) { /* sans Inter : la police de la télé */ }
        normal = Typeface.create(n, 500, false);
        fort = Typeface.create(n, 700, false);
        setFocusable(true);
    }

    // ---- ce que l'activité donne à montrer ----
    void pc(boolean pret, String home, String mesures, String derniereMesure) {
        boolean change = this.pret != pret;
        this.pret = pret;
        if (!home.isEmpty() && System.currentTimeMillis() - gardeAt > 1500) {
            String[] h = home.split(";");
            int m = Integer.parseInt(h[0]), s = Integer.parseInt(h[1]), d = Integer.parseInt(h[2]), v = Integer.parseInt(h[3]);
            boolean j = (Integer.parseInt(h[4]) & 1) != 0;
            if (m != mode && (rang == 1 || !touche)) { mode = m; vers(); }
            change |= s != sync || d != hdr || v != volume || j != jarvis;
            sync = s; hdr = d; volume = v; jarvis = j;
        }
        String b = derniereMesure.isEmpty() ? "" : "Dernière diffusion : " + derniereMesure;
        if (!b.equals(bas)) { bas = b; change = true; }
        if (aide.startsWith("Démarrage") && System.currentTimeMillis() - gardeAt > 6000) { aide = ""; change = true; }   // revenu ici après la diffusion
        if (change) invalidate();
    }
    private boolean touche;   // une carte a été choisie ici : le PC ne la change plus

    void panneau(String titre, String texte, String code, String... boutons) {
        if (titre.equals(this.titre) && texte.equals(this.texte) && code.equals(this.code) && Arrays.equals(boutons, this.boutons)) return;
        if (!titre.equals(this.titre)) vise = 0;
        this.titre = titre; this.texte = texte; this.code = code; this.boutons = boutons;
        invalidate();
    }
    void derniereImage(Bitmap b) { if (b == derniere) return; derniere = b; if (b != null) video.fond(b, 55); invalidate(); }

    // ---- touches ----
    boolean touche(int k, boolean premiere) {
        if (journal) android.util.Log.i("EcranSansFil", "touche " + k + " rang " + rang + " seg " + seg + " mode " + mode + " titre " + titre);
        boolean ok = k == KeyEvent.KEYCODE_DPAD_CENTER || k == KeyEvent.KEYCODE_ENTER || k == KeyEvent.KEYCODE_BUTTON_A;
        int dx = k == KeyEvent.KEYCODE_DPAD_LEFT ? -1 : k == KeyEvent.KEYCODE_DPAD_RIGHT ? 1 : 0, dy = k == KeyEvent.KEYCODE_DPAD_UP ? -1 : k == KeyEvent.KEYCODE_DPAD_DOWN ? 1 : 0;
        if (!ok && dx == 0 && dy == 0) return false;
        if (!titre.isEmpty()) {
            if (boutons.length == 0) return !ok;
            if (dx != 0) { vise = Math.max(0, Math.min(boutons.length - 1, vise + dx)); invalidate(); }
            if (ok && premiere) choix.bouton(vise);
            return true;
        }
        aide = "";
        if (dy != 0) rang = dy > 0 ? 1 : 0;
        else if (dx != 0 && rang == 0) { int m = Math.max(0, Math.min(2, mode + dx)); if (m != mode) { mode = m; touche = true; vers(); } }
        else if (dx != 0) seg = Math.max(0, Math.min(CHOIX.length - 1, seg + dx));
        else if (rang == 0) { if (premiere) { if (pret) { gardeAt = System.currentTimeMillis(); choix.choisi(mode, sync, hdr, volume, true); aide = "Démarrage…"; } else aide = "Ouvre l’appli Écran sans fil sur ton PC, sur le même réseau."; } }
        else if (seg < 3) { if (premiere) { sync = seg; regle(); } }
        else if (seg < 5) { if (hdr == 2) aide = mode == 1 ? "HDR10 indisponible : active d’abord le HDR de l’écran du PC dans Windows." : "HDR10 indisponible : l’écran virtuel du PC n’est pas en HDR."; else if (premiere) { hdr = seg == 3 ? 1 : 0; regle(); } }
        else { volume = Math.max(0, Math.min(100, volume + (seg == 5 ? -5 : 5))); regle(); }
        invalidate();
        return true;
    }
    private void regle() { gardeAt = System.currentTimeMillis(); if (pret) choix.choisi(mode, sync, hdr, volume, false); else aide = "Ouvre l’appli Écran sans fil sur ton PC, sur le même réseau."; }

    private void vers() {
        if (bouge != null) bouge.cancel();
        avant = montre; montre = mode; fondu = 0;
        bouge = ValueAnimator.ofFloat(0, 1);
        bouge.setDuration(180);
        bouge.addUpdateListener(a -> { fondu = (float) a.getAnimatedValue(); invalidate(); });
        bouge.start();
    }
    private int montre;

    /** Peint les trois scènes à l'écart, la plus utile d'abord. */
    private void prepare() {
        if (peinture) return;
        peinture = true;
        final Context c = getContext().getApplicationContext(); final int premier = mode;
        new Thread(() -> {
            Accueil a = new Accueil(c, null);
            Bitmap f = Bitmap.createBitmap(1920, 1080, Bitmap.Config.ARGB_8888); a.peins(new Canvas(f)); a.clair.fond(f, 34);
            for (int k = 0; k < 3; ++k) {
                int i = (premier + k) % 3; Bitmap b = Bitmap.createBitmap(1920, 1080, Bitmap.Config.ARGB_8888); Canvas d = new Canvas(b);
                d.drawBitmap(f, 0, 0, null); a.scene(d, i); Bitmap h = b.copy(Bitmap.Config.HARDWARE, false); if (h != null) b.recycle();
                final Bitmap fini = h != null ? h : b; new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> { scenes[i] = fini; invalidate(); });
            }
        }, "peinture").start();
    }

    // ---- dessin ----
    private void peins(Canvas c) {
        p.setShader(new LinearGradient(0, 0, 0, 1080, new int[] {0xff12495a, 0xff3f8f88, 0xffa8cfa6}, new float[] {0, .45f, .7f}, Shader.TileMode.CLAMP));
        c.drawRect(0, 0, 1920, 1080, p);
        p.setShader(new RadialGradient(1330, 500, 260, new int[] {0xfffff3cf, 0xccffe2a0, 0x00ffd98c}, new float[] {0, .25f, 1}, Shader.TileMode.CLAMP));
        c.drawCircle(1330, 500, 260, p);
        p.setShader(null);
        float[][] m = {{0, 560, 220, 430, 390, 520, 640, 330, 860, 500, 1040, 420, 1240, 560, 1500, 400, 1720, 520, 1920, 440}};
        Path a = new Path(); a.moveTo(0, 560); for (int i = 2; i < m[0].length; i += 2) a.lineTo(m[0][i], m[0][i + 1]); ferme(c, a, 0xff3f8580);
        a = new Path(); a.moveTo(0, 660); a.quadTo(240, 520, 480, 620); a.quadTo(720, 720, 960, 600); a.quadTo(1200, 480, 1440, 640); a.quadTo(1680, 800, 1920, 560); ferme(c, a, 0xff25695f);
        a = new Path(); a.moveTo(0, 760); a.quadTo(300, 640, 620, 740); a.quadTo(940, 840, 1240, 720); a.quadTo(1540, 600, 1920, 700); ferme(c, a, 0xff17503f);
        a = new Path(); a.moveTo(0, 880); a.quadTo(420, 740, 860, 860); a.quadTo(1300, 980, 1920, 820); ferme(c, a, 0xff2f7a3f);
        a = new Path(); a.moveTo(0, 980); a.quadTo(520, 860, 1060, 960); a.quadTo(1600, 1060, 1920, 930); ferme(c, a, 0xff123c2c);
    }
    private void ferme(Canvas c, Path a, int couleur) { a.lineTo(1920, 1080); a.lineTo(0, 1080); a.close(); p.setColor(couleur); c.drawPath(a, p); }

    private void plume(float taille, boolean gras, int couleur) { t.setTypeface(gras ? fort : normal); t.setTextSize(taille); t.setColor(couleur); t.setLetterSpacing(taille > 40 ? -.02f : -.005f); }
    /** Texte centré en hauteur sur y ; rend sa largeur. */
    private float mot(Canvas c, String s, float x, float y) { Paint.FontMetrics f = t.getFontMetrics(); c.drawText(s, x, y - (f.ascent + f.descent) / 2, t); return t.measureText(s); }
    private void cadre(Canvas c, float x, float y, float w, float h, float rayon) { p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(5); p.setColor(BLANC); r.set(x - 7, y - 7, x + w + 7, y + h + 7); c.drawRoundRect(r, rayon + 7, rayon + 7, p); p.setStyle(Paint.Style.FILL); }

    @Override protected void onDraw(Canvas c) {
        c.save();
        c.scale(getWidth() / 1920f, getHeight() / 1080f);
        if (derniere != null) {
            r.set(0, 0, 1920, 1080);
            c.drawBitmap(derniere, null, r, p);
            if (!titre.isEmpty()) centre(c, video, true);
        } else {
            if (paysage == null) { paysage = Bitmap.createBitmap(1920, 1080, Bitmap.Config.ARGB_8888); peins(new Canvas(paysage)); clair.fond(paysage, 34); }
            if (!titre.isEmpty() || scenes[montre] == null) c.drawBitmap(paysage, 0, 0, null);
            if (titre.isEmpty()) accueil(c); else centre(c, clair, false);
        }
        c.restore();
    }

    private static final float[][] CARTES = new float[3][2];   // place des cartes de chaque scène : gauche et largeur de la carte choisie
    static { for (int m = 0; m < 3; ++m) { float x = 89; for (int i = 0; i < 3; ++i) { float w = 1674 * (i == m ? 55 : 34) / 123f; if (i == m) { CARTES[m][0] = x; CARTES[m][1] = w; } x += w + 34; } } }

    /** Tout ce qui ne dépend que de la carte choisie. */
    private void scene(Canvas c, int m) {
        plume(55, true, BLANC);
        mot(c, "Écran sans fil", 89, 89);
        float x = 89, y = 157, h = 628;
        for (int i = 0; i < 3; ++i) {
            float cw = 1674 * (i == m ? 55 : 34) / 123f;
            clair.panneau(c, x, y, cw, h, 55, i == m ? 1 : 0, false);
            int encre = i == m ? NUIT : BLANC;
            c.save();
            float s = Math.min((cw - 110) / 440, 1.5f);
            c.translate(x + 55, y + 55); c.scale(s, s);
            dessin(c, i, encre);
            c.restore();
            plume(44, true, encre); mot(c, NOMS[i], x + 55, y + h - 130);
            plume(27, false, encre);
            StaticLayout l = StaticLayout.Builder.obtain(SOUS[i], 0, SOUS[i].length(), t, Math.round(cw - 110)).setMaxLines(2).setBreakStrategy(Layout.BREAK_STRATEGY_BALANCED).build();
            c.save(); c.translate(x + 55, y + h - 98); l.draw(c); c.restore();
            x += cw + 34;
        }
        clair.panneau(c, 89, 819, 1742, 116, 55, 0, false);
    }

    private void accueil(Canvas c) {
        prepare();
        if (scenes[montre] == null) scene(c, montre);   // les toutes premières images
        else if (fondu < 1 && scenes[avant] != null) { c.drawBitmap(scenes[avant], 0, 0, null); voile.setAlpha(Math.round(255 * fondu)); c.drawBitmap(scenes[montre], 0, 0, voile); }
        else c.drawBitmap(scenes[montre], 0, 0, null);
        if (rang == 0) { float f = fondu, x0 = CARTES[avant][0], w0 = CARTES[avant][1], x1 = CARTES[montre][0], w1 = CARTES[montre][1]; cadre(c, x0 + (x1 - x0) * f, 157, w0 + (w1 - w0) * f, 628, 55); }
        String etat = pret ? "PC connecté" : "PC non connecté";
        plume(28, true, BLANC);
        float w = t.measureText(etat) + 34 + 13 + 68, x;
        clair.panneau(c, 1831 - w, 55, w, 68, 34, 0, false);
        trait(4);
        float ix = 1831 - w + 34;
        r.set(ix + 3, 77, ix + 31, 95); c.drawRoundRect(r, 3, 3, p); c.drawLine(ix + 10, 101, ix + 24, 101, p); c.drawLine(ix + 17, 95, ix + 17, 101, p);
        plein();
        mot(c, etat, ix + 47, 89);

        float my = 877; x = 123;
        x = groupe(c, "Son et image", x, my, 0, 3, sync, true);
        x = groupe(c, "HDR10", x + 40, my, 3, 2, hdr == 2 ? -1 : hdr == 1 ? 0 : 1, hdr != 2);
        plume(26, false, BLANC);
        float vx = 1831 - 34 - 238;
        mot(c, "Volume", vx - 21 - t.measureText("Volume"), my);
        rail(c, vx, my, 238);
        for (int i = 0; i < 2; ++i) { float bx = vx + 5 + i * 164; boolean la = rang == 1 && seg == 5 + i; if (la) { clair.bouton(c, bx, my - 32, 64, 64, 32, 1); cadre(c, bx + 1, my - 31, 62, 62, 31); } plume(38, true, la ? SOMBRE : BLANC); mot(c, CHOIX[5 + i], bx + 32 - t.measureText(CHOIX[5 + i]) / 2, my); }
        plume(28, true, BLANC);
        String v = volume + " %"; mot(c, v, vx + 119 - t.measureText(v) / 2, my);

        plume(26, false, BLANC);
        String b = !aide.isEmpty() ? aide : rang == 0 && pret ? (bas.isEmpty() ? "OK : démarrer" : "OK : démarrer      " + bas) : !pret ? "Ouvre l’appli Écran sans fil sur ton PC, sur le même réseau." : bas;
        mot(c, TextUtils.ellipsize(b, t, jarvis ? 1380 : 1742, TextUtils.TruncateAt.END).toString(), 89, 990);
        if (jarvis) {
            String j = "Dis « Hey Jarvis »"; float jx = 1831 - t.measureText(j); mot(c, j, jx, 990);
            trait(3); jx -= 47; r.set(jx + 12, 973, jx + 22, 991); c.drawRoundRect(r, 5, 5, p); r.set(jx + 6, 975, jx + 28, 998); c.drawArc(r, 0, 180, false, p); c.drawLine(jx + 17, 998, jx + 17, 1004, p); plein();
        }
    }
    private void trait(float w) { p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(w); p.setStrokeCap(Paint.Cap.ROUND); p.setStrokeJoin(Paint.Join.ROUND); p.setColor(BLANC); }
    private void plein() { p.setStyle(Paint.Style.FILL); }
    private void rail(Canvas c, float x, float y, float w) { p.setColor(Color.argb(97, 0, 16, 14)); r.set(x, y - 37, x + w, y + 37); c.drawRoundRect(r, 37, 37, p); }

    /** Un choix entre plusieurs valeurs ; rend où il finit. */
    private float groupe(Canvas c, String nom, float x, float y, int debut, int n, int choisi, boolean possible) {
        plume(26, false, possible ? BLANC : 0x99ffffff);
        x += mot(c, nom, x, y) + 21;
        plume(28, true, BLANC);
        float w = 10; for (int i = 0; i < n; ++i) w += t.measureText(CHOIX[debut + i]) + 60;
        rail(c, x, y, w);
        float bx = x + 5;
        for (int i = 0; i < n; ++i) {
            String s = CHOIX[debut + i]; float bw = t.measureText(s) + 60; boolean on = i == choisi;
            if (on) { p.setColor(Color.argb(240, 255, 255, 255)); r.set(bx, y - 32, bx + bw, y + 32); c.drawRoundRect(r, 32, 32, p); }
            if (rang == 1 && seg == debut + i) { clair.bouton(c, bx, y - 32, bw, 64, 32, possible ? 1 : .5f); cadre(c, bx + 1, y - 31, bw - 2, 62, 31); on = true; }
            t.setColor(on ? SOMBRE : possible ? BLANC : 0x80ffffff);
            mot(c, s, bx + 30, y);
            bx += bw;
        }
        return x + w;
    }

    private void dessin(Canvas c, int i, int couleur) {
        trait(5); p.setColor(couleur);
        if (i < 2) { rr(c, 8, 70, 148, 156, 8); c.drawLine(78, 156, 78, 182, p); c.drawLine(48, 184, 108, 184, p); rr(c, 176, 14, 432, 162, 8); c.drawLine(250, 184, 358, 184, p); }
        else { c.translate(-52, 0); rr(c, 60, 14, 316, 162, 8); c.drawLine(134, 184, 242, 184, p); Path o = new Path(); o.moveTo(344, 62); o.quadTo(366, 88, 344, 114); o.moveTo(372, 42); o.quadTo(412, 88, 372, 134); c.drawPath(o, p); }
        plein();
        if (i == 0) { rr(c, 196, 34, 316, 110, 5); for (int k = 0; k < 4; ++k) c.drawCircle(57 + k * 14, 112, 3, p); }
        else if (i == 1) { rr(c, 22, 84, 88, 126, 3); rr(c, 198, 36, 320, 114, 5); }
        else { Path o = new Path(); o.moveTo(158, 74); o.lineTo(180, 74); o.lineTo(210, 48); o.lineTo(210, 128); o.lineTo(180, 102); o.lineTo(158, 102); o.close(); c.drawPath(o, p); }
    }
    private void rr(Canvas c, float x, float y, float x2, float y2, float a) { r.set(x, y, x2, y2); c.drawRoundRect(r, a, a, p); }

    private StaticLayout bloc(String s, float w) { return StaticLayout.Builder.obtain(s, 0, s.length(), new TextPaint(t), Math.round(w)).setAlignment(Layout.Alignment.ALIGN_CENTER).build(); }
    private void centre(Canvas c, Verre v, boolean surVideo) {
        float w = 1000, in = w - 136;
        plume(titre.length() > 24 ? 52 : 68, true, BLANC); StaticLayout a = bloc(titre, in);
        plume(32, false, BLANC); StaticLayout b = bloc(texte, in);
        plume(110, true, BLANC); t.setLetterSpacing(.2f); StaticLayout k = code.isEmpty() ? null : bloc(code, in);
        float h = 136 + a.getHeight() + 13 + b.getHeight() + (k == null ? 0 : 34 + k.getHeight()) + (boutons.length == 0 ? 0 : 55 + 88), x = 460, y = (1080 - h) / 2;
        v.panneau(c, x, y, w, h, 68, 0, surVideo);
        float cy = y + 68;
        for (StaticLayout l : new StaticLayout[] {a, b, k}) { if (l == null) continue; if (l == k) cy += 21; c.save(); c.translate(x + 68, cy); l.draw(c); c.restore(); cy += l.getHeight() + 13; }
        if (boutons.length == 0) return;
        plume(30, true, BLANC);
        float tw = 21 * (boutons.length - 1); for (String s : boutons) tw += t.measureText(s) + 110;
        float bx = 960 - tw / 2, by = y + h - 68 - 88;
        for (int i = 0; i < boutons.length; ++i) {
            float bw = t.measureText(boutons[i]) + 110;
            if (i == vise) v.bouton(c, bx, by, bw, 88, 44, 1); else { p.setColor(Color.argb(51, 255, 255, 255)); r.set(bx, by, bx + bw, by + 88); c.drawRoundRect(r, 44, 44, p); }
            t.setColor(i == vise ? NUIT : BLANC);
            mot(c, boutons[i], bx + 55, by + 44);
            bx += bw + 21;
        }
    }
}
