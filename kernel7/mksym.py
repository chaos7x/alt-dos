#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""mksym.py ZIEL.c fenster|text NAME...: Abschnitt .atdos eines Programms

Angaben fuer den Programm-Manager und Symbole aus tools/mkicons.py (struct
dsp_about, prog/dsp.h)."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../tools'))
import mkicons

ziel, art, *namen = sys.argv[1:]
with open(ziel, 'w') as g:
    g.write('#include "display.h"\n'
            f'const struct {{ char magic[4]; uint32_t flags; struct symbol sym[{len(namen)}]; }}\n'
            'dsp_about __attribute__((section(".atdos"), used)) =\n'
            f'{{ {{ \'A\', \'T\', \'S\', \'1\' }}, {int(art == "fenster")}, {{\n')
    for n in namen:
        p = mkicons.ICONS[n]().p
        maske = [sum((p[y][x + i] < 0) << 7 - i for i in range(8))
                 for y in range(32) for x in range(0, 32, 8)]
        punkte = [max(p[y][x], 0) << 4 | max(p[y][x + 1], 0)
                  for y in range(32) for x in range(0, 32, 2)]
        g.write(f'{{ {{ {", ".join(map(str, maske))} }}, {{ {", ".join(map(str, punkte))} }} }},\n')
    g.write('} };\n')
