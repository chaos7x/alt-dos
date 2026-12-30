# SPDX-License-Identifier: GPL-2.0-or-later
import struct,subprocess,os,sys
sys.argv=['x']; src=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'mkf.py'),encoding='utf-8').read().split("out=open('f.img'")[0]
rep="parts=[(63,20*MB,6,16),(63+20*MB,40*MB,0xc,32),(63+60*MB,20*MB,6,16)]"
exec(src.replace(rep,"parts=[(63,5000*MB,0xc,32),(63+5000*MB,40*MB,6,16),(63+5040*MB,40*MB,0xc,32)]").replace("tot=63+80*MB","tot=63+5080*MB"))
out=open('g.img','wb'); out.truncate(tot*512); out.write(m)
s,n=parts[0][:2]
if os.path.exists('g0.img'): os.remove('g0.img')
open('g0.img','wb').truncate(n*512); run('mkfs.fat','-F','32','-s','8','-h',str(s),'g0.img')
mt('mcopy','-i','g0.img','a.txt','::/RIESIG.BIN')
f=open('g0.img','r+b'); d=bytearray(f.read(20<<20)); 
class W(V):
    def __init__(s,d): s.d=d; s.i=fatinfo(d)
v=W(d); e=v.ent('RIESIG  BIN'); struct.pack_into('<I',d,e+28,0xFFFFFFFF); c=v.clus(e); N=1<<20
print('erster',c)
fat=[c+i+1 for i in range(N-1)]+[0xfffffff]
b=struct.pack('<%dI'%N,*fat)
for k in range(2):
    o=(v.i['res']+k*v.i['fs'])*512+4*c; d[o:o+len(b)]=b
struct.pack_into('<II',d,512+488,0xffffffff,0xffffffff)
f.seek(0); f.write(d); f.close()
out.seek(s*512); out.write(d)
# E: FAT16 mit 1100 Ordnern (CONVERT /LFN braucht viele Eintraege), F: FAT32 mit Schleife
for p in (1,2):
    s,n,t,bits=parts[p]; f=mkp(n,s,bits); os.makedirs('dd',exist_ok=True)
    if p==1:
        for i in range(1100): os.makedirs('dd/ORDNER/O%04d'%i,exist_ok=True)
        subprocess.run('mcopy -s -i p.img dd/* ::/',shell=True,check=True,env=env)
    subprocess.run('mcopy -s -i p.img w2/* a.txt ::/',shell=True,check=True,env=env)
    v=V(f)
    if p==2: c=v.clus(v.ent('A       TXT')); v.put(c,c)
    out.seek(s*512); out.write(v.d)
out.close()
