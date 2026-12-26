# Essai complet de l'appli sur une télé simulée (127.0.0.1) : premier lancement, association, deuxième écran 4K, fenêtres envoyées et ramenées.
# Utilise une copie de l'appli sous un autre nom : l'appli installée et ses réglages ne sont pas touchés. Demande un PC inutilisé.
#   python tests/essai_fenetres.py build/appli_essai.exe build/tele_simulee.exe
import ctypes as C, os, shutil, subprocess, sys, time
from ctypes import wintypes as W
if len(sys.argv)>2 and sys.argv[1]=='fenetre':
    import tkinter as tk; C.windll.shcore.SetProcessDpiAwareness(2); r=tk.Tk(); r.title('Essai '+sys.argv[2]); r.geometry('700x400+200+150'); r.configure(bg='#246')
    if sys.argv[2]=='agrandie': r.state('zoomed')
    if sys.argv[2]=='pleine': r.attributes('-fullscreen',True)
    if sys.argv[2]=='reduite': r.after(1500,r.iconify)
    r.after(50,r.focus_force); r.after(240000,r.destroy); r.mainloop(); sys.exit()
u=C.windll.user32; u.SetProcessDpiAwarenessContext(C.c_void_p(-4)); P=C.c_void_p
for f in (u.FindWindowW,u.GetDlgItem,u.MonitorFromWindow,u.GetForegroundWindow): f.restype=P
u.GetDlgItem.argtypes=[P,C.c_int]; u.SendMessageW.argtypes=[P,C.c_uint,P,P]; u.PostMessageW.argtypes=[P,C.c_uint,P,P]; u.MonitorFromWindow.argtypes=[P,W.DWORD]; u.GetWindowRect.argtypes=[P,P]; u.IsZoomed.argtypes=u.IsIconic.argtypes=u.IsWindowEnabled.argtypes=[P]; u.GetMonitorInfoW.argtypes=[P,P]
class MI(C.Structure): _fields_=[('n',W.DWORD),('m',W.RECT),('w',W.RECT),('f',W.DWORD)]
def ecran(h): i=MI(); i.n=C.sizeof(i); u.GetMonitorInfoW(u.MonitorFromWindow(h,2),C.byref(i)); return ('PC' if i.f&1 else 'TV'),i.m.right-i.m.left,i.m.bottom-i.m.top
def forme(h): r=W.RECT(); u.GetWindowRect(h,C.byref(r)); return ('réduite' if u.IsIconic(h) else 'agrandie' if u.IsZoomed(h) else 'normale',r.right-r.left,r.bottom-r.top)
def attendre(f,s=15):
    t=time.time()
    while time.time()-t<s:
        if f(): return True
        time.sleep(.15)
    return False
faux=[]
def verifie(b,n): print('ok   ' if b else 'RATE ',n,flush=True); b or faux.append(n)
app=lambda:u.FindWindowW('EcranSansFilEssai',None); it=lambda i:u.GetDlgItem(app(),i); click=lambda i:u.PostMessageW(it(i),0xF5,None,None); chk=lambda i:u.SendMessageW(it(i),0xF0,None,None)
def txt(i): b=C.create_unicode_buffer(1000); u.SendMessageW(it(i),0x0D,1000,C.cast(b,P)); return b.value
def put(i,s): b=C.create_unicode_buffer(s); u.SendMessageW(it(i),0x0C,None,C.cast(b,P))
shutil.rmtree(os.path.expandvars(r'%LOCALAPPDATA%\EcranSansFilEssai'),ignore_errors=True)
if os.path.exists('build/code.txt'): os.remove('build/code.txt')
tele=subprocess.Popen([os.path.abspath(sys.argv[2]),'240'],stdout=open('build/tele_simulee.txt','w')); p=subprocess.Popen([os.path.abspath(sys.argv[1])]); fen=[]
try:
    verifie(attendre(app),'appli ouverte'); time.sleep(.5)
    verifie(chk(105)==1 and u.SendMessageW(it(110),0x147,None,None)==0 and chk(108)==1,'premier lancement : Deuxième écran, 4K 60 Mbit/s, Verrouillés')
    verifie(not u.IsWindowEnabled(it(119)) and not u.IsWindowEnabled(it(120)),'boutons de fenêtre inactifs sans diffusion')
    put(100,'127.0.0.1'); time.sleep(.4); click(102); verifie(attendre(lambda:os.path.exists('build/code.txt') and 'code' in txt(116)),'code demandé'); time.sleep(.5); put(103,open('build/code.txt').read()); click(104); verifie(attendre(lambda:'associ' in txt(116)),'télé simulée associée')
    def demarre(): click(114); return attendre(lambda:txt(114)=='Arrêter' and '3840 x 2160' in txt(115),30) and attendre(lambda:u.IsWindowEnabled(it(119)))
    verifie(demarre(),'diffusion en 3840 x 2160 sur le deuxième écran')
    def fenetre(n):
        fen.append(subprocess.Popen([sys.executable,__file__,'fenetre',n])); t='Essai '+n; attendre(lambda:u.FindWindowW(None,t)); h=u.FindWindowW(None,t); vu=attendre(lambda:t in txt(119)); 
        if n=='reduite': attendre(lambda:u.IsIconic(h),5)
        time.sleep(.6); return h,vu
    for n in ('normale','agrandie','pleine','reduite'):
        h,vu=fenetre(n); av=forme(h); e0=ecran(h); verifie(vu,n+' : son nom est sur le bouton'); click(119); ok=attendre(lambda:ecran(h)[0]=='TV' and not u.IsIconic(h),6); time.sleep(.8); f=forme(h); e=ecran(h)
        verifie(ok and e[1:]==(3840,2160) and (f[0]=='agrandie' or f[1:]==(3840,2160)),'%s : envoyée, %s sur un écran %dx%d'%(n,f,e[1],e[2])); click(120); ok=attendre(lambda:ecran(h)[0]=='PC',6); time.sleep(.8); verifie(ok,'%s : ramenée, %s (avant %s)'%(n,forme(h),av))
        if n in ('normale','agrandie'): verifie(forme(h)==av,n+' : retrouve sa taille et sa forme')
        if n=='pleine': verifie(forme(h)[1:]==e0[1:],'pleine : remplit de nouveau l’écran du PC')
    h,_=fenetre('arret'); click(119); attendre(lambda:ecran(h)[0]=='TV',6); time.sleep(.5); click(114); verifie(attendre(lambda:txt(114)=='Démarrer',10) and attendre(lambda:ecran(h)[0]=='PC',8),'Arrêter ramène la fenêtre sur le PC'); verifie(not u.IsWindowEnabled(it(119)),'bouton de nouveau inactif'); time.sleep(3)
    verifie(demarre(),'seconde diffusion'); h,_=fenetre('fermeture'); click(119); verifie(attendre(lambda:ecran(h)[0]=='TV',6),'envoyée avant fermeture'); time.sleep(.5); u.PostMessageW(app(),0x10,None,None); verifie(attendre(lambda:p.poll() is not None,12),'appli fermée'); verifie(attendre(lambda:ecran(h)[0]=='PC',8),'fermer l’appli ramène la fenêtre sur le PC')
finally:
    for f in fen: f.kill()
    if p.poll() is None: u.PostMessageW(app(),0x10,None,None); time.sleep(4); p.poll() is None and p.kill()
    tele.kill(); shutil.rmtree(os.path.expandvars(r'%LOCALAPPDATA%\EcranSansFilEssai'),ignore_errors=True)
print('TOUT PASSE' if not faux else 'RATES : '+' ; '.join(faux)); sys.exit(bool(faux))
