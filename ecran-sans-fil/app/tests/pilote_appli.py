# Pilote la vraie interface par messages Windows, sans souris ni focus, et la photographie.
# -*- coding: utf-8 -*-
import ctypes as C, subprocess, sys, time, os
from ctypes import wintypes as W
from PIL import Image
u=C.windll.user32; g=C.windll.gdi32; u.SetProcessDpiAwarenessContext(C.c_void_p(-4)); u.FindWindowW.restype=W.HWND; u.GetDlgItem.restype=W.HWND; u.GetDlgItem.argtypes=[W.HWND,C.c_int]; u.SendMessageW.argtypes=[W.HWND,C.c_uint,C.c_void_p,C.c_void_p]; u.PostMessageW.argtypes=u.SendMessageW.argtypes
for f in (g.CreateCompatibleDC,g.CreateCompatibleBitmap,u.GetDC): f.restype=C.c_void_p
g.CreateCompatibleBitmap.argtypes=[C.c_void_p,C.c_int,C.c_int]; g.SelectObject.argtypes=[C.c_void_p]*2; g.CreateCompatibleDC.argtypes=[C.c_void_p]; u.PrintWindow.argtypes=[W.HWND,C.c_void_p,C.c_uint]; g.GetDIBits.argtypes=[C.c_void_p,C.c_void_p,C.c_uint,C.c_uint,C.c_void_p,C.c_void_p,C.c_uint]
def shot(h,p):
    r=W.RECT(); u.GetClientRect(h,C.byref(r)); w,t=r.right,r.bottom; dc=g.CreateCompatibleDC(None); s=u.GetDC(None); b=g.CreateCompatibleBitmap(s,w,t); g.SelectObject(dc,b); u.PrintWindow(h,dc,3)
    bi=(C.c_uint32*10)(40,w,(-t)&0xffffffff,1|32<<16); buf=C.create_string_buffer(w*t*4); g.GetDIBits(dc,b,0,t,buf,bi,0); Image.frombuffer('RGB',(w,t),buf,'raw','BGRX',0,1).save(p)
def txt(h,i): b=C.create_unicode_buffer(1000); u.SendMessageW(u.GetDlgItem(h,i),0x0D,1000,C.cast(b,C.c_void_p)); return b.value
def put(h,i,s): b=C.create_unicode_buffer(s); u.SendMessageW(u.GetDlgItem(h,i),0x0C,0,C.cast(b,C.c_void_p))
def click(h,i): u.PostMessageW(u.GetDlgItem(h,i),0xF5,None,None)
if os.path.exists('build/code.txt'): os.remove('build/code.txt')
si=subprocess.STARTUPINFO(); si.dwFlags=1; si.wShowWindow=4; p=subprocess.Popen([os.path.abspath(sys.argv[1] if len(sys.argv)>1 else 'build/appli.exe')],startupinfo=si); h=None
for _ in range(50):
    time.sleep(.1); h=u.FindWindowW('EcranSansFil',None)
    if h: break
ecrans=lambda: subprocess.run(['powershell','-NoProfile','-ExecutionPolicy','Bypass','-File','tests/etat_ecrans.ps1'],capture_output=True,text=True,errors='replace').stdout.strip()
muet=lambda: subprocess.run([os.path.abspath('build/essai_muet.exe'),'etat'],capture_output=True,text=True).stdout.strip()
def attendre(mot,n=60):
    for _ in range(n):
        time.sleep(.25)
        if mot in txt(h,116): return True
    print('ATTENTE RATEE',mot,'|',txt(h,116)); return False
def essai(nom,mode,secs=10,couper=False):
    click(h,mode); time.sleep(.3)
    if couper: click(h,113); time.sleep(.3)
    click(h,114); attendre('Connect'); time.sleep(secs); print('==',nom,'|',txt(h,116)); print(txt(h,115)); print(ecrans()); print(muet()); shot(h,'build/ihm-%s.png'%nom)
volume=lambda: u.SendMessageW(u.GetDlgItem(h,111),0x400,None,None)
try:
    print('volume de depart',volume(),'| info :',txt(h,116)); shot(h,'build/ihm1.png')
    if '--tele' in sys.argv:   # vraie télé, association déjà reprise : muet, deuxième écran puis copie
        u.SendMessageW(u.GetDlgItem(h,111),0x405,1,0); print('adresse',txt(h,100),'volume',volume())
        essai('tele-deuxieme',105,15,True); click(h,114); time.sleep(2.5); print('apres arret'); print(ecrans()); print(muet()); click(h,113)
        click(h,109); essai('tele-copie-rapide',106,12); click(h,114); time.sleep(2); print('apres arret'); print(ecrans()); sys.exit()
    if '--plante' in sys.argv:
        essai('plante',105,6,True); p.kill(); time.sleep(3); print('apres arret brutal'); print(ecrans()); print(muet()); sys.exit()
    if not u.IsWindowEnabled(u.GetDlgItem(h,114)):
        click(h,101); time.sleep(2.5); print('chercher :',txt(h,116),'|',txt(h,100)); put(h,100,'127.0.0.1'); time.sleep(.3); click(h,102)
        for _ in range(40):
            time.sleep(.2)
            if os.path.exists('build/code.txt') and 'code' in txt(h,116): break
        put(h,103,open('build/code.txt').read()); click(h,104); attendre('associ'); print('info :',txt(h,116))
    essai('deuxieme',105,12)
    class DM(C.Structure): _fields_=[('a',C.c_ubyte*68),('size',C.c_ushort),('extra',C.c_ushort),('fields',C.c_uint32),('b',C.c_ubyte*92),('bpp',C.c_uint32),('w',C.c_uint32),('h',C.c_uint32),('c',C.c_ubyte*40)]
    v=[l.split()[0] for l in ecrans().splitlines() if 'Parsec' in l]
    if v:   # détacher l'écran virtuel, comme Windows peut le faire : l'appli doit le remettre
        m=DM(); m.size=220; m.fields=0x20|0x80000|0x100000; print('detache',v[0],u.ChangeDisplaySettingsExW(C.c_wchar_p(v[0]),C.byref(m),None,1,None)); time.sleep(.5); print(ecrans()); time.sleep(16); print('puis',txt(h,116)); print(ecrans()); print(txt(h,115))
    time.sleep(.1); click(h,114); time.sleep(2.5); print('apres arret'); print(ecrans())
    if '--deux' in sys.argv: sys.exit()
    essai('copie',106,8,True); click(h,114); time.sleep(1.5); print('apres arret :',muet()); click(h,113)
    essai('hp',107,4); click(h,114); time.sleep(1)
finally:
    u.PostMessageW(h,0x10,None,None)
    try: p.wait(8); print('fermeture',p.returncode)
    except subprocess.TimeoutExpired: print('BLOQUE'); p.kill()
