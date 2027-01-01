# SPDX-License-Identifier: GPL-2.0-or-later
# luecke.py DATEI.wav : Aufnahme von gton.asm oder einem Film mit demselben Sinus
# Sinus 430,7 Hz: wann spielt er, wo sind Spruenge (Vorhersage aus 2 Werten davor)
import wave,sys,numpy as np
w=wave.open(sys.argv[1]);r=w.getframerate();d=np.frombuffer(w.readframes(10**9),'<i2').reshape(-1,w.getnchannels())[:,0].astype(float)
n=r//100;e=np.sqrt((d[:len(d)//n*n].reshape(-1,n)**2).mean(1));on=e>60
i=0
while i<len(on):
    j=i
    while j<len(on) and on[j]==on[i]: j+=1
    if on[i]:
        s=d[i*n:j*n];k=max(1,r//4000);f=2*np.cos(2*np.pi*430.664*k/r)
        x=np.convolve(s,np.ones(k)/k,'same');p=np.abs(x[2*k:]-f*x[k:-k]+x[:-2*k]);lim=.25*np.abs(s).max()
        z=np.flatnonzero(p>lim)/r;q=[a for a,b in zip(z,np.r_[-1,z]) if a-b>.005]
        print('%7.2f s bis %7.2f s (%.2f s) Pegel %d, Spruenge %d %s'%(i/100,j/100,(j-i)/100,np.abs(s).max(),len(q),['%.2f'%a for a in q[:8]]))
    i=j
