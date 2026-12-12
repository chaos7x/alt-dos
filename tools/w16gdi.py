#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# AT-DOS - Bilder des Win16-Vergleichstests R_GDI gegenueberstellen
# (docs/WIN16-TEST.md, Stufe 4). R_GDI schreibt je Fall GDI\nnn{m,f}.BMP
# (64x48, 1 bzw. 4 Bit). Aufruf:
#   w16gdi.py SOLLDIR ISTDIR AUSGABE.png [nnn...]
# legt fuer jeden abweichenden Fall (oder die genannten) Soll | Ist |
# Unterschied sechsfach vergroessert untereinander in eine PNG-Datei und
# nennt die Zahl der abweichenden Punkte. Braucht Pillow.
import os
import sys
from PIL import Image, ImageDraw

Z = 6  # Vergroesserung


def load(p):
    try:
        return Image.open(p).convert('RGB')
    except OSError:
        return None


def main():
    if len(sys.argv) < 4:
        print(__doc__ or 'w16gdi.py SOLL IST AUS.png [nnn...]')
        return 2
    soll, ist, out = sys.argv[1:4]
    want = set(sys.argv[4:])
    rows = []
    for n in sorted(os.listdir(soll)):
        if not n.upper().endswith('.BMP'):
            continue
        a = load(os.path.join(soll, n))
        m = [x for x in os.listdir(ist) if x.upper() == n.upper()]
        b = load(os.path.join(ist, m[0])) if m else None
        if want and n[:4].upper() not in want and n[:3] not in want:
            continue
        diff = -1
        if a is not None and b is not None and a.size == b.size:
            pa, pb = a.load(), b.load()
            diff = sum(1 for y in range(a.size[1]) for x in range(a.size[0]) if pa[x, y] != pb[x, y])
        print('%s %s' % (n, 'fehlt' if diff < 0 else '%d Punkte' % diff))
        if diff or want:
            rows.append((n, a, b, diff))
    if not rows:
        return 0
    w, h = 64 * Z, 48 * Z
    img = Image.new('RGB', (3 * w + 4 * 8 + 80, len(rows) * (h + 8) + 8), (90, 90, 90))
    dr = ImageDraw.Draw(img)
    for i, (n, a, b, diff) in enumerate(rows):
        y = 8 + i * (h + 8)
        dr.text((4, y), n, fill=(255, 255, 0))
        for j, im in enumerate((a, b)):
            if im is not None:
                img.paste(im.resize((w, h), Image.NEAREST), (80 + j * (w + 8), y))
        if a is not None and b is not None and a.size == b.size:
            d = Image.new('RGB', a.size, (255, 255, 255))
            pa, pb, pd = a.load(), b.load(), d.load()
            for yy in range(a.size[1]):
                for xx in range(a.size[0]):
                    if pa[xx, yy] != pb[xx, yy]:
                        pd[xx, yy] = (255, 0, 0)
                    elif pa[xx, yy] != (255, 255, 255):
                        pd[xx, yy] = (200, 200, 200)
            img.paste(d.resize((w, h), Image.NEAREST), (80 + 2 * (w + 8), y))
    img.save(out)
    return 0


if __name__ == '__main__':
    sys.exit(main())
