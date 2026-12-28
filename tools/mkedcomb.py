#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""apps/edcomb.h erzeugen: Kammtabelle des Basispunkts von Ed25519 (RFC 8032)
fuer ed_base() in apps/ed25519.c. 16 Punkte sum(b_i * 2^(64 i)) * B als
(y+x, y-x, 2dxy), je 16 Worte Little Endian."""
import os
p = 2**255 - 19
d = -121665 * pow(121666, p - 2, p) % p
def add(P, Q):
    x1, y1 = P; x2, y2 = Q
    k = d * x1 * x2 * y1 * y2 % p
    return ((x1 * y2 + x2 * y1) * pow(1 + k, p - 2, p) % p,
            (y1 * y2 + x1 * x2) * pow(1 - k, p - 2, p) % p)
by = 4 * pow(5, p - 2, p) % p
xx = (by * by - 1) * pow(d * by * by + 1, p - 2, p) % p
bx = pow(xx, (p + 3) // 8, p)
if (bx * bx - xx) % p:
    bx = bx * pow(2, (p - 1) // 4, p) % p
if bx & 1:
    bx = p - bx
zahn = [(bx, by)]
for i in range(3):
    P = zahn[-1]
    for k in range(64):
        P = add(P, P)
    zahn.append(P)
o = ['/* SPDX-License-Identifier: GPL-2.0-or-later */',
     '/* erzeugt von tools/mkedcomb.py - nicht von Hand aendern */',
     'static const u16 ED_CS ed_comb[16][3][16] = {']
for n in range(16):
    P = (0, 1)
    for i in range(4):
        if n >> i & 1:
            P = add(P, zahn[i])
    x, y = P
    o.append('  {')
    for v in ((y + x) % p, (y - x) % p, 2 * d * x * y % p):
        w = ['0x%04X' % (v >> 16 * k & 0xFFFF) for k in range(16)]
        o.append('    { ' + ', '.join(w[:8]) + ',')
        o.append('      ' + ', '.join(w[8:]) + ' },')
    o.append('  },')
o.append('};')
open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'apps', 'edcomb.h'), 'w').write('\n'.join(o) + '\n')
