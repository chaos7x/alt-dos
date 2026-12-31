#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Kleine TrueType-Testschrift "RTZus" fuer R_PR2 (docs/WIN16-TEST.md):
zusammengesetzte Zeichen mit Massstab, Streckung, Drehung und Spiegelung.
Eigene Umrisse, keine Befehle (ungehintet).  mkttf.py AUSGABE.TTF"""
import struct, sys

UPEM = 1024
P = lambda f, *a: struct.pack('>' + f, *a)


def einfach(konturen):
    """[[(x, y, auf der Kurve)...]...] -> glyf-Eintrag"""
    pts = [p for k in konturen for p in k]
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    b = P('hhhhh', len(konturen), min(xs), min(ys), max(xs), max(ys))
    n = -1
    for k in konturen:
        n += len(k)
        b += P('H', n)
    b += P('H', 0) + bytes(p[2] for p in pts)
    for v in (xs, ys):
        alt = 0
        for x in v:
            b += P('h', x - alt)
            alt = x
    return b, (min(xs), min(ys), max(xs), max(ys))


def f214(v):
    return int(round(v * 16384))


def zus(teile, box):
    """[(Glyphe, dx, dy, Matrix)] mit Matrix (), (s), (x, y) oder (xx, yx, xy, yy)"""
    b = P('hhhhh', -1, *box)
    for i, (g, dx, dy, m) in enumerate(teile):
        fl = 3 | {0: 0, 1: 8, 2: 0x40, 4: 0x80}[len(m)] | (0x20 if i + 1 < len(teile) else 0)
        b += P('HHhh', fl, g, dx, dy) + b''.join(P('h', f214(v)) for v in m)
    return b, box


# ein F mit runder Nase: unsymmetrisch, damit Drehen und Spiegeln auffallen
form = einfach([[(0, 0, 1), (0, 700, 1), (500, 700, 1), (600, 640, 0), (500, 580, 1), (140, 580, 1),
                 (140, 400, 1), (400, 400, 1), (400, 280, 1), (140, 280, 1), (140, 0, 1)]])
gl = [einfach([[(50, 0, 1), (50, 600, 1), (450, 600, 1), (450, 0, 1)]]), (b'', (0, 0, 0, 0)), form,
      zus([(2, 0, 0, (0.5,))], (0, 0, 275, 350)),                       # B halb
      zus([(2, 0, 0, ()), (2, 550, 350, (0.5,))], (0, 0, 825, 700)),    # C ganz + halb
      zus([(2, 0, 0, (1.5, 0.5))], (0, 0, 825, 350)),                   # D gestreckt
      zus([(2, 700, 0, (0.0, 1.0, -1.0, 0.0))], (0, 0, 700, 550)),      # E gedreht
      zus([(2, 550, 0, (-1.0, 1.0))], (0, 0, 550, 700)),                # F gespiegelt
      zus([(3, 0, 0, (0.5,)), (3, 300, 0, ())], (0, 0, 575, 350))]      # G verschachtelt
N = len(gl)
glyf, loca = b'', [0]
for b, _ in gl:
    glyf += b + b'\0' * (-len(b) % 4)
    loca.append(len(glyf))
adv = 900
box = (0, 0, 825, 700)
fam = 'RTZus'
namen = [(1, fam), (2, 'Regular'), (3, fam + ' 1'), (4, fam), (5, 'Version 1.0'), (6, fam)]
ns, nr = b'', b''
for pl, en, la in ((1, 0, 0), (3, 1, 0x409)):
    for i, t in namen:
        d = t.encode('latin-1' if pl == 1 else 'utf-16-be')
        nr += P('HHHHHH', pl, en, la, i, len(d), len(ns))
        ns += d
# cmap: A.. -> 2.., Leerzeichen -> 1
seg = [(32, 32, 1), (65, 65 + N - 3, 2), (0xFFFF, 0xFFFF, 0)]
n = len(seg)
c4 = (P('HHHH', n * 2, 4, 1, n * 2 - 4) + b''.join(P('H', s[1]) for s in seg) + P('H', 0) +
      b''.join(P('H', s[0]) for s in seg) + b''.join(P('H', (s[2] - s[0]) & 0xFFFF) for s in seg) + P('H', 0) * n)
c4 = P('HHH', 4, len(c4) + 6, 0) + c4
c0 = P('HHH', 0, 262, 0) + bytes(1 if i == 32 else i - 63 if 65 <= i < 65 + N - 2 else 0 for i in range(256))
tab = {
    b'cmap': P('HH', 0, 2) + P('HHI', 1, 0, 20) + P('HHI', 3, 1, 20 + len(c0)) + c0 + c4,
    b'cvt ': P('hh', 0, 0),
    b'fpgm': bytes([0xB0, 0, 0x21]),            # PUSHB 0, POP
    b'glyf': glyf,
    b'head': P('IIIIHHqqhhhhHHhhh', 0x10000, 0x10000, 0, 0x5F0F3CF5, 0, UPEM, 0, 0, *box, 0, 8, 2, 1, 0),
    b'hhea': P('IhhhHhhhhhhhhhhhH', 0x10000, 800, -200, 0, adv, 0, 0, 825, 1, 0, 0, 0, 0, 0, 0, 0, N),
    b'hmtx': b''.join(P('Hh', adv, b[0]) for _, b in gl),
    b'loca': b''.join(P('I', o) for o in loca),
    b'maxp': P('IHHHHHHHHHHHHHH', 0x10000, N, 11, 1, 33, 3, 2, 4, 4, 4, 4, 64, 64, 2, 2),
    b'name': P('HHH', 0, len(namen) * 2, 6 + len(nr)) + nr + ns,
    b'prep': bytes([0xB0, 0, 0x21]),
    b'post': P('IIhhIIIII', 0x30000, 0, -100, 50, 0, 0, 0, 0, 0),
    b'OS/2': P('HhHHHhhhhhhhhhhh10sIIII4sHHHhhhHH', 0, adv, 400, 5, 0, 600, 600, 0, 100, 600, 600, 0, 300, 50, 250, 0,
               bytes([2, 11, 5, 3, 2, 2, 2, 2, 2, 4]), 1, 0, 0, 0, b'ATDS', 0x40, 32, 65 + N - 3, 800, -200, 0, 800, 200),
}


def summe(b):
    b += b'\0' * (-len(b) % 4)
    return sum(struct.unpack('>%dI' % (len(b) // 4), b)) & 0xFFFFFFFF


def datei():
    k = len(tab)
    s = 1
    while s * 2 <= k:
        s *= 2
    e = P('IHHHH', 0x10000, k, s * 16, s.bit_length() - 1, k * 16 - s * 16)
    o, d = 12 + 16 * k, b''
    for t in sorted(tab):
        b = tab[t]
        e += t + P('III', summe(b), o + len(d), len(b))
        d += b + b'\0' * (-len(b) % 4)
    return e + d


h = tab[b'head']
tab[b'head'] = h[:8] + P('I', (0xB1B0AFBA - summe(datei())) & 0xFFFFFFFF) + h[12:]
f = datei()
# die Pruefsumme von head selbst zaehlt ohne checkSumAdjustment
i = f.index(b'head') + 4
f = f[:i] + P('I', summe(h)) + f[i + 4:]
open(sys.argv[1], 'wb').write(f)
