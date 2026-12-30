# SPDX-License-Identifier: GPL-2.0-or-later
# baut e.img (3x ext2 zu 4 MB) und g.img (ext3 16 MB, ext2 16 MB)
import subprocess,struct,os,sys
def sh(*a,**k): return subprocess.run(a,check=True,capture_output=True,text=True,**k).stdout
def part(fn,kb,typ,cmds):
    if os.path.exists(fn): os.unlink(fn)
    open(fn,'wb').truncate(kb*1024)
    sh('mke2fs','-q','-F','-t',typ,'-b','1024','-m','0','-N','256','-I','128','-O','^resize_inode,^ext_attr',fn)
    r=subprocess.run(['debugfs','-w','-f','-',fn],input=cmds,text=True,capture_output=True)
    if 'rror' in r.stderr or 'not found' in r.stderr: print(fn,r.stderr)
def free(fn):
    return int([l for l in sh('dumpe2fs','-h',fn,stderr=None).splitlines() if l.startswith('Free blocks')][0].split()[-1]) if 0 else int([l for l in subprocess.run(['dumpe2fs','-h',fn],capture_output=True,text=True).stdout.splitlines() if l.startswith('Free blocks')][0].split()[-1])
def disk(fn,parts):
    st=63; m=bytearray(512); out=[]
    for i,(p,t) in enumerate(parts):
        n=os.path.getsize(p)//512
        n=(n+62)//63*63
        m[446+16*i:462+16*i]=struct.pack('<BBBBBBBBII',0,1,1,0,t,15,63,255,st,n); out.append((st,p)); st+=n+63
    m[510:]=b'\x55\xaa'; cy=(st//1008)+2
    with open(fn,'wb') as f:
        f.truncate(cy*1008*512); f.write(m)
        for s,p in out: f.seek(s*512); f.write(open(p,'rb').read())
    print(fn,[s for s,_ in out])
open('leer','wb'); open('b12','wb').write(b'0123456789abcdef'*768)
def fill(fn,left):
    n=free(fn)-left
    # Fuellung: n Bloecke incl. Zeiger -> probieren
    for d in range(0,40):
        k=n-d
        ind=(k>12)+((k-12-256+255)//256+1 if k>268 else 0)
        if k+ind==n: break
    open('fu','wb').write(b'F'*(k*1024))
    subprocess.run(['debugfs','-w','-f','-',fn],input='write fu FUELL.BIN\n',text=True,capture_output=True); print(fn,'frei',free(fn))
nm=['a'*244,'b'*244,'c'*244,'d'*236]
voll='mkdir VOLL\ncd VOLL\n'+''.join('write leer %s\n'%x for x in nm)+'cd /\n'
part('p1.x',4096,'ext2',voll); fill('p1.x',1)
part('p2.x',4096,'ext2','write b12 X.TXT\n'); fill('p2.x',1)
part('p3.x',4096,'ext2','write b12 A.TXT\nln A.TXT B.TXT\nset_inode_field A.TXT links_count 2\nmkdir UNTER\n')
part('p4.x',16384,'ext3','write b12 A.TXT\n')
z=b''.join(struct.pack('<I',i)*128 for i in range(64)); open('num','wb').write(z)
part('p5.x',4096,'ext2','write num NUM.BIN\n')
disk('e.img',[('p1.x',0x83),('p2.x',0x83),('p3.x',0x83)]); disk('g.img',[('p4.x',0x83),('p5.x',0x83)])
# CD mit denselben Daten und zwei Namen mit gleichem Kurznamen
os.makedirs('cd',exist_ok=True); open('cd/NUM.BIN','wb').write(z)
open('cd/abc defghi.txt','w').write('lang\n'); open('cd/abc+.txt','w').write('plus+\n')
sh('genisoimage','-quiet','-J','-o','cd.iso','cd')
open('K.TXT','wb').write(b'k'*1000); open('LEER','wb')
