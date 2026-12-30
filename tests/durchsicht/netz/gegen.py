# SPDX-License-Identifier: GPL-2.0-or-later
"""gegen.py PORT QEMUPORT : Gegenstelle am Kabel (QEMU -netdev socket,udp=...).
DHCP mit zwei Servern (der zweite nennt spaet eine andere Domaene), ARP, Router
mit zwei Praefixen (das erste gibt eine lange Adresse; das zweite nur noch gueltig, nicht mehr bevorzugt), DNS, der
nur "gut" kennt und sonst schweigt, 10.9.9.9 zieht nach 40 s auf eine andere
Karte um und meldet das mit einer ARP-Anfrage. Zaehlt, was der Gast tut."""
import socket,struct,sys,time,select
P,Q=int(sys.argv[1]),int(sys.argv[2])
s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.bind(('127.0.0.1',P))
R=b'\x02\0\0\0\0\1'; A=b'\x02\0\0\0\0\x0a'; B=b'\x02\0\0\0\0\x0b'; BC=b'\xff'*6
RI=bytes([10,9,9,1]); NI=bytes([10,9,9,9]); GI=bytes([10,9,9,50])
def cs(b):
    b+=b'\0'*(len(b)&1); t=sum(struct.unpack('>%dH'%(len(b)//2),b))
    while t>>16: t=(t&65535)+(t>>16)
    return ~t&65535
def tx(f): s.sendto(f.ljust(60,b'\0'),('127.0.0.1',Q))
def ip(sm,dm,si,di,pr,d):
    h=struct.pack('>BBHHHBBH4s4s',0x45,0,20+len(d),1,0,64,pr,0,si,di); h=h[:10]+struct.pack('>H',cs(h))+h[12:]
    tx(dm+sm+b'\x08\0'+h+d)
def udp(sm,dm,si,di,sp,dp,d): ip(sm,dm,si,di,17,struct.pack('>HHHH',sp,dp,8+len(d),0)+d)
def dhcp(req,typ,srv,dom):
    o=b'\x35\1'+bytes([typ])+b'\x36\4'+srv+b'\x33\4\0\0\x0e\x10\1\4\xff\xff\xff\0\3\4'+RI+b'\6\4'+RI+b'\x0f'+bytes([len(dom)])+dom+b'\xff'
    udp(R,BC,srv,b'\xff'*4,67,68,b'\2\1\6\0'+req[4:8]+b'\0'*8+GI+srv+b'\0'*4+req[28:44]+b'\0'*192+b'\x63\x82\x53\x63'+o)
ll=bytes.fromhex('fe800000000000000000000000000001'); al=bytes.fromhex('ff020000000000000000000000000001')
def ra():
    pio=lambda p,v,w:struct.pack('>BBBBIII',3,4,64,0xC0,v,w,0)+bytes.fromhex(p).ljust(16,b'\0')
    d=struct.pack('>BBHBBHII',134,0,0,64,0,1800,0,0)+b'\1\1'+R+pio('20010db8a1b2c3d4',3600,1800)+pio('20010db800020000',3600,0)
    ph=ll+al+struct.pack('>II',len(d),58); c=cs(ph+d); d=d[:2]+struct.pack('>H',c)+d[4:]
    tx(b'\x33\x33\0\0\0\1'+R+b'\x86\xdd'+struct.pack('>IHBB',6<<28,len(d),58,255)+ll+al+d)
t0=time.time(); nra=t0+2; gm=None; ack=0; dad={}; mv=0; last=None; pn=po=0; dn=[]
while time.time()-t0<float(sys.argv[3]):
    if time.time()>nra: nra+=3; ra()
    if ack and last and time.time()>ack+1: dhcp(last,2,bytes([10,9,9,2]),b'andere.test'); ack=0
    if not mv and gm and time.time()-t0>40: mv=1; tx(BC+B+b'\x08\6\0\1\x08\0\6\4\0\1'+B+NI+b'\0'*6+NI)
    if not select.select([s],[],[],.2)[0]: continue
    f=s.recv(2000); m=f[6:12]; gm=m; t=f[12:14]
    if t==b'\x08\6' and f[21]==1 and f[38:42] in(RI,NI):
        h=R if f[38:42]==RI else (B if mv else A)
        tx(m+h+b'\x08\6\0\1\x08\0\6\4\0\2'+h+f[38:42]+m+f[28:32])
    elif t==b'\x86\xdd' and f[20]==58 and f[54]==135 and f[22:38]==b'\0'*16:
        a=f[62:78].hex(); dad[a]=dad.get(a,0)+1
    elif t==b'\x08\0' and f[23]==1 and f[34]==8:
        want=R if f[30:34]==RI else (B if mv else A)
        if f[:6]!=want: po+=1; continue
        pn+=1; n=struct.unpack('>H',f[16:18])[0]; d=bytearray(f[34:14+n]); d[0]=0; d[2:4]=b'\0\0'; d[2:4]=struct.pack('>H',cs(bytes(d)))
        ip(want,m,f[30:34],f[26:30],1,bytes(d))
    elif t==b'\x08\0' and f[23]==17:
        dp=struct.unpack('>H',f[36:38])[0]; d=f[42:]
        if dp==67:
            ty=d[d.index(b'\x35\1',240)+2]
            if ty==1: dhcp(d,2,RI,b'eins.test')
            if ty==3: last=d; dhcp(d,5,RI,b'eins.test'); ack=time.time()
        if dp==53:
            q=d[12:]; n=q[1:1+q[0]]; dn.append(n.decode()); e=q.index(b'\0')+5
            if n==b'gut' and q[e-4:e-2]==b'\0\1':
                udp(R,m,RI,f[26:30],53,struct.unpack('>H',f[34:36])[0],d[:2]+b'\x81\x80\0\1\0\1\0\0\0\0'+q[:e]+b'\xc0\x0c\0\1\0\1\0\0\0\x3c\0\4'+RI)
            elif n==b'gut': udp(R,m,RI,f[26:30],53,struct.unpack('>H',f[34:36])[0],d[:2]+b'\x81\x80\0\1\0\0\0\0\0\0'+q[:e])
print('Doppelpruefungen je Adresse:',*('%s %d'%x for x in dad.items()))
print('PING beantwortet',pn,'an die alte Karte',po); print('DNS-Fragen',len(dn))
