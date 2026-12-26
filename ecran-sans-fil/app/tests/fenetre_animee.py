# Petite fenêtre qui bouge sur le deuxième écran, pour les essais : python fenetre_animee.py x y attente durée
import sys, time, ctypes, tkinter as tk
ctypes.windll.shcore.SetProcessDpiAwareness(2)
x, y, w, d = map(int, sys.argv[1:5]); time.sleep(w)
r = tk.Tk(); r.overrideredirect(True); r.geometry(f'600x300+{x}+{y}'); c = tk.Canvas(r, bg='black'); c.pack(fill='both', expand=True); b = c.create_rectangle(0, 100, 80, 200, fill='white'); t0 = time.time()
def pas():
    t = time.time() - t0
    if t > d: r.destroy(); return
    v = int(t * 300) % 520; c.coords(b, v, 100, v + 80, 200); r.after(8, pas)
pas(); r.mainloop()
