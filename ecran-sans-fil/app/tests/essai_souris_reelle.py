"""Vraie souris sur le deuxième écran : formes, passage d'un écran à l'autre, curseur caché, retour.
    python tests/essai_souris_reelle.py [verifier]
Une diffusion en deuxième écran doit déjà être en cours. Ne démarre que si clavier et souris sont au repos depuis 10 minutes,
s'arrête dès que quelqu'un y touche, puis remet la souris à sa place. Chaque étape est écrite avec son heure, à comparer au journal
et aux copies d'écran : un seul curseur visible, la bonne forme, aucun curseur pendant « caché »."""
import ctypes as C, math, sys, time, tkinter as tk
from ctypes import wintypes as W
sys.stdout.reconfigure(encoding='utf-8'); u = C.windll.user32; u.SetProcessDpiAwarenessContext(C.c_void_p(-4))
class Last(C.Structure): _fields_ = [('n', W.UINT), ('t', W.DWORD)]
class Info(C.Structure): _fields_ = [('n', W.DWORD), ('r', W.RECT), ('w', W.RECT), ('f', W.DWORD)]
def idle(): l = Last(8, 0); u.GetLastInputInfo(C.byref(l)); return ((C.windll.kernel32.GetTickCount() - l.t) & 0xffffffff) / 1000
def pos(): p = W.POINT(); u.GetCursorPos(C.byref(p)); return p.x, p.y
def screens():
    out = []; F = C.WINFUNCTYPE(C.c_int, W.HMONITOR, W.HDC, C.POINTER(W.RECT), W.LPARAM)
    def f(m, d, r, l): i = Info(C.sizeof(Info)); u.GetMonitorInfoW(m, C.byref(i)); out.append((i.r.left, i.r.top, i.r.right, i.r.bottom, i.f & 1)); return 1
    u.EnumDisplayMonitors(None, None, F(f), 0); return out
s = screens(); tv = [x for x in s if not x[4] and x[2] - x[0] == 3840]; main = [x for x in s if x[4]][0]
print('écrans', s, '| repos', int(idle()), 's')
if not tv: sys.exit('pas prêt : le deuxième écran 4K n\'est pas là, lance d\'abord la diffusion')
if idle() < 600: sys.exit('pas prêt : quelqu\'un se sert du PC')
if 'verifier' in sys.argv: sys.exit(0)
x0, y0, x1, y1, _ = tv[0]; home = pos(); mine = home
class Touched(Exception): pass
def go(x, y):
    global mine
    if pos() != mine: raise Touched
    u.SetCursorPos(int(x), int(y)); mine = pos()
def wait(sec):
    end = time.time() + sec
    while time.time() < end:
        root.update()
        if pos() != mine or idle() < last_ok(): raise Touched
        time.sleep(.01)
base = time.time() - idle()
def last_ok(): return time.time() - base - 1   # SetCursorPos ne compte pas comme une touche ; un vrai geste remet le repos à zéro
def step(t): print(time.strftime('%H:%M:%S') + f'.{int(time.time() * 1000) % 1000:03d}', t, flush=True)
def circle(sec, r=600):
    t0 = time.time()
    while (t := time.time() - t0) < sec: go((x0 + x1) / 2 + r * math.cos(3 * t), (y0 + y1) / 2 + r * math.sin(3 * t)); wait(.008)
root = tk.Tk(); root.overrideredirect(True); root.attributes('-topmost', True); root.configure(bg='#808080'); root.geometry(f'{x1 - x0}x{y1 - y0}+{x0}+{y0}'); root.update()
try:
    for name, cur in (('flèche', 'arrow'), ('texte', 'xterm'), ('main', 'hand2'), ('croix', 'crosshair'), ('attente', 'watch'), ('caché, comme un jeu ou une vidéo', 'none'), ('flèche revenue', 'arrow')):
        root.configure(cursor=cur); step(name); circle(4); wait(2)
    step('bords : le curseur dépasse à moitié')
    for x, y in ((x0, y0), (x1 - 1, y0), (x1 - 1, y1 - 1), (x0, y1 - 1)): go(x, y); wait(1)
    for k in range(5):
        step(f'aller vers l\'écran principal {k + 1}'); go(main[2] - 200, (main[1] + main[3]) / 2); wait(1); step('retour sur la télé'); go(x0 + 200, (y0 + y1) / 2); wait(1)
    step('immobile 6 s'); wait(6); step('fini')
except Touched: step('arrêté : quelqu\'un se sert du PC')
finally:
    if pos() == mine: u.SetCursorPos(*home)
    root.destroy()
