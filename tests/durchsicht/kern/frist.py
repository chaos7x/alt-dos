#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# frist.py NAME IMG "CACHE-Zeile" ["SWAPPATH-Zeile"] : wann nach SET >XX
# gehen die verzoegerten Daten an die Platte? Zaehler aus QEMU ("info
# blockstats"), dazu das Verzeichnis der Auslagerungsdatei
import sys,os,re,socket,subprocess,tempfile,time
N,IMG=sys.argv[1:3]; CA=sys.argv[3]; SW=sys.argv[4] if len(sys.argv)>4 else ''
D=tempfile.mkdtemp(prefix='f_'+N+'.',dir=os.getcwd()); hd=D+'/hd.img'; I=hd+'@@32256'
subprocess.run(['cp','--sparse=always',IMG,hd],check=True)
env=dict(os.environ,MTOOLS_SKIP_CHECK='1')
c=subprocess.run(['mcopy','-i',I,'::/CONFIG.SYS','-'],env=env,capture_output=True,check=True).stdout
c=b'\r\n'.join(l for l in c.split(b'\r\n') if not re.match(rb'(?i)(CACHE|SWAPPATH)\b',l)).rstrip(b'\x1a\r\n')
open(D+'/c','wb').write(c+b'\r\n'+CA.encode()+b'\r\n'+SW.encode()+b'\r\n')
subprocess.run(['mcopy','-o','-i',I,D+'/c','::/CONFIG.SYS'],env=env,check=True)
m=D+'/mon'
q=subprocess.Popen(['qemu-system-i386','-m','16','-display','none','-monitor','unix:%s,server,nowait'%m,
    '-drive','file=%s,format=raw,if=ide,cache=unsafe'%hd,'-boot','c'])
time.sleep(1); s=socket.socket(socket.AF_UNIX); s.connect(m); s.settimeout(5)
def mon(x):
    s.sendall((x+'\n').encode()); b=b''
    while not (x.encode() in b and b.endswith(b'(qemu) ')): b+=s.recv(65536)
    return b.decode('latin1')
def wr(): return int(re.search(r'wr_operations=(\d+)',mon('info blockstats')).group(1))
s.recv(4096)
def ruhe(n):
    a=wr(); t=time.time()
    while time.time()-t<n:
        time.sleep(.2); b=wr()
        if b!=a: a=b; t=time.time()
time.sleep(10); ruhe(8)
a=wr()
for k in ['s','e','t','spc','shift-less','x','x','ret']:    # COPY schriebe sofort
    mon('sendkey '+k); time.sleep(.08)
t=time.time()
# sofort gehen nur Verzeichnis und Sauber-Bit (bc_sync) hinaus
time.sleep(.5); a=wr()
while wr()==a and time.time()-t<30: time.sleep(.05)
e=time.time()-t; ruhe(3); q.kill(); q.wait()
r=subprocess.run(['mdir','-a','-b','-i',I,'::/'],env=env,capture_output=True,text=True).stdout.split()
print('%-10s %-18s verzoegerte Daten nach %4.1f s; XX %s; %s: %s'%(N,CA,e,'da' if '::/XX' in map(str.upper,r) else 'FEHLT',
    SW or 'SWAPPATH fehlt',' '.join(x for x in r if '/SW' in x.upper()) or '-'))
