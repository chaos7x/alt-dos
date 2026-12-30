# SPDX-License-Identifier: GPL-2.0-or-later
import struct,subprocess,os,sys
sys.argv=['x']; src=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'mkf.py'),encoding='utf-8').read().split("out=open('f.img'")[0]
rep="parts=[(63,20*MB,6,16),(63+20*MB,40*MB,0xc,32),(63+60*MB,20*MB,6,16)]"
exec(src.replace(rep,"parts=[(63,20*MB,6,16),(63+20*MB,40*MB,0xc,32),(63+60*MB,20*MB,6,16),(63+80*MB,20*MB,6,16)]").replace("tot=63+80*MB","tot=63+100*MB"))
out=open('w.img','wb'); out.truncate(tot*512); out.write(m); cfg=''
def inj(ev,s):
    global cfg; cfg+='[inject-error]\nevent = "%s"\nerrno = "5"\nsector = "%d"\nonce = "off"\n\n'%(ev,s)
for i,(s,n,t,bits) in enumerate(parts):
    f=mkp(n,s,bits)
    if i<2:
        mt('mmd','-i',f,'::/GUT','::/GUT/TIEF'); mt('mcopy','-i',f,'a.txt','::/GUT/A.TXT'); mt('mcopy','-i',f,'a.txt','::/GUT/TIEF/B.TXT'); mt('mcopy','-i',f,'a.txt','::/C.TXT')
        v=V(f); inj('read_aio',s+v.coff(v.clus(v.ent('GUT')))//512)
    out.seek(s*512); out.write(open(f,'rb').read())
inj('write_aio',parts[2][0]+32764); inj('write_aio',parts[3][0]+16386)
open('w.cfg','w').write(cfg)
