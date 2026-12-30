# SPDX-License-Identifier: GPL-2.0-or-later
import os
TOOLS=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','..','..','tools')
import struct,subprocess,os,sys
sys.argv=['x']; src=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'mkf.py'),encoding='utf-8').read().split("out=open('f.img'")[0]
src=src.replace("parts=[(63,20*MB,6,16),(63+20*MB,40*MB,0xc,32),(63+60*MB,20*MB,6,16)]","parts=[(63,20*MB,7,0),(63+20*MB,20*MB,6,16),(63+40*MB,20*MB,7,0),(63+60*MB,40*MB,0xc,32)]").replace("tot=63+80*MB","tot=63+100*MB")
exec(src)
open('h.img','wb').truncate(tot*512)
o=open('h.img','r+b'); o.write(m); o.close()
os.makedirs('hq/EAORD/UNTER',exist_ok=True)
for i in range(1,8): open('hq/D%d.TXT'%i,'wb').write(b'Datei %d\r\n'%i*(700*i))
open('hq/EAORD/X.TXT','w').write('x'*3000); open('hq/EAORD/UNTER/Y.TXT','w').write('y'*3000)
for p in (0,2):
    s,n,_,_=parts[p]
    run('python3','-I',os.path.join(TOOLS,'mkhpfs.py'),'h.img','--sectors',str(n),'--offset',str(s),'--add','hq')
    d=bytearray(open('h.img','rb').read()); B=s*512
    g=lambda s:B+s*512
    bmd=struct.unpack_from('<I',d,g(16)+24)[0]; b0=struct.unpack_from('<I',d,g(bmd))[0]
    free=lambda i:d[g(b0)+(i>>3)]>>(i&7)&1
    def take(i): d[g(b0)+(i>>3)]&=~(1<<(i&7))&255
    fn=[i for i in range(n) if d[g(i):g(i)+4]==struct.pack('<I',0xF7E40AAE)]
    nm=lambda i:bytes(d[g(i)+13:g(i)+13+d[g(i)+12]])
    if p==0:
        bl=struct.unpack_from('<I',d,g(16)+32)[0]
        fr=[i for i in range(9000,16000) if free(i)][:3]
        for k,i in enumerate(fr): struct.pack_into('<I',d,g(bl)+4+4*k,i); take(i)
        struct.pack_into('<I',d,g(16)+20,3)
        for i in fn:
            for want,new in ((b'D5.TXT',5000),(b'D3.TXT',0)):
                if nm(i)==want:
                    size=struct.unpack_from('<I',d,g(i)+0xA0)[0]
                    print('Fnode',i,nm(i),'Groesse',size,'->',new,'Extents',struct.unpack_from('<III',d,g(i)+64))
                    struct.pack_into('<I',d,g(i)+0xA0,new)
                    k=0
                    while True:   # Verzeichniseintrag
                        k=d.find(want,k+1)
                        if k<0: break
                        e=k-31
                        if struct.unpack_from('<I',d,e+4)[0]==i and d[e+30]==len(want): struct.pack_into('<I',d,e+12,new); print('Eintrag')
        sp=g(17); d[sp+8]|=1
    else:
        for i in fn:
            if nm(i)==b'EAORD':
                run_=next(j for j in range(9000,16000) if all(free(j+q) for q in range(8)))
                struct.pack_into('<II',d,g(i)+44,8*512,run_)
                for q in range(8): take(run_+q); d[g(run_+q):g(run_+q)+512]=bytes(512)
                print('EA an',i)
    open('h.img','wb').write(d)
os.makedirs('w2/Unterordner',exist_ok=True)
for i in range(120): open('w2/Ein langer Name %03d.txt'%i,'w').write(('Zeile %d\r\n'%i)*(i*9))
open('w2/Unterordner/Gross.bin','wb').write(os.urandom(3000000))
out=open('h.img','r+b')
for p in (1,3):
    s,n,t,bits=parts[p]; f=mkp(n,s,bits)
    subprocess.run('mcopy -s -i p.img w2/* ::/',shell=True,check=True,env=env)
    v=V(f); fr=[c for c in range(5000 if p==1 else 30000,9000 if p==1 else 80000) if v.get(c)==0]
    for c in (fr[0],fr[1],fr[500]): v.put(c,0xfff7 if p==1 else 0xffffff7)
    print('defekt',fr[0],fr[1],fr[500])
    out.seek(s*512); out.write(v.d)
out.close()
