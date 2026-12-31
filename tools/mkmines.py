#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
mkmines.py - Bilder fuer Minesweeper (apps/task_winmine.c)

Aufruf: mkmines.py osfree/winmine/rc Zieldatei.h

Liest mines.bmp, faces.bmp und leds.bmp (WineMine, LGPL-2.1+) und schreibt sie
als Felder mit 4 Bit je Punkt in den 16 Farben von VGA, Reihenfolge wie im DIB
(unterste Zeile zuerst, linker Punkt im oberen Halbbyte). Die Ziffern sind auf
16 Punkte Zeilenlaenge aufgefuellt. Nur Standardbibliothek.
"""
import struct
import sys

PAL = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128), (128, 0, 128),
       (0, 128, 128), (192, 192, 192), (128, 128, 128), (255, 0, 0), (0, 255, 0), (255, 255, 0),
       (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255)]


def bmp(name):
    """-> Zeilen von oben, je Punkt die VGA-Farbe"""
    d = open(name, "rb").read()
    off, = struct.unpack_from("<I", d, 10)
    hs, w, h, _, bits, comp = struct.unpack_from("<IiiHHI", d, 14)
    if d[:2] != b"BM" or bits != 4 or comp or h < 0:
        sys.exit("%s: nur 4 Bit je Punkt, ungepackt" % name)
    vga = []
    for i in range((off - 14 - hs) // 4):
        b, g, r = d[14 + hs + 4 * i:17 + hs + 4 * i]
        vga.append(min(range(16), key=lambda k: sum((x - y) ** 2 for x, y in zip(PAL[k], (r, g, b)))))
    step = (w * 4 + 31) // 32 * 4
    rows = []
    for y in range(h):
        z = d[off + (h - 1 - y) * step:]
        rows.append([vga[z[x // 2] >> (0 if x & 1 else 4) & 15] for x in range(w)])
    return rows


def field(out, name, rows, w, h, n, step):
    out.append("static const unsigned char %s[%d][%d] = {" % (name, n, step * h))
    for i in range(n):
        b = []
        for y in range(h - 1, -1, -1):
            z = rows[i * h + y][:w] + [0] * (step * 2 - w)
            b += [z[x] << 4 | z[x + 1] for x in range(0, step * 2, 2)]
        out.append("  { " + ",".join(map(str, b)) + " },")
    out.append("};")


def main():
    src, dst = sys.argv[1:3]
    out = ["/* erzeugt von tools/mkmines.py - nicht von Hand aendern */"]
    field(out, "tiles", bmp(src + "/mines.bmp"), 16, 16, 16, 8)
    field(out, "faces", bmp(src + "/faces.bmp"), 24, 24, 5, 12)
    field(out, "leds", bmp(src + "/leds.bmp"), 12, 23, 11, 8)
    open(dst, "w").write("\n".join(out) + "\n")


if __name__ == '__main__':
    main()
