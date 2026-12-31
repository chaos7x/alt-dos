# SPDX-License-Identifier: GPL-2.0-or-later
# hinten.py ABBILD : belegte Sektoren (ohne die Bitmaps selbst) je Seite von 32 GB
import struct,sys
f=open(sys.argv[1],'rb'); B=63
def r(s,k=1): f.seek((B+s)*512); return f.read(k*512)
s=r(16)
if s[:4]!=b'\x49\xe8\x95\xf9': sys.exit()
n,bd=struct.unpack_from('<I',s,16)[0],struct.unpack_from('<I',s,24)[0]; nb=(n+16383)>>14; c=[0,0]
t=struct.unpack('<%dI'%nb,r(bd,(nb+127)//128)[:4*nb])
for b,l in enumerate(t): c[b>=4096]+=min(16384,n-b*16384)-int.from_bytes(r(l,4),'little').bit_count()-4
print('belegt vor 32 GB:',c[0],'dahinter:',c[1])
