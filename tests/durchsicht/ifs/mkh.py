# SPDX-License-Identifier: GPL-2.0-or-later
import os
TOOLS=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','..','..','tools')
# Inhalt: 20 Dateien zum Verschieben, Ordner mit EAs, fast voll
for d in ('hq/A','hq/EAORD','hq/V'): os.makedirs(d,exist_ok=True)
for i in range(20): open('hq/A/%03d%s'%(i*37%1000,('abcdefghijklmnopqrstuvwxyz'*3)[:60]),'w').write('Datei %d\n'%i)
open('hq/.profile','w').write('punkt'); open('hq/FUELL.BIN','wb').write(bytes(3300000))
import struct,subprocess,sys
n=8064+63
m=bytearray(512); m[446:462]=struct.pack('<BBBBBBBBII',0,1,1,0,7,15,63,7,63,8064-63); m[510:]=b'\x55\xaa'
open('h.img','wb').write(m)
subprocess.run(['python3','-I',os.path.join(TOOLS,'mkhpfs.py'),'h.img','--sectors',str(8064-63),'--offset','63','--add','hq'],check=True)
d=bytearray(open('h.img','rb').read()); B=63*512
g=lambda s:B+s*512
bmd=struct.unpack_from('<I',d,g(16)+24)[0]; b0=struct.unpack_from('<I',d,g(bmd))[0]
fr=[i for i in range(8001) if d[g(b0)+(i>>3)]>>(i&7)&1]; print('frei',len(fr))
run=next(i for i in fr if all(j in fr for j in range(i,i+8)))
for s in range(8001):
    if d[g(s):g(s)+4]==struct.pack('<I',0xF7E40AAE) and b'EAORD' in d[g(s)+12:g(s)+30]:
        struct.pack_into('<II',d,g(s)+44,8*512,run)
        for j in range(run,run+8): d[g(b0)+(j>>3)]&=~(1<<(j&7))&255
        for j in range(run,run+8): d[g(j):g(j)+512]=bytes(512)
        print('EA an',s,run)
open('h.img','wb').write(d)
