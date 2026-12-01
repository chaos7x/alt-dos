#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
mkicons.py - Symbole der eigenen GUI-Programme (32x32, 16 Farben, .ICO)

Eigene Zeichnungen aus einfachen Formen (keine fremden Bilder): je Symbol
eine Funktion, die in ein 32x32-Feld mit Farbnummern malt; -1 heisst
durchsichtig. Aufruf: mkicons.py Zielverzeichnis
"""
import os
import struct
import sys

# Standardpalette wie die VGA-Farben 0-15
PAL = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128),
       (128, 0, 128), (0, 128, 128), (192, 192, 192), (128, 128, 128),
       (255, 0, 0), (0, 255, 0), (255, 255, 0), (0, 0, 255), (255, 0, 255),
       (0, 255, 255), (255, 255, 255)]
BLK, DRED, DGRN, DYEL, DBLU, DMAG, DCYN, LGRY, DGRY, RED, GRN, YEL, BLU, MAG, CYN, WHT = range(16)
T = -1


class Pic:
    def __init__(self):
        self.p = [[T] * 32 for _ in range(32)]

    def px(self, x, y, c):
        if 0 <= x < 32 and 0 <= y < 32:
            self.p[y][x] = c

    def rect(self, x0, y0, x1, y1, fill, edge=None):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                e = x in (x0, x1) or y in (y0, y1)
                self.px(x, y, edge if (e and edge is not None) else fill)

    def hline(self, x0, x1, y, c):
        for x in range(x0, x1 + 1):
            self.px(x, y, c)

    def vline(self, x, y0, y1, c):
        for y in range(y0, y1 + 1):
            self.px(x, y, c)

    def circle(self, cx, cy, r, fill, edge):
        for y in range(32):
            for x in range(32):
                d = (x - cx) ** 2 + (y - cy) ** 2
                if d <= r * r:
                    self.px(x, y, edge if d > (r - 1.2) ** 2 else fill)

    def line(self, x0, y0, x1, y1, c):
        n = max(abs(x1 - x0), abs(y1 - y0), 1)
        for i in range(n + 1):
            self.px(round(x0 + (x1 - x0) * i / n), round(y0 + (y1 - y0) * i / n), c)


def window(p, x0, y0, x1, y1, title=DBLU):
    """Fensterchen: Rahmen, Titelleiste, weisse Flaeche"""
    p.rect(x0, y0, x1, y1, WHT, BLK)
    p.rect(x0 + 1, y0 + 1, x1 - 1, y0 + 4, title)
    p.hline(x0 + 1, x1 - 1, y0 + 5, BLK)


def i_programme():
    p = Pic()
    window(p, 1, 3, 30, 28)
    for i, c in enumerate((RED, GRN, BLU, YEL, MAG, CYN)):
        x = 4 + (i % 3) * 9
        y = 11 + (i // 3) * 8
        p.rect(x, y, x + 5, y + 5, c, BLK)
    return p


def i_gruppe():
    p = Pic()
    window(p, 2, 4, 29, 27, DCYN)
    for i in range(4):
        x = 5 + (i % 2) * 12
        y = 12 + (i // 2) * 7
        p.rect(x, y, x + 4, y + 4, LGRY, BLK)
        p.hline(x + 6, x + 9, y + 2, DGRY)
    return p


def i_dateien():
    p = Pic()
    # Ordner
    p.rect(2, 8, 13, 11, YEL, BLK)
    p.rect(2, 11, 29, 27, YEL, BLK)
    p.hline(3, 28, 12, WHT)
    p.rect(4, 15, 27, 25, DYEL)
    # Blatt, das herausschaut
    p.rect(17, 4, 27, 13, WHT, BLK)
    for y in (6, 8, 10):
        p.hline(19, 25, y, DGRY)
    return p


def i_notizen():
    p = Pic()
    p.rect(6, 2, 25, 29, WHT, BLK)
    p.rect(6, 2, 25, 5, YEL, BLK)
    for y in range(9, 28, 3):
        p.hline(8, 23, y, DBLU)
    # Stift
    p.line(20, 26, 29, 17, DRED)
    p.line(21, 27, 30, 18, RED)
    p.px(19, 28, BLK)
    return p


def i_uhr():
    p = Pic()
    p.circle(15.5, 15.5, 14, WHT, BLK)
    for (x, y) in ((15, 3), (16, 3), (15, 28), (16, 28), (3, 15), (3, 16), (28, 15), (28, 16)):
        p.px(x, y, BLK)
    p.line(16, 16, 16, 7, DBLU)
    p.line(15, 16, 15, 7, DBLU)
    p.line(16, 16, 23, 20, DRED)
    p.px(16, 16, BLK)
    return p


def i_rechner():
    p = Pic()
    p.rect(5, 1, 26, 30, LGRY, BLK)
    p.rect(8, 4, 23, 9, DGRN, BLK)
    p.hline(15, 21, 6, GRN)
    for r in range(4):
        for c in range(4):
            x = 8 + c * 4
            y = 12 + r * 4
            col = RED if (c == 3) else WHT
            p.rect(x, y, x + 2, y + 2, col, DGRY)
    return p


def i_sysinfo():
    p = Pic()
    # Bildschirm
    p.rect(3, 3, 28, 22, LGRY, BLK)
    p.rect(6, 6, 25, 19, DBLU, BLK)
    p.rect(14, 23, 17, 25, LGRY, BLK)
    p.rect(9, 26, 22, 28, LGRY, BLK)
    # "i"
    p.rect(15, 8, 16, 9, WHT)
    p.rect(15, 11, 16, 17, WHT)
    p.hline(14, 17, 17, WHT)
    return p


def i_fenster():
    p = Pic()
    window(p, 1, 2, 20, 18, DGRY)
    window(p, 8, 8, 30, 29)
    for y in (17, 20, 23):
        p.hline(11, 27, y, DGRY)
    return p


def i_dos():
    p = Pic()
    window(p, 1, 3, 30, 28, DGRY)
    p.rect(2, 9, 29, 27, BLK)
    for (x, y) in ((4, 12), (5, 13), (6, 14), (5, 15), (4, 16)):
        p.px(x, y, LGRY)
    p.hline(8, 12, 16, LGRY)
    return p


def i_programm():
    """Vorgabe fuer Programme ohne eigenes Symbol"""
    p = Pic()
    window(p, 3, 5, 28, 26)
    p.rect(7, 13, 24, 22, LGRY, DGRY)
    return p


ICONS = {
    'PROGRAMM': i_programme, 'GRUPPE': i_gruppe, 'DATEIEN': i_dateien,
    'NOTIZEN': i_notizen, 'UHR': i_uhr, 'RECHNER': i_rechner,
    'SYSINFO': i_sysinfo, 'FENSTER': i_fenster, 'DOS': i_dos,
    'STANDARD': i_programm,
}


def ico(p):
    xor = bytearray()
    andm = bytearray()
    for y in range(31, -1, -1):             # unten zuerst
        row = p.p[y]
        for x in range(0, 32, 2):
            a = row[x] if row[x] >= 0 else 0
            b = row[x + 1] if row[x + 1] >= 0 else 0
            xor.append(a << 4 | b)
        bits = 0
        for x in range(32):
            if row[x] < 0:
                bits |= 1 << (31 - x)
        andm += struct.pack('>I', bits)
    bmi = struct.pack('<IiiHHIIiiII', 40, 32, 64, 1, 4, 0, len(xor) + len(andm), 0, 0, 16, 0)
    pal = b''.join(struct.pack('BBBB', b, g, r, 0) for (r, g, b) in PAL)
    data = bmi + pal + bytes(xor) + bytes(andm)
    hdr = struct.pack('<HHH', 0, 1, 1)
    ent = struct.pack('<BBBBHHII', 32, 32, 16, 0, 1, 4, len(data), 22)
    return hdr + ent + data


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    for name, f in ICONS.items():
        open(os.path.join(out, name + '.ICO'), 'wb').write(ico(f()))


if __name__ == '__main__':
    main()
