# SPDX-License-Identifier: GPL-2.0-or-later
# mksf2.py : BANK.SF2 (reine Sinustoene, 5 MB Klaenge, ein Preset aus der
# GM-ROM) und BANK.MID (Soll je 1 s: 440 Hz, 880 Hz, 330 Hz nur links,
# 220 Hz, 1000 Hz Schlagzeug, Stille fuer das ROM-Preset, 440 Hz)
import math,struct
SR=44100
smp=[]; dat=bytearray()
def sam(name,f,sr,n,root,rom=0):
    # ganze Schwingungen, damit die Schleife glatt ist
    k=round(f*n/sr); st=len(dat)//2
    if not rom:
        w=[int(12000*math.sin(2*math.pi*k*i/n)) for i in range(n)]
        w=w*3
        dat.extend(struct.pack('<%dh'%len(w),*w)+bytes(92))
    c=1200*math.log2((k*sr/n)/(440*2**((root-69)/12)))
    smp.append(struct.pack('<20sIIIIIBbHH',name,st,st+3*n,st+n,st+2*n,sr,root,-round(c),0,0x8001 if rom else 1))
sam(b'A4',440,44100,4410,69)
sam(b'E4',329.63,22050,2205*4,64)
dat.extend(bytes(5<<20))                # der Rest liegt hinter 5 MB
sam(b'A3',220,44100,4410,57)
sam(b'KLICK',1000,44100,4410,83)
sam(b'ROM',440,44100,4410,69,1)
smp.append(struct.pack('<20sIIIIIBbHH',b'EOS',0,0,0,0,0,0,0,0,0))
G=lambda o,v: struct.pack('<Hh',o,v)
def ck(t,b): return t+struct.pack('<I',len(b))+b+(b'\0' if len(b)&1 else b'')
inst=ibag=igen=phdr=pbag=pgen=b''; ni=0
for i,(nm,pan) in enumerate([(b'I0',0),(b'I1',-500),(b'I2',0),(b'I3',0),(b'I4',0)]):
    inst+=struct.pack('<20sH',nm,i); ibag+=struct.pack('<HH',len(igen)//4,0)
    igen+=G(17,pan)+G(54,1)+G(53,i)
inst+=struct.pack('<20sH',b'EOI',5); ibag+=struct.pack('<HH',len(igen)//4,0); igen+=G(0,0)
for i,(p,b) in enumerate([(0,0),(1,0),(2,0),(0,128),(3,0)]):
    phdr+=struct.pack('<20sHHHIII',b'P%d'%i,p,b,i,0,0,0); pbag+=struct.pack('<HH',i,0); pgen+=G(41,i)
phdr+=struct.pack('<20sHHHIII',b'EOP',0,0,5,0,0,0); pbag+=struct.pack('<HH',5,0); pgen+=G(0,0)
Z=bytes(10)
info=b'INFO'+ck(b'ifil',struct.pack('<HH',2,1))+ck(b'isng',b'EMU8000\0')+ck(b'INAM',b'Pruefbank\0')
pd=b'pdta'+ck(b'phdr',phdr)+ck(b'pbag',pbag)+ck(b'pmod',Z)+ck(b'pgen',pgen)+ck(b'inst',inst)+ck(b'ibag',ibag)+ck(b'imod',Z)+ck(b'igen',igen)+ck(b'shdr',b''.join(smp))
body=b'sfbk'+ck(b'LIST',info)+ck(b'LIST',b'sdta'+ck(b'smpl',bytes(dat)))+ck(b'LIST',pd)
open('BANK.SF2','wb').write(b'RIFF'+struct.pack('<I',len(body))+body)
def v(n):
    o=[n&127]; n>>=7
    while n: o.insert(0,n&127|128); n>>=7
    return bytes(o)
t=b'\0\xff\x51\x03\x07\xa1\x20'         # 500 ms je Viertel zu 100
for prog,ch,key in [(0,0,69),(0,0,81),(1,0,64),(2,0,57),(0,9,83),(3,0,69),(0,0,69)]:
    t+=bytes([0,0xC0|ch,prog,0,0x90|ch,key,127])+v(200)+bytes([0x80|ch,key,0])+v(60)+bytes([0xB0|ch,7,100])
t+=b'\0\xff\x2f\0'
open('BANK.MID','wb').write(b'MThd'+struct.pack('>IHHH',6,0,1,100)+b'MTrk'+struct.pack('>I',len(t))+t)
