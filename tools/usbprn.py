#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Bildet einen USB-Drucker fuer QEMU nach (usbredir-Protokoll), Pruefmittel
fuer USBPRINT.SYS (docs/USB.md "Pruefung").

  usbprn.py PORT AUSGABE [hs] [xhci]   hs = High-Speed (EHCI), xhci = am xHCI
                                       (dort verlangt QEMU 64-Bit-Kennungen)
  qemu ... -chardev socket,id=c,host=127.0.0.1,port=PORT \\
           -device usb-redir,chardev=c,bus=u.0

Der Drucker schreibt alles nach AUSGABE. Ein Wort an PORT+1 steuert ihn,
die Antwort ist die Zahl der gedruckten Bytes: stall (nimmt nichts), go,
slow, paper (kein Papier), ok, unplug, plug, stat."""
import socket,struct,sys,threading,time
port=int(sys.argv[1]); outf=open(sys.argv[2],'wb'); hs='hs' in sys.argv[3:]; X='xhci' in sys.argv[3:]
KOPF,BULK='<IIQ' if X else '<III','<BBHIH' if X else '<BBHI'
MP=512 if hs else 64
DEV=struct.pack('<BBHBBBBHHHBBBB',18,1,0x200 if hs else 0x110,0,0,0,64,0x3f0,0x1234,0x100,1,2,3,1)
CFG=struct.pack('<BBHBBBBB',9,2,32,1,1,0,0xc0,0)+struct.pack('<BBBBBBBBB',9,4,0,0,2,7,1,2,0)+\
 struct.pack('<BBBBHB',7,5,1,2,MP,0)+struct.pack('<BBBBHB',7,5,0x82,2,MP,0)
ID=b'MFG:Hewlett-Packard;MDL:LaserJet 4;CMD:PCL,PJL,POSTSCRIPT;CLS:PRINTER;'
ID=struct.pack('>H',len(ID)+2)+ID
QUAL=struct.pack('<BBHBBBBBB',10,6,0x200,0,0,0,64,1,0)
STR={0:struct.pack('<BBH',4,3,0x409)}
for i,s in ((1,'HP'),(2,'LaserJet 4'),(3,'X1')):
    b=s.encode('utf-16le'); STR[i]=bytes([len(b)+2,3])+b
mode='go'; paper=0x18; conn=None; lk=threading.Lock(); pend=[]; tot=0; cfg=0
def send(t,i,b):
    with lk:
        try: conn.sendall(struct.pack(KOPF if t else '<III',t,len(b),i)+b)
        except Exception as e: print('send',e,flush=True)
def plug():
    n=lambda f,l: bytes((f(k) for k in range(l)))
    send(4,0,struct.pack('<I',1)+bytes(32)+bytes([7])+bytes(31)+bytes([1])+bytes(31)+bytes([2])+bytes(31))
    ty=[255]*32; ty[0]=ty[16]=0; ty[1]=2; ty[18]=2
    mps=[0]*32; mps[0]=mps[16]=64; mps[1]=mps[18]=MP
    send(5,0,bytes(ty)+bytes(32)+bytes(32)+struct.pack('<32H',*mps))
    send(1,0,struct.pack('<BBBBHHH',2 if hs else 1,0,0,0,0x3f0,0x1234,0x100))
def bulk(ep,st,ln,sid): return struct.pack(BULK,ep,st,ln&65535,sid,*([ln>>16] if X else []))
def done(i,ep,ln,sid,data):
    global tot
    outf.write(data); outf.flush(); tot+=len(data)
    send(101,i,bulk(ep,0,ln,sid))
def ctl():
    global mode,paper
    s=socket.socket(); s.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1); s.bind(('127.0.0.1',port+1)); s.listen(5)
    while 1:
        c,_=s.accept(); m=c.recv(100).decode().strip()
        if m in('stall','go','slow'):
            mode=m
        elif m=='paper': paper=0x38
        elif m=='ok': paper=0x18
        elif m=='unplug':              # erst nichts mehr nehmen: QEMU verwirft sonst
            alt=mode; mode='stall'; time.sleep(.5)      # Quittungen, die es noch nicht
            with lk2: pend.clear(); send(2,0,b'')       # weitergegeben hat
            mode=alt
        elif m=='plug': plug()
        c.sendall(b'%d\n'%tot); c.close()
def worker():                          # Drucker nimmt Pakete einzeln der Reihe nach
    while 1:
        with lk2:
            p=pend.pop(0) if pend and mode!='stall' else None
            if p: done(*p)
        if p is None: time.sleep(.0005); continue
        if mode=='slow': time.sleep(.01)
lk2=threading.Lock()
threading.Thread(target=worker,daemon=True).start()
threading.Thread(target=ctl,daemon=True).start()
s=socket.socket(); s.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1); s.bind(('127.0.0.1',port)); s.listen(1)
conn,_=s.accept(); f=conn.makefile('rb')
send(0,0,b'fakeprn'.ljust(64,b'\0')+struct.pack('<I',(1<<1)|(1<<4)|(3<<5 if X else 0)))
t0=time.time(); k='<III'
while 1:
    h=f.read(struct.calcsize(k))
    if len(h)<struct.calcsize(k): break
    t,l,i=struct.unpack(k,h); k=KOPF; b=f.read(l)
    if t==0: plug()
    elif t==6: cfg=b[0]; send(8,i,bytes([0,cfg]))
    elif t==7: send(8,i,bytes([0,cfg]))
    elif t==9: send(11,i,bytes([0,b[0],b[1]]))
    elif t==10: send(11,i,bytes([0,b[0],0]))
    elif t==21:
        with lk2:
            n=[p for p in pend if p[0]==i]
            for p in n: pend.remove(p); send(101,i,bulk(p[1],1,0,p[3]))
        print('%.1f cancel %d %s'%(time.time()-t0,i,bool(n)),flush=True)
    elif t==100:
        ep,rq,rt,st,v,x,ln=struct.unpack('<BBBBHHH',b[:10]); r=None
        if rt==0x80 and rq==6:
            r={1:DEV,2:CFG,6:QUAL if hs else None,3:STR.get(v&255)}.get(v>>8)
        elif rt==0xA1 and rq==0: r=ID
        elif rt==0xA1 and rq==1: r=bytes([paper])
        elif rt==0x80 and rq==0: r=b'\1\0'
        elif not rt&0x80: r=b''
        print('%.1f ctl rt=%02x rq=%02x v=%04x l=%d %s'%(time.time()-t0,rt,rq,v,ln,'stall' if r is None else len(r)),flush=True)
        r2=(r or b'')[:ln]
        send(100,i,struct.pack('<BBBBHHH',ep,rq,rt,4 if r is None else 0,v,x,len(r2) if rt&0x80 else ln)+(r2 if rt&0x80 else b''))
    elif t==101:
        n=struct.calcsize(BULK); ep,st,ln,sid,*hi=struct.unpack(BULK,b[:n]); ln+=(hi+[0])[0]<<16
        if ep&0x80: pass            # IN: nichts zu sagen
        else: pend.append((i,ep,ln,sid,b[n:]))
    elif t==3: print('%.1f reset'%(time.time()-t0),flush=True)
    else: print('typ',t,l,flush=True)
