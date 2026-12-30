# SPDX-License-Identifier: GPL-2.0-or-later
import struct,subprocess
# x.img: Partition 6 GB exFAT, Datei GROSS.BIN 5 GB am Stueck (Eintrag von Hand)
P=2048; N=12*1024*1024
open('xp.img','wb').truncate(N*512)
subprocess.run(['mkfs.exfat','-c','32K','-L','XF','xp.img'],check=True,capture_output=True)
f=open('xp.img','r+b'); b=f.read(512)
fat,flen,heap,ncl,root=struct.unpack_from('<IIIII',b,80); csh=b[109]; cb=512<<csh
off=lambda c:(heap<<9)+(c-2)*cb
f.seek(off(root)); d=bytearray(f.read(cb)); e=0
while d[e]:
    if d[e]==0x81: bm=struct.unpack_from('<I',d,e+20)[0]
    e+=32
first=100; size=5*1024**3+1000; n=(size+cb-1)//cb
name='GROSS.BIN'
def cs(x,skip=()):
    s=0
    for i,c in enumerate(x):
        if i in skip: continue
        s=((s&1)<<15)+(s>>1)+c&0xFFFF
    return s
a=bytearray(96); a[0]=0x85;a[1]=2;struct.pack_into('<HxxIII',a,4,0x20,0x5A216000,0x5A216000,0x5A216000)
u=name.encode('utf-16le'); a[32]=0xC0;a[33]=3;a[35]=len(name);struct.pack_into('<H',a,36,cs(u));struct.pack_into('<QxxxxIQ',a,40,size,first,size)
a[64]=0xC1;a[66:66+len(u)]=u;struct.pack_into('<H',a,2,cs(a,(2,3)))
f.seek(off(root)+e);f.write(a)
f.seek(off(bm));m=bytearray(f.read((ncl+7)//8))
for c in range(first-2,first-2+n): m[c>>3]|=1<<(c&7)
f.seek(off(bm));f.write(m);f.close()
h=bytearray(512);h[446:462]=struct.pack('<BBBBBBBBII',0,254,255,255,7,254,255,255,P,N);h[510:]=b'\x55\xaa'
subprocess.run('truncate -s %d x.img; dd if=xp.img of=x.img bs=1M seek=1 conv=notrunc,sparse 2>/dev/null'%((P+N+2048)*512),shell=True)
o=open('x.img','r+b');o.write(h)
