# SPDX-License-Identifier: GPL-2.0-or-later
# aufn.py AUFNAHME.wav LIED.mp3... : steckt jedes Lied unversehrt in der
# Aufnahme (QEMU -audiodev wav, gleiche Abtastrate)? Nennt jede Stelle, die
# um mehr als 20 Stufen abweicht (Aussetzer, vertauschte Stuecke).
import subprocess, sys, wave
import numpy as np
w = wave.open(sys.argv[1])
sr = w.getframerate()
a = np.frombuffer(w.readframes(w.getnframes()), '<i2').reshape(-1, 2).astype(float)
at = 0
for f in sys.argv[2:]:
    b = np.frombuffer(subprocess.run(['ffmpeg', '-loglevel', 'error', '-i', f, '-ar', str(sr), '-ac', '2', '-f', 's16le', '-'],
                      capture_output=True).stdout, '<i2').reshape(-1, 2).astype(float)
    s = b[sr:3 * sr, 0]
    x = a[at:at + 5 * sr, 0]            # das naechste Lied faengt gleich an
    n = 1 << (len(x) + len(s)).bit_length()
    c = np.fft.irfft(np.fft.rfft(x, n) * np.conj(np.fft.rfft(s, n)), n)[:len(x) - len(s)]
    o = at + int(c.argmax()) - sr
    if o < 0:                           # vorn abgeschnitten (Film: Ton vor dem Bild)
        b = b[-o:]
        o = 0
    n = min(len(b), len(a) - o)
    d = abs(a[o:o + n] - b[:n]).max(1)
    i = np.nonzero(d > 20)[0]
    print('%s: ab %.2f s, %.2f von %.2f s, groesste Abweichung %d, %d Werte daneben%s' % (
        f.split('/')[-1], o / sr, n / sr, len(b) / sr, d.max(), len(i),
        ', von %.3f bis %.3f s' % (i[0] / sr, i[-1] / sr) if len(i) else ''))
    at = o + n
