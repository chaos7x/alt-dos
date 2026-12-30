#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""seek.py AVRUN BLOCK LIED [LAEUFE]: Springen pruefen (docs/CODEC.md).
Dekodiert das Lied ganz, dann ab zufaelligen Stellen und sucht, wo der Ton
wirklich herkommt. Nennt die Abweichung der gemeldeten Stelle in ms."""
import re, subprocess, sys, tempfile, random
import numpy as np
av, blk, song = sys.argv[1:4]
runs = int(sys.argv[4]) if len(sys.argv) > 4 else 12
t = tempfile.mktemp()
def run(*a):
    o = subprocess.run([av, blk, song, t, '0', *map(str, a)], capture_output=True, text=True).stdout
    m = re.search(r'\[(\d+) Hz, (\d+) Werte', o); n = re.search(r'(\d) Kan', o)
    p = re.search(r'Stelle (\d+)', o)
    d = np.fromfile(t, '<i2').astype(float)[::int(n.group(1))]
    return int(m.group(1)), int(m.group(2)), p and int(p.group(1)), d
rate, total, _, ref = run()
print(song.split('/')[-1], 'Laenge', total, 'dekodiert', len(ref), end=': ')
random.seed(1); worst = 0; late = 0
for i in range(runs):
    want = 0 if not i else random.randrange(max(1, total - rate))
    _, _, pos, d = run(want)
    k = d[4000:8000]                       # nach dem Einschwingen
    if len(k) < 4000: continue
    n = len(ref) + len(k)
    c = np.fft.irfft(np.fft.rfft(ref, n) * np.conj(np.fft.rfft(k, n)), n)[:len(ref) - len(k) + 1]
    e = np.convolve(ref ** 2, np.ones(len(k)), 'valid')
    r = np.argmin(e - 2 * c); real = r - 4000
    q = (e[r] - 2 * c[r] + (k ** 2).sum()) / max(1, (k ** 2).sum())
    if q > .01: print('NICHT GEFUNDEN', want, pos, real, round(q, 3), end=' ')
    worst = max(worst, abs(real - pos)); late = max(late, abs(want - pos))
print('gemeldet/wirklich hoechstens %.0f ms, gewuenscht/gemeldet %.0f ms' % (worst * 1000 / rate, late * 1000 / rate))
