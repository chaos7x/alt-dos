# SPDX-License-Identifier: GPL-2.0-or-later
import struct,subprocess,os,sys
src=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'mkf.py'),encoding='utf-8').read().split("out=open('f.img'")[0]
A=49158
src=src.replace("parts=[(63,20*MB,6,16),(63+20*MB,40*MB,0xc,32),(63+60*MB,20*MB,6,16)]","parts=[(63,20*MB,0x83,0),(63+20*MB,20*MB,0x83,0),(63+40*MB,%d,6,16),(63+70*MB,40*MB,0xc,32)]"%A).replace("tot=63+80*MB","tot=63+110*MB")
exec(src)
os.makedirs('ne/Ordner',exist_ok=True)
for x in ('x1Q','x20','Datei mit langem Namen.txt','kurz.txt'): open('ne/'+x,'w').write(x*900)
open('ne/Ordner/innen.txt','w').write('i'*7000)
os.makedirs('br/KAPUTT',exist_ok=True); os.makedirs('br/ENDE',exist_ok=True)
for i in range(60): open('br/ENDE/D%02d.TXT'%i,'w').write('e%d'%i)
open('br/KAPUTT/A.TXT','w').write('a'); open('br/C.TXT','w').write('c'*5000)
out=open('e.img','wb'); out.truncate(tot*512); out.write(m)
def put(f,p): out.seek(parts[p][0]*512); out.write(open(f,'rb').read())
def mke(f,n,t,d,*a):
    if os.path.exists(f): os.remove(f)
    open(f,'wb').truncate(n*512); run('mke2fs','-F','-q','-t',t,'-b','1024','-O','^resize_inode,^dir_index',*a,'-d',d,f,stderr=subprocess.DEVNULL)
mke('p0.img',parts[0][1],'ext2','ne'); put('p0.img',0)
mke('p1.img',parts[1][1],'ext3','br')
def dbg(*c): 
    return subprocess.run(['debugfs','-w','-f','-','p1.img'],input='\n'.join(c)+'\n',capture_output=True,text=True).stdout
b=int(dbg('blocks /ENDE').split('ENDE')[1].split()[0]); k=int(dbg('blocks /KAPUTT').split('KAPUTT')[1].split()[0]); 
ino=lambda p:int(dbg('stat '+p).split('Inode:')[1].split()[0])
d=bytearray(open('p1.img','rb').read()); o=b*1024; p=0; last=0
while p<1024: last=p; p+=struct.unpack_from('<H',d,o+p+4)[0]
print('letzter Eintrag',last,d[o+last:o+last+20])
# letzten Eintrag so kuerzen, dass 8 Byte Rest bleiben
struct.pack_into('<H',d,o+last+4,1024-last-8); d[o+1016:o+1024]=struct.pack('<IHBB',99999,300,4,1)
open('p1.img','wb').write(d)
if 'j' in sys.argv[1:]:
    dbg('sif <8> block[0] 0','sif /KAPUTT block[0] 0','ssv state 0')
put('p1.img',1)
for i,(p,sp) in enumerate(((2,2),(3,8))):
    s,n,t,bits=parts[p]; f='p.img'
    if os.path.exists(f): os.remove(f)
    open(f,'wb').truncate(n*512)
    run('mkfs.fat','-a','-F',str(bits),'-h',str(s),'-s',str(sp),*(['-R','3','-r','512'] if p==2 else ['-R','32']),f) if bits==16 else run('mkfs.fat','-a','-F','32','-h',str(s),'-s','1',f)
    subprocess.run('mcopy -s -i p.img w2/* ::/',shell=True,check=True,env=env)
    v=V(f); print('daten ab',v.i['data'],'n',n)
    put(f,p)
out.close()
