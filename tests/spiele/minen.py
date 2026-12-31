#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
minen.py ABBILD VERZEICHNIS - spielt Minesweeper (Anfaenger) in QEMU bis zum
Gewinn. ABBILD ist build/atdos-hd.img (es arbeitet auf einer Kopie), VERZEICHNIS
muss neu sein. Bilder: lost.png (verloren), w1.png (neue Bestzeit), w3.png
(Bestzeiten); am Ende der Abschnitt [WineMine] der WIN.INI: Name1/Time1 neu, die
uebrigen vorher eingetragenen Werte unveraendert. Braucht qemu, mtools, Pillow.
"""
import sys,os,socket,subprocess,time,random,shutil
from PIL import Image
R=os.path.dirname(os.path.abspath(__file__))+'/../..'; sys.path.insert(0,R+'/tools')
D=sys.argv[2]; os.mkdir(D)
hd=D+'/hd.img'; shutil.copy(sys.argv[1],hd)
E=dict(os.environ,MTOOLS_SKIP_CHECK='1'); I=hd+'@@32256'
r=subprocess.run(['mtype','-i',I,'::/DOS/WIN.INI'],env=E,capture_output=True).stdout
open(D+'/win.ini','wb').write(r+b'\r\n[WineMine]\r\nXpos=100\r\nYpos=90\r\nHeight=9\r\nWidth=9\r\nMines=10\r\nDifficulty=0\r\nMark=1\r\nName1=Nobody\r\nTime1=999\r\nName2=Otto\r\nTime2=77\r\nName3=Nobody\r\nTime3=999\r\n')
subprocess.run(['mcopy','-o','-i',I,D+'/win.ini','::/DOS/WIN.INI'],env=E,check=True)
q=subprocess.Popen(['qemu-system-i386','-m','16','-display','none','-monitor','unix:%s/mon,server,nowait'%D,'-drive','file=%s,format=raw,if=ide,cache=unsafe'%hd,'-boot','c'])
time.sleep(1); sk=socket.socket(socket.AF_UNIX); sk.connect(D+'/mon')
def mon(x): sk.sendall((x+'\n').encode()); time.sleep(.05)
def key(k): mon('sendkey '+k); time.sleep(.15)
def shot(n='x'):
    mon('screendump %s/%s.ppm'%(D,n)); time.sleep(.25); im=Image.open('%s/%s.ppm'%(D,n)).convert('RGB'); im.load(); return im
def typ(s):
    for ch in s: key({' ':'spc','.':'dot'}.get(ch,ch))
rc=R+'/osfree/winmine/rc/mines.bmp'
import mkmines as M; Z=M.bmp(rc); T=[b''.join(bytes(M.PAL[v]) for z in Z[16*i:16*i+16] for v in z[:16]) for i in range(16)]
time.sleep(24); typ('gui winmine.exe'); key('ret'); time.sleep(10)
[mon('mouse_move -100 -100') for _ in range(12)]; time.sleep(.5)
pos=[0,0]
def go(x,y):
    while pos!=[x,y]:
        dx=max(-100,min(100,x-pos[0]));dy=max(-100,min(100,y-pos[1]))
        mon('mouse_move %d %d'%(dx,dy)); pos[0]+=dx;pos[1]+=dy; time.sleep(.05)
X,Y=105,123
def cell(r,c): go(X+16*c+9,Y+16*r+9)
def click(r,c,b=1):
    cell(r,c); mon('mouse_button %d'%b); time.sleep(.1); mon('mouse_button 0'); time.sleep(.15)
def read():
    go(400,400); im=shot(); g=[]
    for r in range(9): g.append([T.index(im.crop((X+16*c,Y+16*r,X+16*c+16,Y+16*r+16)).tobytes()) for c in range(9)])
    return g
shot('start').save(D+'/start.png')
t0=time.time(); games=0
def nb(r,c): return [(i,j) for i in range(r-1,r+2) for j in range(c-1,c+2) if (i,j)!=(r,c) and 0<=i<9 and 0<=j<9]
while time.time()-t0<200:
    try: g=read()
    except ValueError: break
    flat=sum(g,[])
    if any(v in(12,14) for v in flat):
        if not games: shot('lost').save(D+'/lost.png')
        games+=1; key('f2'); time.sleep(.3); continue
    if 9 not in flat: break
    mines=set(); safe=set()
    S=[]
    for r in range(9):
        for c in range(9):
            if 1<=g[r][c]<=8:
                u=frozenset(p for p in nb(r,c) if g[p[0]][p[1]] in(9,10))
                if u: S.append((u,g[r][c]))
    S=set(S)
    for _ in range(2): S|={(a-b,m-n) for a,m in S for b,n in S if b<a}
    for u,n in S:
        if n==len(u): mines|=u
        if n==0: safe|=u
    safe=[p for p in safe if g[p[0]][p[1]]==9]
    if len(set(flat))==1: safe=[(4,4)]
    if not safe:
        L=[(r,c) for r in range(9) for c in range(9) if g[r][c]==9 and (r,c) not in mines]
        if not L: break
        safe=[random.choice(L)]
    for p in safe: click(*p)
print('Spiele verloren',games,'Zeit',int(time.time()-t0))
shot('w1').save(D+'/w1.png'); typ('anna'); key('ret'); time.sleep(1); shot('w3').save(D+'/w3.png'); key('ret'); time.sleep(.5)
key('alt-x'); time.sleep(8); mon('quit'); q.wait()
print(subprocess.run(['mtype','-i',I,'::/DOS/WIN.INI'],env=E,capture_output=True).stdout.split(b'[WineMine]')[-1].decode('latin1'))
