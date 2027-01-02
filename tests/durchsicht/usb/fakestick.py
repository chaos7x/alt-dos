#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Nachgebildeter USB-Speicher fuer QEMU (usbredir-Protokoll) mit Macken,
Pruefmittel fuer USBSTOR.SYS; Aufruf ueber stumm.sh.

  fakestick.py PORT ABBILD MACKE
  qemu ... -chardev socket,id=c,host=127.0.0.1,port=PORT \\
           -device usb-redir,chardev=c,bus=u.0

MACKE: gut      keine
       stumm    nimmt den ersten Befehl, antwortet nie
       taub     nimmt nicht einmal den Befehl
       ms192    bleibt an MODE SENSE haengen, ausser mit 192 Byte
       ms       bleibt an MODE SENSE immer haengen
       msstall  lehnt MODE SENSE mit STALL ab
       s4k      Sektoren zu 4096 Byte
       uas      wie eine USB-3-SSD, die der Wirt einer VM auf UAS gestellt hat:
                hoert auf Bulk-Only erst nach SET_INTERFACE 0
       uas2     ebenso, nach jedem Reset wieder auf UAS, und nach dem ersten
                SET_INTERFACE noch stumm, bis zum zweiten Reset (so gemessen
                an 2109:0715 in VMware Fusion)
       weg=N    zieht sich nach dem N-ten Lesebefehl ab, ohne ihn zu beantworten
Haengt es, hilft nur ein Reset des Anschlusses. Jeder Befehl kommt mit Zeit
auf die Standardausgabe."""
import socket,struct,sys,time
port=int(sys.argv[1]); img=open(sys.argv[2],'r+b'); bad=sys.argv[3]
img.seek(0,2); nsec=img.tell()//512
MP=512
DEV=struct.pack('<BBHBBBBHHHBBBB',18,1,0x200,0,0,0,64,0x1234,0x5678,0x100,0,0,0,1)
CFG=struct.pack('<BBHBBBBB',9,2,32,1,1,0,0x80,50)+struct.pack('<BBBBBBBBB',9,4,0,0,2,8,6,0x50,0)+\
 struct.pack('<BBBBHB',7,5,0x81,2,MP,0)+struct.pack('<BBBBHB',7,5,2,2,MP,0)
alt=0
klemmt=2 if bad=='uas2' else 0; gewaehlt=False
if bad in('uas','uas2'):                          # Fassung 1: Protokoll 62h, vier Leitungen
    alt=1; CFG=CFG[:2]+struct.pack('<H',69)+CFG[4:]+struct.pack('<BBBBBBBBB',9,4,0,1,4,8,6,0x62,0)+\
     b''.join(struct.pack('<BBBBHB',7,5,e,2,MP,0) for e in (2,0x81,3,0x83))
QUAL=struct.pack('<BBHBBBBBB',10,6,0x200,0,0,0,64,1,0)
HD='<IIQ'; t0=time.time()
def log(*a): print('%6.1f'%(time.time()-t0),*a,flush=True)
s=socket.socket(); s.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1); s.bind(('127.0.0.1',port)); s.listen(1)
conn,_=s.accept(); f=conn.makefile('rb')
def send(t,i,b): conn.sendall(struct.pack(HD if t else '<III',t,len(b),i)+b)
def plug():
    send(4,0,struct.pack('<I',1)+bytes([0])+bytes(31)+bytes([8])+bytes(31)+bytes([6])+bytes(31)+bytes([0x50])+bytes(31))
    ty=[255]*32; ty[0]=ty[16]=0; ty[2]=2; ty[17]=2
    mps=[0]*32; mps[0]=mps[16]=64; mps[2]=mps[17]=MP
    send(5,0,bytes(ty)+bytes(32)+bytes(32)+struct.pack('<32H',*mps))
    send(1,0,struct.pack('<BBBBHHH',2,0,0,0,0x1234,0x5678,0x100))
hang=False; stall=False; out=b''; want=None; need=0; inq=[]; rq_in=[]; sense=(6,0x29); reads=0; gone=False
def bulkdone(i,ep,st,ln,sid,data=b''):
    send(101,i,struct.pack('<BBHIH',ep,st,ln&0xFFFF,sid,ln>>16)+data)
def csw(tag,rest,st): inq.append(struct.pack('<IIIB',0x53425355,tag,rest,st))
def command(w):
    global hang,stall,want,need,sense,reads,gone
    sig,tag,ln,fl,lun,n=struct.unpack('<IIIBBB',w[:15]); c=w[15:15+n]; op=c[0]; d=None; st=0
    log('Befehl %02x Laenge %d'%(op,ln))
    if bad=='stumm' or op==0x1A and (bad=='ms' or bad=='ms192' and ln!=192): hang=True; log('haengt'); return
    if op==0x12: d=(bytes([0,0,5,2,31,0,0,0])+b'Pruef   '+b'USB-SSD         '+b'1.00')[:ln]
    elif op==3: d=(bytes([0x70,0,sense[0],0,0,0,0,10,0,0,0,0,sense[1]])+bytes(5))[:ln]; sense=(0,0)
    elif sense[0]==6: st=1
    elif op in(0,0x35,0x1B): pass
    elif op==0x25: d=struct.pack('>II',(nsec>>3 if bad=='s4k' else nsec)-1,4096 if bad=='s4k' else 512)
    elif op==0x1A:
        if bad=='msstall': stall=True; sense=(5,0x24); csw(tag,ln,1); return
        d=bytes([3,0,0,0])
    elif op==0x28:
        reads+=1
        if bad=='weg=%d'%reads: gone=True; log('abgezogen'); send(2,0,b''); return
        a,k=struct.unpack('>IxH',c[2:9]); img.seek(a*512); d=img.read(k*512)
    elif op==0x2A: a=struct.unpack('>I',c[2:6])[0]; want=(a,tag); need=ln; return
    else: st=1; sense=(5,0x20)
    if d: inq.append(d)
    elif ln and st:                     # Daten verlangt, keine da
        stall=True
    csw(tag,ln-len(d or b''),st)
def pump():                             # wartende IN-Auftraege bedienen
    global stall
    while rq_in and not hang and not gone:
        if stall: i,ep,ln,sid=rq_in.pop(0); stall=False; bulkdone(i,ep,4,0,sid); continue
        if not inq: break
        i,ep,ln,sid=rq_in.pop(0); d=inq.pop(0)
        if len(d)>ln: inq.insert(0,d[ln:]); d=d[:ln]
        bulkdone(i,ep,0,len(d),sid,d)
def reset():
    global hang,stall,out,want,need,sense
    hang=stall=False; out=b''; want=None; need=0; inq.clear(); sense=(6,0x29)
send(0,0,b'fakestick'.ljust(64,b'\0')+struct.pack('<I',(1<<1)|(1<<4)|(1<<5)|(1<<6)))
hi=0; offen={}
while 1:
    n=16 if hi else 12; h=f.read(n)
    if len(h)<n: break
    t,l,i=struct.unpack(HD if hi else '<III',h); hi=1; b=f.read(l)
    if t==0: plug()
    elif t==3:
        log('Reset'); reset()
        if bad=='uas2': alt=1; klemmt-=klemmt>0 and gewaehlt
    elif t in(6,7): send(8,i,bytes([0,b[0] if t==6 else 1]))
    elif t==9: alt=b[1]; gewaehlt=True; log('SET_INTERFACE',b[0],alt); send(11,i,bytes([0,b[0],b[1]]))
    elif t==10: send(11,i,bytes([0,b[0],0]))
    elif t==21:
        n=[p for p in rq_in if p[0]==i]
        for p in n: rq_in.remove(p); bulkdone(p[0],p[1],1,0,p[3])
        p=offen.pop(i,None)             # QEMU wartet darauf, EHCI nimmt die Nummer wieder
        if p: send(*p)
    elif t==100:
        ep,rq,rt,st,v,x,ln=struct.unpack('<BBBBHHH',b[:10]); r=None
        if rt==0x80 and rq==6: r={1:DEV,2:CFG,6:QUAL}.get(v>>8)
        elif rt==0xA1 and rq==0xFE: r=b'\0'
        elif rt==0x80 and rq==0: r=b'\0\0'
        elif rt==0x21 and rq==0xFF:
            if hang and bad!='uas2': log('Bulk-Only Reset, haengt weiter'); offen[i]=(100,i,struct.pack('<BBBBHHH',ep,rq,rt,1,v,x,0)); continue
            if not klemmt: reset()
            r=b''
        elif not rt&0x80: r=b''
        r2=(r or b'')[:ln]
        send(100,i,struct.pack('<BBBBHHH',ep,rq,rt,4 if r is None else 0,v,x,len(r2) if rt&0x80 else ln)+(r2 if rt&0x80 else b''))
    elif t==101:
        ep,st,ln,sid=struct.unpack('<BBHI',b[:8]); ln+=struct.unpack('<H',b[8:10])[0]<<16; d=b[10:]
        if gone: continue
        if ep&0x80: rq_in.append((i,ep,ln,sid))
        elif bad=='taub' or hang or alt or klemmt: hang=True; log('nimmt nichts'); offen[i]=(101,i,struct.pack('<BBHIH',ep,1,0,sid,0)); continue
        else:
            if want:
                out+=d
                if len(out)>=need: img.seek(want[0]*512); img.write(out); csw(want[1],0,0); out=b''; want=None
            else: command(d)
            bulkdone(i,ep,0,len(d),sid)
        pump()
