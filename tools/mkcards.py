#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
mkcards.py - Spielkarten fuer Solitaer (apps/task_sol.c), eigene Zeichnungen

Aufruf: mkcards.py Zieldatei.h [Vorschau.ppm]

Schreibt cards.h: Farbzeichen gross und klein, Kartenwerte (1 Bit je Punkt,
ein Wort je Zeile, Bit 15 links), die obere Haelfte von Bube, Dame und Koenig
und die Kachel je Rueckseite (4 Bit je Punkt, linker Punkt oben). Farben wie
tools/mkicons.py: die 16 Farben von VGA. Nur Standardbibliothek.
"""
import sys

BLK, DRED, DGRN, DYEL, DBLU, DMAG, DCYN, LGRY = range(8)
DGRY, RED, GRN, YEL, BLU, MAG, CYN, WHT = range(8, 16)
PAL = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128), (128, 0, 128),
       (0, 128, 128), (192, 192, 192), (128, 128, 128), (255, 0, 0), (0, 255, 0), (255, 255, 0),
       (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255)]


# ---- Farbzeichen: Umriss als Formel, Punkt gesetzt bei halber Deckung -------
def heart(x, y):
    """x, y in -1..1, y nach unten: zwei Kreise, darunter die Spitze"""
    x = abs(x)
    if (x - .48) ** 2 + ((y + .48) * .98) ** 2 <= .27:
        return True
    return y > -.45 and x <= (1 - y) * .70 and x + max(0, y + .2) * .72 <= .96


def diamond(x, y):
    a = abs(x) * 1.18
    return a + abs(y) + 0.28 * a * abs(y) <= 1.0


def spade(x, y):
    if y > .3 and abs(x) < .07 + max(0, y - .5) * .75:
        return True
    return heart(x, (.72 - y) / .86 - 1)


def club(x, y):
    if y > 0.2 and abs(x) < 0.08 + max(0, y - 0.35) * 0.55:
        return True
    r = 0.225
    for cx, cy in ((0, -0.5), (-0.5, 0.18), (0.5, 0.18)):
        if (x - cx) ** 2 + (y - cy) ** 2 <= r:
            return True
    return abs(x) < 0.3 and abs(y + 0.02) < 0.25


def bits(f, w, h):
    rows, n = [], 6
    for y in range(h):
        v = 0
        for x in range(w):
            s = 0
            for j in range(n):
                for i in range(n):
                    s += bool(f((x + (i + .5) / n) * 2 / w - 1, (y + (j + .5) / n) * 2 / h - 1))
            if s * 2 >= n * n:
                v |= 0x8000 >> x
        rows.append(v)
    return rows


SUITS = (club, diamond, heart, spade)           # 0 Kreuz, 1 Karo, 2 Herz, 3 Pik

RANKS = {
    'A': "...##.... ...##.... ..####... ..#.##... ..#.##... .##..##.. .######.. .#...##.. ##...###. ###..###.",
    '2': "..####... .##..##.. .##..##.. .....##.. ....##... ...##.... ..##..... .##...#.. .######.. .######..",
    '3': ".######.. .#...##.. ....##... ...##.... ..####... .....##.. .....##.. ##...##.. ##..##... .####....",
    '4': ".....##.. ....###.. ...####.. ..##.##.. .##..##.. ##...##.. ########. .....##.. .....##.. ....####.",
    '5': ".######.. .##...... .##...... .#####... .##..##.. .....##.. .....##.. ##...##.. ##..##... .####....",
    '6': "..####... .##..##.. ##....... ##....... ##.###... ###..##.. ##...##.. ##...##.. .##..##.. ..####...",
    '7': "#######.. #######.. #....##.. ....##... ....##... ...##.... ...##.... ..##..... ..##..... ..##.....",
    '8': "..####... .##..##.. .##..##.. .##..##.. ..####... .##..##.. ##....##. ##....##. .##..##.. ..####...",
    '9': "..####... .##..##.. ##...##.. ##...##.. .##..###. ..###.##. .....##.. .....##.. .##..##.. ..####...",
    '0': "#...###.. #..##.##. #..##.##. #..##.##. #..##.##. #..##.##. #..##.##. #..##.##. #..##.##. #...###..",
    'B': "######... .##..##.. .##..##.. .##..##.. .#####... .##..##.. .##...##. .##...##. .##..##.. ######...",
    'D': "#####.... .##.##... .##..##.. .##..##.. .##..##.. .##..##.. .##..##.. .##..##.. .##.##... #####....",
    'K': "###..###. .##..##.. .##.##... .####.... .###..... .####.... .##.##... .##.##... .##..##.. ###..###.",
    'J': "...#####. .....##.. .....##.. .....##.. .....##.. .....##.. ##...##.. ##...##.. .##.##... ..###....",
    'Q': "..####... .##..##.. ##....##. ##....##. ##....##. ##....##. ##.##.##. .##.###.. ..####... .....###.",
}


def glyph(s):
    return [sum(0x8000 >> i for i, c in enumerate(r) if c == '#') for r in s.split()]


# ---- Bube, Dame, Koenig -------------------------------------------------------
FW, FH = 46, 37                                 # obere Haelfte des Bildes


class Pic:
    def __init__(self, w, h, c=WHT):
        self.w, self.h = w, h
        self.p = [[c] * w for _ in range(h)]

    def px(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.p[y][x] = c

    def poly(self, pts, fill, edge=BLK):
        """Vieleck: Flaeche zeilenweise, dann der Rand"""
        for y in range(self.h):
            xs = []
            for (x0, y0), (x1, y1) in zip(pts, pts[1:] + pts[:1]):
                if (y0 <= y < y1) or (y1 <= y < y0):
                    xs.append(x0 + (y - y0) * (x1 - x0) / (y1 - y0))
            xs.sort()
            for a, b in zip(xs[::2], xs[1::2]):
                for x in range(int(a + .5), int(b + .5) + 1):
                    self.px(x, y, fill)
        if edge is not None:
            for a, b in zip(pts, pts[1:] + pts[:1]):
                self.line(*a, *b, edge)

    def line(self, x0, y0, x1, y1, c):
        n = max(abs(x1 - x0), abs(y1 - y0), 1)
        for i in range(n + 1):
            self.px(round(x0 + (x1 - x0) * i / n), round(y0 + (y1 - y0) * i / n), c)

    def oval(self, cx, cy, rx, ry, fill, edge=BLK):
        for y in range(self.h):
            for x in range(self.w):
                d = ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2
                if d <= 1:
                    self.px(x, y, fill)
        if edge is not None:
            for y in range(self.h):
                for x in range(self.w):
                    d = ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2
                    if d <= 1 and any(((x + a - cx) / rx) ** 2 + ((y + b - cy) / ry) ** 2 > 1
                                      for a, b in ((1, 0), (-1, 0), (0, 1), (0, -1))):
                        self.px(x, y, edge)


def face(p, cx, cy):
    p.oval(cx, cy, 6.4, 7.6, WHT)
    for d in (-3, 3):                           # Augen, Brauen
        p.line(cx + d - 1, cy - 1, cx + d + 1, cy - 1, BLK)
        p.px(cx + d, cy, BLU)
        p.line(cx + d - 1, cy - 3, cx + d + 1, cy - 3, DGRY)
    p.line(cx, cy, cx, cy + 2, DGRY)            # Nase, Mund
    p.px(cx + 1, cy + 2, DGRY)
    p.line(cx - 1, cy + 4, cx + 1, cy + 4, RED)


def robe(p, a, b, deco):
    """Schultern und Gewand mit Mittelbahn, unten bis an die Mitte"""
    p.poly([(4, 36), (6, 27), (15, 22), (30, 22), (39, 27), (41, 36)], a)
    p.poly([(17, 22), (28, 22), (32, 36), (13, 36)], b)
    for y in range(24, 37, 4):                  # Knoepfe
        p.poly([(22, y), (24, y), (24, y + 1), (22, y + 1)], deco, None)
    for x, y in ((9, 29), (12, 33), (8, 34), (36, 29), (33, 33), (37, 34)):
        for dx, dy in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1)):
            p.px(x + dx, y + dy, deco)


def jack():
    p = Pic(FW, FH)
    robe(p, BLU, YEL, RED)
    p.poly([(14, 10), (13, 22), (17, 24), (28, 24), (32, 22), (31, 10)], DYEL)   # Haar
    face(p, 22, 15)
    p.poly([(12, 9), (13, 4), (22, 2), (33, 5), (32, 9), (22, 7)], RED)          # Barett
    p.line(13, 8, 31, 8, YEL)
    p.poly([(31, 5), (36, 1), (41, 2), (38, 5), (33, 8)], WHT)                   # Feder
    p.line(33, 6, 39, 2, DGRY)
    p.line(6, 4, 6, 36, BLK)                                                    # Hellebarde
    p.line(7, 4, 7, 36, DYEL)
    p.line(8, 4, 8, 36, BLK)
    p.poly([(7, 0), (10, 4), (7, 8), (4, 4)], LGRY)
    p.poly([(9, 8), (13, 6), (13, 14), (9, 12)], LGRY)
    p.poly([(5, 24), (10, 24), (10, 28), (5, 28)], WHT)                          # Hand
    return p


def queen():
    p = Pic(FW, FH)
    robe(p, RED, BLU, YEL)
    p.poly([(14, 9), (11, 20), (12, 27), (17, 24), (28, 24), (33, 27), (34, 20), (31, 9)], YEL)
    face(p, 22, 15)
    p.poly([(13, 8), (12, 1), (17, 4), (22, 0), (28, 4), (33, 1), (32, 8), (22, 6)], YEL)
    for x, y in ((12, 1), (22, 0), (33, 1)):
        p.oval(x, y + 1, 1.6, 1.6, RED, None)
    p.line(14, 7, 31, 7, BLK)
    p.line(17, 24, 22, 27, YEL)                                                 # Kette
    p.line(28, 24, 23, 27, YEL)
    p.oval(23, 28, 1.8, 1.8, GRN)
    p.line(38, 12, 37, 30, DGRN)                                                # Blume
    p.line(39, 12, 38, 30, DGRN)
    p.poly([(38, 20), (42, 17), (41, 21)], GRN, DGRN)
    for dx, dy in ((0, -3), (3, 0), (0, 3), (-3, 0)):
        p.oval(39 + dx, 8 + dy, 2.6, 2.6, MAG)
    p.oval(39, 8, 1.8, 1.8, YEL)
    p.poly([(35, 25), (40, 25), (40, 29), (35, 29)], WHT)
    return p


def king():
    p = Pic(FW, FH)
    robe(p, DRED, GRN, YEL)
    p.poly([(5, 27), (15, 21), (30, 21), (40, 27), (36, 31), (28, 25), (17, 25), (9, 31)], WHT)
    for x, y in ((10, 27), (14, 25), (19, 23), (26, 23), (31, 25), (35, 27)):   # Hermelin
        p.line(x, y, x, y + 1, BLK)
    p.poly([(14, 9), (13, 20), (17, 23), (28, 23), (32, 20), (31, 9)], LGRY)
    face(p, 22, 14)
    p.poly([(16, 17), (19, 16), (25, 16), (29, 17), (28, 24), (22, 28), (17, 24)], LGRY)   # Bart
    p.line(20, 18, 24, 18, RED)
    for x in (19, 22, 25):
        p.line(x, 21, x, 24, DGRY)
    p.poly([(13, 8), (11, 1), (16, 4), (19, 0), (22, 4), (26, 0), (29, 4), (34, 1), (32, 8)], YEL)
    p.line(14, 6, 31, 6, RED)
    for x in (16, 22, 28):
        p.px(x, 6, BLU)
    p.line(6, 5, 6, 36, BLK)                                                    # Schwert
    p.line(7, 2, 7, 26, WHT)
    p.line(8, 5, 8, 36, BLK)
    p.line(7, 1, 7, 3, BLK)
    p.line(7, 27, 7, 36, DYEL)
    p.poly([(2, 24), (12, 24), (12, 26), (2, 26)], YEL)
    p.poly([(5, 28), (10, 28), (10, 32), (5, 32)], WHT)
    return p


# ---- Rueckseiten: Kacheln 16x16 ---------------------------------------------------
def backs():
    out = []
    p = Pic(16, 16, DBLU)                       # Rauten
    for i in range(16):
        for j in range(16):
            a = (i + j) % 8
            b = (i - j) % 8
            if a == 0 or b == 0:
                p.px(i, j, WHT)
            elif a == 4 and b == 4:
                p.px(i, j, CYN)
    out.append(p)
    p = Pic(16, 16, DRED)                       # Geflecht
    for i in range(16):
        for j in range(16):
            if (i // 4 + j // 4) & 1:
                p.px(i, j, WHT if i % 4 == 1 or i % 4 == 2 else RED)
            else:
                p.px(i, j, WHT if j % 4 == 1 or j % 4 == 2 else RED)
    out.append(p)
    p = Pic(16, 16, DGRN)                       # Blaetter
    for x, y in ((0, 0), (8, 8)):
        for cx, cy, rx, ry in ((4, 2, 1.7, 2.6), (4, 6, 1.7, 2.6), (2, 4, 2.6, 1.7), (6, 4, 2.6, 1.7)):
            p.oval(x + cx, y + cy, rx, ry, GRN, None)
        p.px(x + 4, y + 4, YEL)
    out.append(p)
    p = Pic(16, 16, BLK)                        # Sternenhimmel
    for x, y, c in ((2, 2, WHT), (11, 1, DGRY), (7, 6, YEL), (14, 9, WHT), (3, 11, CYN), (9, 13, DGRY),
                    (1, 7, DGRY), (12, 5, DBLU), (6, 14, DBLU)):
        p.px(x, y, c)
    for d in (-1, 1):
        p.px(7 + d, 6, DYEL)
        p.px(7, 6 + d, DYEL)
        p.px(2 + d, 2, DGRY)
        p.px(2, 2 + d, DGRY)
    out.append(p)
    p = Pic(16, 16, DMAG)                       # Schuppen
    for x in range(-8, 24, 8):
        for y, o in ((0, 0), (4, 4), (8, 0), (12, 4)):
            for i in range(8):
                h = (0, 1, 2, 2, 2, 2, 1, 0)[i]
                p.px(x + o + i, y + h, MAG)
                p.px(x + o + i, y + h + 1, LGRY if i in (3, 4) else MAG)
    out.append(p)
    p = Pic(16, 16, DYEL)                       # Mauerwerk
    for i in range(16):
        for j in range(16):
            if j % 4 == 3 or (i + (j // 4 % 2) * 4) % 8 == 7:
                p.px(i, j, LGRY)
            elif j % 4 == 0:
                p.px(i, j, RED)
            else:
                p.px(i, j, DRED)
    out.append(p)
    return out


def pack(p):
    o = []
    for r in p.p:
        r = r + [0] * (len(r) & 1)
        o += [r[i] << 4 | r[i + 1] for i in range(0, len(r), 2)]
    return o


def carr(name, typ, dim, vals, fmt):
    s = 'static const %s %s%s = {\n' % (typ, name, dim)
    for i in range(0, len(vals), 12):
        s += '    ' + ', '.join(fmt % v for v in vals[i:i + 12]) + ',\n'
    return s + '};\n'


def main():
    big = [bits(f, 15, 16) for f in SUITS]
    small = [bits(f, 9, 10) for f in SUITS]
    rk = [glyph(RANKS[c]) for c in 'A234567890BDKJQ']
    fig = [jack(), queen(), king()]
    bk = backs()
    o = '/* erzeugt von tools/mkcards.py - nicht aendern */\n'
    o += '/* SPDX-License-Identifier: GPL-2.0-or-later */\n'
    o += '#define FIGW %d\n#define FIGH %d\n#define NBACK %d\n' % (FW, FH, len(bk))
    o += carr('pip_big', 'unsigned short', '[4][16]', sum(big, []), '0x%04X')
    o += carr('pip_small', 'unsigned short', '[4][10]', sum(small, []), '0x%04X')
    o += '/* A 2-9 10 B D K, dann J Q fuer die englische Fassung */\n'
    o += carr('rank_gl', 'unsigned short', '[15][10]', sum(rk, []), '0x%04X')
    o += carr('figure', 'unsigned char', '[3][FIGH][FIGW / 2]', sum((pack(f) for f in fig), []), '0x%02X')
    o += carr('backs', 'unsigned char', '[NBACK][16][8]', sum((pack(b) for b in bk), []), '0x%02X')
    open(sys.argv[1], 'w').write(o)
    if len(sys.argv) > 2:                       # Vorschau, vierfach
        W, H = 170, 130
        im = [[7] * W for _ in range(H)]

        def mono(rows, x, y, c, w=15):
            for j, r in enumerate(rows):
                for i in range(w):
                    if r & (0x8000 >> i):
                        im[y + j][x + i] = c
        for i in range(4):
            mono(big[i], 2 + i * 18, 2, RED if i in (1, 2) else BLK)
            mono(small[i], 80 + i * 12, 4, RED if i in (1, 2) else BLK)
        for i, r in enumerate(rk):
            mono(r, 2 + i * 11, 22, BLK)
        for i, f in enumerate(fig):
            for y in range(FH):
                for x in range(FW):
                    im[36 + y][2 + i * 50 + x] = f.p[y][x]
                    im[36 + 2 * FH - 1 - y][2 + i * 50 + FW - 1 - x] = f.p[y][x]
        for i, b in enumerate(bk):
            for y in range(16):
                for x in range(16):
                    im[112 + y][2 + i * 20 + x] = b.p[y][x]
        Z = 5
        with open(sys.argv[2], 'wb') as f:
            f.write(b'P6 %d %d 255\n' % (W * Z, H * Z))
            for r in im:
                f.write(b''.join(bytes(PAL[c]) * Z for c in r) * Z)


if __name__ == '__main__':
    main()
