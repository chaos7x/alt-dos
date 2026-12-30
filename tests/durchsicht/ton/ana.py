# SPDX-License-Identifier: GPL-2.0-or-later
# ana.py DATEI.wav : je 0,1 s staerkste Frequenz je Kanal, zusammengefasst
import sys,struct
import numpy as np
d=open(sys.argv[1],'rb').read()
i=d.find(b'fmt '); f,ch,rate,_,_,bits=struct.unpack('<HHIIHH',d[i+8:i+24]); j=d.find(b'data')+8
x=d[j:]; x=x[:len(x)//(ch*bits//8)*(ch*bits//8)]
dt={16:'<i2',8:'u1',32:'<f4' if f==3 or (f==65534 and d[i+32]==3) else '<i4'}[bits]
a=np.frombuffer(x,dt).astype(float).reshape(-1,ch)[:, :2]
if bits==8: a=(a-128)*256
if dt=='<f4': a*=32768
if dt=='<i4': a/=65536
n=rate//10; out=[]; 
for k in range(len(a)//n):
    r=[]
    for c in range(min(ch,2)):
        s=a[k*n:(k+1)*n,c]; s=s-s.mean()
        if np.abs(s).max()<40: r.append((0,0)); continue
        p=np.abs(np.fft.rfft(s*np.hanning(n),8*n)); m=p.argmax(); fq=m*rate/(8*n)
        q=p.copy(); q[max(0,m-40):m+41]=0; r.append((int(round(fq/10)*10), int(np.abs(s).max())))
    out.append(r)
# Luecken: Laeufe von >2 ms Stille innerhalb von Ton
prev=None;cnt=0
def show():
    if prev is not None: print(f"  {cnt/10:4.1f} s  "+"  ".join(f"{v} Hz" for v in prev))
for r in out:
    v=tuple(q[0] for q in r)
    if v!=prev: show(); prev=v; cnt=0
    cnt+=1
show()
m=np.abs(a).max(axis=1)>40; idx=np.flatnonzero(m)
if len(idx):
    g=np.diff(idx); b=np.flatnonzero((g>rate//500)&(g<rate//4))
    print("rate",rate,"ch",ch,"max",int(np.abs(a).max()),"kurze Luecken:",[(float(round(idx[q]/rate,2)),float(round(g[q]*1000/rate,1))) for q in b[:12]])
