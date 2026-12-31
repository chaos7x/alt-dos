#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# k.py NAME IMG SCHRITTE : startet IMG (Kopie) in QEMU und spielt Tasten ab
# Schritte je Zeile: "t text" tippen + Enter, "r text" tippen ohne Enter, "k taste", "w s", "s name" Bild, "p datei ziel", "m befehl" QEMU-Monitor, "v dx dy" Maus in kleinen Schritten (ohne Beschleunigung; am Anfang steht sie bei 320,192), "c n" n Mal klicken
import sys,os,subprocess,socket,time,tempfile
from PIL import Image
N,IMG,ST=sys.argv[1:4]
D=tempfile.mkdtemp(prefix='r_'+N+'.',dir=os.getcwd())
L=os.getcwd()+'/r_'+N
if os.path.islink(L): os.unlink(L)
os.symlink(D,L)
hd=D+'/hd.img'; subprocess.run(['cp','--sparse=always',IMG,hd],check=True)
env=dict(os.environ,MTOOLS_SKIP_CHECK='1'); I=hd+'@@32256'
subprocess.run(['mmd','-i',I,'::/O'],env=env)
S=[l.rstrip('\n') for l in open(ST) if l.strip()]
for l in S:
    if l[0]=='p':
        a,b=l[2:].split(); subprocess.run(['mcopy','-o','-i',I,a,'::/'+b],env=env,check=True)
m=D+'/mon'
q=subprocess.Popen(['qemu-system-i386','-m','16','-display','none','-monitor','unix:%s,server,nowait'%m,'-drive','file=%s,format=raw,if=ide,cache=unsafe'%hd,'-boot','c']+sys.argv[4:])
time.sleep(1); c=socket.socket(socket.AF_UNIX); c.connect(m)
ST_=int(os.environ.get("SCHRITT","2"))
def mon(x): c.sendall((x+'\n').encode()); time.sleep(.03 if x[:7]=="mouse_m" else .06)
K={'"':'shift-2','*':'shift-bracket_right','=':'shift-0',"_":"shift-slash",' ':'spc','.':'dot','-':'slash','>':'shift-less','&':'shift-6',':':'shift-dot','\\':'alt_r-minus','y':'z','z':'y','/':'shift-7','%':'shift-5','(':'shift-8',')':'shift-9','|':'alt_r-less','+':'bracket_right'}
def typ(s):
    for ch in s: mon('sendkey '+K.get(ch, K.get(ch.lower(), ch.lower())))
for l in S:
    a,b=l[0],l[2:]
    if a=='t': typ(b); mon('sendkey ret'); time.sleep(.5)
    elif a=='r': typ(b)
    elif a=='k': mon('sendkey '+b); time.sleep(.4)
    elif a=='m': mon(b)
    elif a=='v':
        x,y=map(int,b.split())
        while x or y:
            i=max(-ST_,min(ST_,x)); j=max(-ST_,min(ST_,y)); x-=i; y-=j; mon('mouse_move %d %d'%(i,j))
    elif a=='c':
        for i in range(int(b)): mon('mouse_button 1'); time.sleep(.1); mon('mouse_button 0'); time.sleep(.1)
    elif a=='w': time.sleep(float(b))
    elif a=='s':
        mon('screendump %s/%s.ppm'%(D,b)); time.sleep(.5)
        Image.open('%s/%s.ppm'%(D,b)).save('%s/%s.png'%(D,b))
time.sleep(1); q.kill(); q.wait()
os.mkdir(D+'/o'); subprocess.run(['mcopy','-n','-i',I,'::/O/*',D+'/o/'],env=env,stderr=subprocess.DEVNULL)
