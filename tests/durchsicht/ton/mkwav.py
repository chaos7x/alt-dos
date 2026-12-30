# SPDX-License-Identifier: GPL-2.0-or-later
# mkwav.py : Testtoene A.WAV bis E.WAV (fuenf Formate, je 2 s) ins aktuelle Verzeichnis
import wave,struct,math,sys
def mk(n,rate,ch,bits,fr,sec=2):
    w=wave.open(n,'wb'); w.setnchannels(ch); w.setsampwidth(bits//8); w.setframerate(rate)
    b=bytearray()
    for i in range(int(rate*sec)):
        for c in range(ch):
            v=math.sin(2*math.pi*fr[c]*i/rate)*0.5
            b+= struct.pack('<h',int(v*32767)) if bits==16 else bytes([int(128+v*127)])
    w.writeframes(bytes(b)); w.close()
mk('A.WAV',11025,1,8,[440]); mk('B.WAV',44100,2,16,[1000,1500]); mk('C.WAV',22050,1,16,[700]); mk('D.WAV',48000,2,16,[600,900]); mk('E.WAV',8000,2,8,[500,800])
