# SPDX-License-Identifier: GPL-2.0-or-later
# baut im aktuellen Verzeichnis die Testplatten der Gruppe fat
import subprocess,struct,os,sys
def disk(name,mb,parts):
    s=mb*2048
    with open(name,'wb') as f:
        f.truncate(s*512); m=bytearray(512)
        for i,(st,n,t) in enumerate(parts):
            m[446+16*i:462+16*i]=b'\0'+bytes([254,255,255])+bytes([t])+bytes([254,255,255])+struct.pack('<II',st,n)
        m[510:]=b'\x55\xaa'; f.write(m)
def fs(name,st,n,*a):
    subprocess.check_call(['mkfs.fat','-h',str(st),'--offset',str(st),*a,name,str(n//2)],stdout=subprocess.DEVNULL)
disk('ea.img',8,[(63,8000,6)]); fs('ea.img',63,8000,'-F16','-s1')
disk('leer16.img',32,[(63,60000,6)]); fs('leer16.img',63,60000,'-F16','-s1')
def mc(*a): subprocess.check_call(a)
def datei(n,b): open(n,'wb').write(b)
datei('F.BIN',os.urandom(5000)); datei('Z.TXT',b'Z'*5000); datei('K.TXT',b'kurz\r\n'); datei('LEER',b'')
# fast voll: hinter FUELL bleiben nur wenige Cluster
datei('FUELL',bytes(4046336)); mc('mcopy','-i','ea.img@@32256','FUELL','::/')
# krank: Kette im Kreis, Ordner mit unmoeglichem Startcluster, unlesbarer Ordnersektor
disk('krank.img',64,[(63,16000,6)]); fs('krank.img',63,16000,'-F16','-s2')
f=open('krank.img','r+b'); b=63*512; f.seek(b); bs=f.read(512)
res,=struct.unpack_from('<H',bs,14); nf=bs[16]; re,=struct.unpack_from('<H',bs,17); spf,=struct.unpack_from('<H',bs,22)
root=b+(res+nf*spf)*512; data=root+re*32
def ent(n,a,c,sz=0): return n.ljust(11).encode()[:11]+bytes([a])+bytes(10)+struct.pack('<HHHI',0x5000,0x5b9e,c,sz)
def fat(c,v):
    for k in range(nf): f.seek(b+(res+k*spf)*512+c*2); f.write(struct.pack('<H',v))
f.seek(root); f.write(ent('KREIS',16,2)+ent('KAPUTT',16,50000)+ent('VOLL',16,3)+ent('WICHTIG TXT',32,4,6))
fat(2,2); fat(3,0xffff); fat(4,0xffff)
def clus(c): return data+(c-2)*1024
f.seek(clus(2)); f.write(b''.join(ent('X%02d'%i,32,0) for i in range(32)))
d=ent('.',16,3)+ent('..',16,0)+(b'\xe5'+ent('XALT',32,0)[1:])*14+ent('NOCH    DA',32,4,6)+bytes(15*32)
f.seek(clus(3)); f.write(d); f.seek(clus(4)); f.write(b'inhalt')
print('unlesbar', clus(3)//512+1, 'ausserhalb', clus(50000)//512)
f.close()
disk('gross.img',5000,[(63,5000*2048-63-100,12)]); fs('gross.img',63,(5000*2048-163)//2*2,'-F32','-s64')
disk('viele.img',64,[(63,130000,12)]); fs('viele.img',63,130000,'-F32','-s1')
# D: eine Datei kurz vor 4 GB (nur Kette, Inhalt Nullen); F: 1002 lange Namen
datei('G70',b''); os.truncate('G70',36700160)
open('BIG.DAT','wb').truncate(4294966784); mc('mcopy','-i','gross.img@@32256','BIG.DAT','::/'); os.remove('BIG.DAT')
os.makedirs('viel/V',exist_ok=True)
for i in range(1,1003): datei('viel/V/Urlaubsbild Nummer %04d.txt'%i,b'%d\r\n'%(i%10))
mc('mcopy','-s','-i','viele.img@@32256','viel/V','G70','::/')
disk('ea32.img',64,[(63,130000,12)]); fs('ea32.img',63,130000,'-F32','-s1'); mc('mcopy','-i','ea32.img@@32256','G70','::/')
