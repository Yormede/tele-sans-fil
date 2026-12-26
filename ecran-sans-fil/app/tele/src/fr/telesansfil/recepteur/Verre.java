package fr.telesansfil.recepteur;

import android.graphics.Bitmap;
import android.graphics.BitmapShader;
import android.graphics.BlurMaskFilter;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Shader;

/** Tout le rendu du verre de la télé est ici : pour un autre effet, remplacer cette classe. Unités : écran de 1920 x 1080.
    Le fond ne bouge pas, donc son flou est calculé une seule fois. */
final class Verre {
    private static final int L = 480, H = 270;   // le flou se contente d'une petite image
    private final Paint fond = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG), teinte = new Paint(Paint.ANTI_ALIAS_FLAG), trait = new Paint(Paint.ANTI_ALIAS_FLAG), image = new Paint(Paint.FILTER_BITMAP_FLAG);
    private final RectF r = new RectF();

    /** Nouveau fond : rayon du flou en unités d'écran. */
    void fond(Bitmap image, float flou) {
        Bitmap p = Bitmap.createBitmap(L, H, Bitmap.Config.ARGB_8888);
        new Canvas(p).drawBitmap(image, null, new RectF(0, 0, L, H), new Paint(Paint.FILTER_BITMAP_FLAG));
        int[] a = new int[L * H], b = new int[L * H];
        p.getPixels(a, 0, L, 0, 0, L, H);
        int n = Math.max(1, Math.round(flou / 4 * 0.95f));   // trois moyennes glissantes valent un flou gaussien
        for (int k = 0; k < 3; ++k) { moyenne(a, b, L, H, n); moyenne(b, a, H, L, n); }
        for (int i = 0; i < a.length; ++i) {   // couleurs renforcées une fois pour toutes, pas à chaque image
            int c = a[i], v = c >> 16 & 255, g = c >> 8 & 255, w = c & 255; float y = .213f * v + .715f * g + .072f * w;
            a[i] = 0xff000000 | borne(y + (v - y) * 1.7f) << 16 | borne(y + (g - y) * 1.7f) << 8 | borne(y + (w - y) * 1.7f);
        }
        p.setPixels(a, 0, L, 0, 0, L, H);
        BitmapShader s = new BitmapShader(p, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP);
        Matrix m = new Matrix();
        m.setScale(1920f / L, 1080f / H);
        s.setLocalMatrix(m);
        fond.setShader(s);
        trait.setStyle(Paint.Style.STROKE);
        trait.setStrokeWidth(2);
    }

    private static int borne(float v) { return v < 0 ? 0 : v > 255 ? 255 : Math.round(v); }

    /** Moyenne glissante sur les lignes, résultat tourné d'un quart : deux passages font les deux sens. */
    private static void moyenne(int[] s, int[] d, int w, int h, int n) {
        for (int y = 0; y < h; ++y) {
            int o = y * w, r = 0, g = 0, b = 0;
            for (int i = -n; i <= n; ++i) { int c = s[o + Math.min(w - 1, Math.max(0, i))]; r += c >> 16 & 255; g += c >> 8 & 255; b += c & 255; }
            for (int x = 0; x < w; ++x) {
                int k = 2 * n + 1;
                d[x * h + y] = 0xff000000 | r / k << 16 | g / k << 8 | b / k;
                int p = s[o + Math.min(w - 1, x + n + 1)], q = s[o + Math.max(0, x - n)];
                r += (p >> 16 & 255) - (q >> 16 & 255); g += (p >> 8 & 255) - (q >> 8 & 255); b += (p & 255) - (q & 255);
            }
        }
    }

    private static LinearGradient pente(float x, float y, float w, float h, int[] c, float[] at) {   // 165 degrés, comme sur la maquette
        float n = (w * .2588f + h * .9659f) / 2, mx = x + w / 2, my = y + h / 2;
        return new LinearGradient(mx - n * .2588f, my - n * .9659f, mx + n * .2588f, my + n * .9659f, c, at, Shader.TileMode.CLAMP);
    }

    /** Un panneau. vert : de 0 (verre clair) à 1 (choisi). video : teinte plus sombre, pour rester lisible sur une image quelconque. */
    void panneau(Canvas c, float x, float y, float w, float h, float rayon, float vert, boolean video) {
        ombre(c, x, y + 21, w, h, rayon);
        r.set(x, y, x + w, y + h);
        c.drawRoundRect(r, rayon, rayon, fond);
        if (vert < 1) {
            teinte.setShader(video ? pente(x, y, w, h, new int[] {Color.argb(51, 255, 255, 255), Color.argb(87, 20, 22, 24), Color.argb(117, 12, 16, 18)}, new float[] {0, .4f, 1})
                                   : pente(x, y, w, h, new int[] {Color.argb(66, 255, 255, 255), Color.argb(18, 255, 255, 255), Color.argb(87, 10, 44, 36)}, new float[] {0, .45f, 1}));
            c.drawRoundRect(r, rayon, rayon, teinte);
        }
        if (vert > 0) bouton(c, x, y, w, h, rayon, vert);
        r.inset(1, 1);
        trait.setShader(new LinearGradient(0, y, 0, y + h, new int[] {Color.argb(200, 255, 255, 255), Color.argb(46, 255, 255, 255), Color.argb(46, 255, 255, 255), Color.argb(100, 255, 255, 255)}, new float[] {0, Math.min(.45f, rayon * .6f / h), Math.max(.55f, 1 - rayon * .6f / h), 1}, Shader.TileMode.CLAMP));
        c.drawRoundRect(r, rayon - 1, rayon - 1, trait);
    }

    // L'ombre est floutée une fois par rayon, puis étirée en neuf morceaux : la flouter à chaque image coûtait l'essentiel du temps.
    private static final int M = 96, Q = 4;   // débord de l'ombre ; dessinée quatre fois plus petite
    private final java.util.HashMap<Integer, Bitmap> ombres = new java.util.HashMap<>();
    private final Rect de = new Rect();
    private void ombre(Canvas c, float x, float y, float w, float h, float rayon) {
        int coin = (int) (M + rayon) / Q + 6, n = 2 * coin + 1;
        Bitmap b = ombres.get((int) rayon);
        if (b == null) {
            b = Bitmap.createBitmap(n, n, Bitmap.Config.ARGB_8888);
            Paint p = new Paint(Paint.ANTI_ALIAS_FLAG); p.setMaskFilter(new BlurMaskFilter(40f / Q, BlurMaskFilter.Blur.NORMAL)); p.setColor(Color.argb(71, 0, 12, 10));
            new Canvas(b).drawRoundRect(new RectF(M / Q, M / Q, n - M / Q, n - M / Q), rayon / Q, rayon / Q, p);
            ombres.put((int) rayon, b);
        }
        float k = Math.min(coin * Q, Math.min(w, h) / 2 + M);   // petits panneaux : les coins se touchent
        float[] X = {x - M, x - M + k, x + w + M - k, x + w + M}, Y = {y - M, y - M + k, y + h + M - k, y + h + M};
        int[] S = {0, Math.round(k / Q), n - Math.round(k / Q), n};
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) {
            if (X[i + 1] - X[i] < .5f || Y[j + 1] - Y[j] < .5f || i == 1 && j == 1) continue;   // le milieu est caché par le panneau
            de.set(S[i], S[j], S[i + 1], S[j + 1]); r.set(X[i], Y[j], X[i + 1], Y[j + 1]); c.drawBitmap(b, de, r, image);
        }
    }

    /** La couleur verte de ce qui est choisi. */
    void bouton(Canvas c, float x, float y, float w, float h, float rayon, float force) {
        r.set(x, y, x + w, y + h);
        teinte.setShader(pente(x, y, w, h, new int[] {Color.argb(Math.round(240 * force), 196, 255, 186), Color.argb(Math.round(199 * force), 104, 222, 118)}, null));
        c.drawRoundRect(r, rayon, rayon, teinte);
    }
}
