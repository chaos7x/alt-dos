#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""mkuifont.py - Schrift der Oberflaeche der 7.x aus fonts/ATSANS*.TTF

  python3 tools/mkuifont.py [ZIEL]      Vorgabe kernel7/display/uifont.c

Rechnet AT Sans normal und fett (12 Punkte hoch, CP437, ohne Graustufen) einmal
in Punkte um. Braucht Pillow, deshalb liegt das Ergebnis im Repository; der Bau
ruft das hier nicht auf."""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
OUT = sys.argv[1] if len(sys.argv) > 1 else HERE + '/kernel7/display/uifont.c'
SIZE, H = 12, 15

wid, bits = [], []
for name in 'ATSANS', 'ATSANSB':
    f = ImageFont.truetype(f'{HERE}/fonts/{name}.TTF', SIZE)
    for c in range(256):
        ch = bytes([c]).decode('cp437') if c >= 32 and c != 127 else ' '
        if c == 0xF9:                           # fehlt der Schrift: dicker Punkt
            ch = '\u2022'
        w = max(1, round(f.getlength(ch)))
        im = Image.new('1', (24, H))
        d = ImageDraw.Draw(im)
        d.fontmode = '1'
        left = min(0, f.getbbox(ch)[0])         # nichts links von der Zelle
        d.text((-left, H - 3), ch, fill=1, font=f, anchor='ls')
        assert w <= 16 or c >= 128, (ch, w)
        wid.append(min(w, 16))
        for y in range(H):
            bits.append(sum(bool(im.getpixel((x, y))) << 15 - x for x in range(16)))

def feld(a, je, fmt):
    return ',\n'.join('    ' + ', '.join(fmt % v for v in a[i:i + je])
                      for i in range(0, len(a), je))

with open(OUT, 'w') as g:
    g.write(f'''/* SPDX-License-Identifier: OFL-1.1
 * AT-DOS 7.x - Schrift der Oberflaeche: AT Sans normal und fett, {SIZE} Punkte, CP437
 *
 * Erzeugt mit tools/mkuifont.py aus fonts/ATSANS.TTF und ATSANSB.TTF (Teilmenge
 * der Liberation Fonts, SIL Open Font License 1.1, fonts/OFL.TXT). Nicht von Hand
 * aendern. Je Zeichen {H} Zeilen, Bit 15 links. */
#include <stdint.h>

const uint8_t ui_width[2][256] = {{ {{
{feld(wid[:256], 16, "%2d")}
}}, {{
{feld(wid[256:], 16, "%2d")}
}} }};
#ifndef UI_WIDTH_ONLY
const uint16_t ui_glyph[2 * 256 * {H}] = {{
{feld(bits, 15, "%d")}
}};
#endif
''')
