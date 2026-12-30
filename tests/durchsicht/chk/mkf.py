# SPDX-License-Identifier: GPL-2.0-or-later
import struct,subprocess,os,random
random.seed(1)
def run(*a,**k): return subprocess.run(a,check=True,stdout=subprocess.DEVNULL,**k)
env=dict(os.environ,MTOOLS_SKIP_CHECK='1')
MB=2048
parts=[(63,20*MB,6,16),(63+20*MB,40*MB,0xc,32),(63+60*MB,20*MB,6,16)]
tot=63+80*MB
m=bytearray(512)
for i,(s,n,t,_) in enumerate(parts): m[446+16*i:462+16*i]=struct.pack('<BBBBBBBBII',0,1,1,0,t,15,63,7,s,n)
m[510:]=b'\x55\xaa'
def mkp(n,s,bits):
    f='p.img'
    if os.path.exists(f): os.remove(f)
    open(f,'wb').truncate(n*512)
    a=['mkfs.fat','-F',str(bits),'-h',str(s)]
    if bits==32: a+=['-s','1']
    else: a+=['-s','4']
    run(*a,f); return f
def mt(*a): subprocess.run(a,check=True,env=env)
open('a.txt','wb').write(b'Inhalt\r\n'*600)
def fatinfo(d):
    bps,spc,res,nf,re,ts,_,fs=struct.unpack_from('<HBHBHHBH',d,11)
    f32=fs==0
    if f32: fs=struct.unpack_from('<I',d,36)[0]
    root=res+nf*fs; data=root+(re*32+511)//512
    return dict(spc=spc,res=res,fs=fs,root=root,data=data,f32=f32,rc=struct.unpack_from('<I',d,44)[0] if f32 else 0,re=re)
class V:
    def __init__(s,f): s.d=bytearray(open(f,'rb').read()); s.i=fatinfo(s.d)
    def coff(s,c): return (s.i['data']+(c-2)*s.i['spc'])*512
    def get(s,c):
        o=s.i['res']*512
        return struct.unpack_from('<I',s.d,o+4*c)[0]&0xfffffff if s.i['f32'] else struct.unpack_from('<H',s.d,o+2*c)[0]
    def put(s,c,v):
        for k in range(2):
            o=(s.i['res']+k*s.i['fs'])*512
            if s.i['f32']: struct.pack_into('<I',s.d,o+4*c,v)
            else: struct.pack_into('<H',s.d,o+2*c,v)
    def ent(s,name):  # Eintrag im Stamm
        a=s.coff(s.i['rc']) if s.i['f32'] else s.i['root']*512
        k=s.d.index(name.ljust(11).encode(),a); return k
    def clus(s,e): return struct.unpack_from('<H',s.d,e+26)[0]
out=open('f.img','wb'); out.truncate(tot*512); out.write(m)
for pi,(s,n,t,bits) in enumerate(parts[:2]):
    f=mkp(n,s,bits); p=['-i',f]
    for x in ('LOOP','BADSUB','BADSUB/SUB','TIEF','GUT'): mt('mmd',*p,'::/'+x)
    for x in ('LOOP','BADSUB','GUT'): mt('mcopy',*p,'a.txt','::/%s/A.TXT'%x)
    q='::/TIEF'
    for i in range(30): q+='/D%d'%i; mt('mmd',*p,q)
    mt('mcopy',*p,'a.txt',q+'/TIEF.TXT')
    v=V(f)
    e=v.ent('LOOP'); c=v.clus(e); v.put(c,c)
    e=v.ent('BADSUB'); c=v.clus(e)
    k=v.d.index(b'SUB        ',v.coff(c)); struct.pack_into('<H',v.d,k+26,0); struct.pack_into('<H',v.d,k+20,0)
    out.seek(s*512); out.write(v.d)
# P3: 200 verwaiste LFN-Saetze in einem Verzeichnis
s,n,t,bits=parts[2]; f=mkp(n,s,bits); mt('mmd','-i',f,'::/W')
os.makedirs('w',exist_ok=True)
for i in range(200): open('w/Ein langer Name %03d.txt'%i,'w').write(str(i))
subprocess.run('mcopy -i p.img w/* ::/W/',shell=True,check=True,env=env)
v=V(f); c=v.clus(v.ent('W')); k=0
while c<0xfff8:
    o=v.coff(c)
    for j in range(0,v.i['spc']*512,32):
        x=o+j
        if v.d[x+11]==0x0f: last=1
        elif v.d[x] not in (0,0xe5,0x2e): 
            if k<150: v.d[x:x+1]=b'\xe5'; cc=v.clus(x); v.put(cc,0) if cc else 0
            k+=1
    c=v.get(c)
print('Kurz',k)
out.seek(s*512); out.write(v.d); out.close()
