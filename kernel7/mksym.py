#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""mksym.py ZIEL.c fenster|text NAME...: Abschnitt .atdos eines Programms

Angaben fuer den Programm-Manager und Symbole aus tools/mkicons.py (struct
dsp_about, prog/dsp.h). NAME.ico: Datei mit 32 x 32 Punkten zu 8 Bit."""
import os
import struct
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../tools'))
import mkicons

VGA = [(r * v, g * v, b * v) for v in (128, 255) for b in (0, 1) for g in (0, 1) for r in (0, 1)]
VGA[7], VGA[8] = (192, 192, 192), (128, 128, 128)


def ico(name):
    """-> 32 Zeilen, Farbe 0-15 oder -1"""
    d = open(name, 'rb').read()
    for i in range(struct.unpack_from('<H', d, 4)[0]):
        w, _, _, _, _, bits, _, at = struct.unpack_from('<BBBBHHII', d, 6 + 16 * i)
        if (w, bits) == (32, 8):
            break
    pal, px, mask = at + 40, at + 40 + 1024, at + 40 + 1024 + 1024

    def nah(i):
        b, g, r = d[pal + 4 * i:pal + 4 * i + 3]
        return min(range(16), key=lambda k: sum((x - y) ** 2 for x, y in zip(VGA[k], (r, g, b))))
    return [[-1 if d[mask + (31 - y) * 4 + x // 8] >> (7 - x % 8) & 1 else nah(d[px + (31 - y) * 32 + x])
             for x in range(32)] for y in range(32)]


ziel, art, *namen = sys.argv[1:]
with open(ziel, 'w') as g:
    g.write('#include "display.h"\n'
            f'const struct {{ char magic[4]; uint32_t flags; struct symbol sym[{len(namen)}]; }}\n'
            'dsp_about __attribute__((section(".atdos"), used)) =\n'
            f'{{ {{ \'A\', \'T\', \'S\', \'1\' }}, {int(art == "fenster")}, {{\n')
    for n in namen:
        p = ico(n) if n.endswith('.ico') else mkicons.ICONS[n]().p
        maske = [sum((p[y][x + i] < 0) << 7 - i for i in range(8))
                 for y in range(32) for x in range(0, 32, 8)]
        punkte = [max(p[y][x], 0) << 4 | max(p[y][x + 1], 0)
                  for y in range(32) for x in range(0, 32, 2)]
        g.write(f'{{ {{ {", ".join(map(str, maske))} }}, {{ {", ".join(map(str, punkte))} }} }},\n')
    g.write('} };\n')
