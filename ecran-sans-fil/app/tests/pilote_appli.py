# Pilote la vraie interface par messages Windows, sans souris ni focus, et la photographie.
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
si=subprocess.STARTUPINFO(); si.dwFlags=1; si.wShowWindow=4; p=subprocess.Popen([os.path.abspath('build/appli.exe')],startupinfo=si); h=None
for _ in range(50):
    time.sleep(.1); h=u.FindWindowW('EcranSansFil',None)
    if h: break
try:
    put(h,100,'127.0.0.1'); time.sleep(.3); shot(h,'build/ihm1.png'); click(h,102); 
    for _ in range(40):
        time.sleep(.2)
        if os.path.exists('build/code.txt') and 'code' in txt(h,116): break
    print('info :',txt(h,116)); put(h,103,open('build/code.txt').read()); click(h,104); time.sleep(2.5); print('info :',txt(h,116))
    click(h,106); time.sleep(.3); click(h,114); time.sleep(6); print('info :',txt(h,116)); print(txt(h,115)); shot(h,'build/ihm2.png')
    u.SendMessageW(u.GetDlgItem(h,111),0x405,1,40); u.SendMessageW(h,0x114,None,None); time.sleep(1.5)
    click(h,114); time.sleep(1.5); print('info :',txt(h,116))
    click(h,107); time.sleep(.3); click(h,114); time.sleep(4); print('hp :',txt(h,116)); print(txt(h,115)); click(h,114); time.sleep(1)
finally:
    u.PostMessageW(h,0x10,None,None)
    try: p.wait(8); print('fermeture',p.returncode)
    except subprocess.TimeoutExpired: print('BLOQUE'); p.kill()
