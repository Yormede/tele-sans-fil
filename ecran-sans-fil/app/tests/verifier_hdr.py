# Compare les fichiers de essai_hdr à la mire : profondeur, primaires, courbe PQ, données HDR10.  python verifier_hdr.py <dossier> <ffmpeg> <ffprobe>
import csv, glob, json, os, subprocess, sys
import numpy as np
d, ff, fp = sys.argv[1:4]; W, H = 3840, 2160
M = np.array([[.627403896, .329283038, .043313066], [.069097289, .919540395, .011362316], [.016391439, .088013308, .895595253]]); L = np.array([.2627, .6780, .0593])
def pq(n): y = np.clip(np.asarray(n, float) / 1e4, 0, 1) ** .1593017578125; return ((.8359375 + 18.8515625 * y) / (1 + 18.6875 * y)) ** 78.84375
def inv(e): p = np.clip(e, 0, 1) ** (1 / 78.84375); return 1e4 * (np.maximum(p - .8359375, 0) / (18.8515625 - 18.6875 * p)) ** (1 / .1593017578125)
def code(rgb): c = pq(M @ np.array(rgb, float)); y = L @ c; return np.array([y * 876 + 64, (c[2] - y) / 1.8814 * 896 + 512, (c[0] - y) / 1.4746 * 896 + 512])
rows = list(csv.DictReader(open(os.path.join(d, 'mire.csv'))))
for f in sorted(glob.glob(os.path.join(d, '*.h265'))):
    i = json.loads(subprocess.run([fp, '-v', 'error', '-select_streams', 'v', '-show_streams', '-show_frames', '-read_intervals', '%+#1', '-of', 'json', f], capture_output=True, text=True).stdout); s, fr = i['streams'][0], i['frames'][0]
    print(os.path.basename(f)); print('  flux :', *(str(s.get(k)) for k in ('codec_name', 'profile', 'pix_fmt', 'color_range', 'color_space', 'color_transfer', 'color_primaries')))
    for x in fr.get('side_data_list', []): print('  données :', {k: v for k, v in x.items() if k != 'side_data_type'}, x['side_data_type'])
    raw = subprocess.run([ff, '-v', 'error', '-i', f, '-vf', r'select=eq(n\,60)', '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'yuv420p10le', '-'], capture_output=True).stdout; a = np.frombuffer(raw, '<u2'); n = W * H
    Y, U, V = a[:n].reshape(H, W), a[n:n + n // 4].reshape(H // 2, W // 2), a[n + n // 4:].reshape(H // 2, W // 2); worst = np.zeros(3); g = []
    for r in rows:
        x, y = int(r['x']), int(r['y'])
        if r['type'] == 'rampe': ramp = Y[y - 50:y + 50].mean(0); continue
        m = np.array([Y[y - 40:y + 40, x - 40:x + 40].mean(), U[y // 2 - 20:y // 2 + 20, x // 2 - 20:x // 2 + 20].mean(), V[y // 2 - 20:y // 2 + 20, x // 2 - 20:x // 2 + 20].mean()]); e = code([r['r'], r['g'], r['b']]); k = np.abs(m - e)
        if k.max() > 3: print('  écart', r['type'], [round(float(r[c])) for c in 'rgb'], 'attendu', e.round(1), 'lu', m.round(1))
        worst = np.maximum(worst, k)
        if r['type'] == 'gris': g.append(f"{float(r['r']):g}>{inv((m[0] - 64) / 876):.4g}")
    want = pq(np.arange(W) * 1000 / W) * 876 + 64; print('  pire écart Y U V, en pas de 10 bits :', worst.round(2)); print('  gris, nits demandés>lus :', ' '.join(g)); print('  rampe : écart moyen %.2f, max %.2f ; niveaux distincts %d sur %d attendus' % (np.abs(ramp - want).mean(), np.abs(ramp - want).max(), len(np.unique(Y[800])), len(np.unique(want.round()))))
