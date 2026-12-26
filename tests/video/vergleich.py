#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
vergleich.py - Bilder von VFWTEST D (VFWTEST.RAW, jedes zehnte Bild, DIB)
mit denen von ffmpeg vergleichen (docs/MULTIMEDIA.md Stufe 7).

Aufruf: vergleich.py DATEI.AVI VFWTEST.RAW BIT   (BIT = 16, 24 oder 32)
Zeigt je Bild die groesste und die mittlere Abweichung je Farbanteil.
"""
import struct
import subprocess
import sys

avi, raw, bit = sys.argv[1], open(sys.argv[2], 'rb').read(), int(sys.argv[3])
d = open(avi, 'rb').read()
i = d.index(b'strf', d.index(b'vids')) + 8
w, h = struct.unpack_from('<ii', d, i + 4)
soll = subprocess.run(['ffmpeg', '-v', 'error', '-i', avi, '-vf', 'vflip', '-f', 'rawvideo',
                       '-pix_fmt', 'bgr24', '-'], stdout=subprocess.PIPE, check=True).stdout
st = (w * bit // 8 + 3) & ~3
n, bad = 0, 0
for k in range(0, len(raw) // (st * h)):
    b = raw[k * st * h:(k + 1) * st * h]
    out = bytearray()
    for y in range(h):
        z = b[y * st:y * st + w * bit // 8]
        if bit == 24:
            out += z
        elif bit == 32:
            for x in range(0, len(z), 4):
                out += z[x:x + 3]
        else:
            for x in range(0, len(z), 2):
                v = z[x] | z[x + 1] << 8
                for s in (0, 5, 10):
                    c = v >> s & 31
                    out.append(c << 3 | c >> 2)
    s = soll[k * 10 * w * h * 3:(k * 10 + 1) * w * h * 3]
    df = [abs(p - q) for p, q in zip(out, s)]
    m = max(df)
    print('Bild %3d: groesste %3d, mittlere %.3f' % (k * 10, m, sum(df) / len(df)))
    bad += m > (8 if bit == 16 else 1)
    n += 1
print('%d Bilder, %d abweichend' % (n, bad))
sys.exit(bad != 0 or n == 0)
