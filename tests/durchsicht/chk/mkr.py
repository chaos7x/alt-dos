# SPDX-License-Identifier: GPL-2.0-or-later
import os
TOOLS=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','..','..','tools')
import struct,subprocess,os,sys
sys.argv=['x']; src=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'mkf.py'),encoding='utf-8').read().split("out=open('f.img'")[0]
rep="parts=[(63,20*MB,6,16),(63+20*MB,40*MB,0xc,32),(63+60*MB,20*MB,6,16)]"
# Platte 1
s1=src.replace(rep,"parts=[(63,40*MB,6,16),(63+40*MB,48*MB,6,16),(63+88*MB,20*MB,6,16),(63+108*MB,48*MB,0xc,32)]").replace("tot=63+80*MB","tot=63+156*MB")
exec(s1)
os.makedirs('w3/Lang und breit',exist_ok=True)
open('w3/'+'L'*240+'.txt','w').write('lang')
def fill(f,dirs):
    for d in dirs: subprocess.run('mcopy -s -i %s %s/* ::/'%(f,d),shell=True,check=True,env=env)
out=open('r1.img','wb'); out.truncate(tot*512); out.write(m)
for i,(s,n,t,bits) in enumerate(parts):
    f=mkp(20*MB if i==0 else n,s,bits); fill(f,['w2'])
    if i==2: fill(f,['w3']); mt('mcopy','-i',f,'a.txt','::/WEG.TXT')
    out.seek(s*512); out.write(open(f,'rb').read())
out.close()
s2=src.replace(rep,"parts=[(63,40*MB,7,0),(63+40*MB,40*MB,0x83,0),(63+80*MB,80*MB,0xc,32)]").replace("tot=63+80*MB","tot=63+160*MB")
exec(s2)
open('r2.img','wb').truncate(tot*512); o=open('r2.img','r+b'); o.write(m); o.close()
run('python3','-I',os.path.join(TOOLS,'mkhpfs.py'),'r2.img','--sectors',str(20*MB),'--offset','63','--add','hq')
o=open('r2.img','r+b')
f='p.img'; os.remove(f); open(f,'wb').truncate(20*MB*512); run('mke2fs','-F','-q','-t','ext2','-b','1024','-O','^resize_inode','-d','w2',f,stderr=subprocess.DEVNULL)
o.seek(parts[1][0]*512); o.write(open(f,'rb').read())
f=mkp(36*MB,parts[2][0],32); fill(f,['w2']); o.seek(parts[2][0]*512); o.write(open(f,'rb').read()); o.close()
