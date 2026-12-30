# SPDX-License-Identifier: GPL-2.0-or-later
# snr.py AUSGABE.raw EINGABE.mp3|SOLL.pcm [KANAELE] : Abstand zur Referenz
# (Gleitkomma-Dekoder von ffmpeg bzw. fertiges PCM), Versatz wird gesucht
import subprocess, sys
import numpy as np
a = np.fromfile(sys.argv[1], '<i2').astype(float)
if sys.argv[2].endswith('.pcm'):
    b = np.fromfile(sys.argv[2], '<i2').astype(float)
else:
    b = np.frombuffer(subprocess.run(['ffmpeg', '-loglevel', 'error', '-flags2', '+skip_manual', '-i', sys.argv[2], '-f', 'f32le', '-'],
                      capture_output=True).stdout, '<f4') * 32768.0
ch = int(sys.argv[3]) if len(sys.argv) > 3 else 2
best = None
for o in [k * 576 * ch for k in range(-4, 5)] + [k * ch for k in (1105, 529, -1105, -529)]:
    x, y = (a[o:], b) if o >= 0 else (a, b[-o:])
    n = min(len(x), len(y))
    if n < 4000:
        continue
    e = x[:n] - np.clip(y[:n], -32768, 32767)
    r = np.sqrt((e ** 2).mean())
    if best is None or r < best[0]:
        best = (r, abs(e).max(), o // ch, n, np.sqrt((y[:n] ** 2).mean()))
r, m, o, n, s = best
print('%-22s RMS-Fehler %8.3f Stufen, groesster %7.1f, Abstand %5.1f dB, Versatz %d, Laenge %d/%d' % (sys.argv[1].split('/')[-1], r, m, 20 * np.log10(s / max(r, 1e-9)), o, len(a), len(b)))
