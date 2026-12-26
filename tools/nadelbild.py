#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Druckdatei eines Nadeldruckers (DOTMATRX.PDR) als Bild ansehen.

    tools/nadelbild.py [--ibm] [--9] [--roh] DATEI.PRN AUSGABE

schreibt je Seite AUSGABE-1.png, ... mit 360 dpi (braucht Pillow und
numpy). Ohne Schalter ESC/P mit 24 Nadeln. --roh setzt je Punkt nur ein
Pixel, sonst so grosse Punkte wie die Nadel. Das Programm versteht nur,
was das Druckmodul benutzt, und bricht bei jedem anderen Byte ab: ein
verrutschter Zaehler im Grafikbefehl faellt so sofort auf. Es prueft auch,
dass der Kopf nicht ueber 8 Zoll und das Blatt nicht ueber sein Ende laeuft
und dass jedes Blatt mit Seitenvorschub endet.
"""
import sys
import numpy as np
from PIL import Image

DPI = 360
CMY = {0: (0, 0, 0), 1: (255, 0, 255), 2: (0, 255, 255), 4: (255, 255, 0)}


def fehler(p, t):
    sys.exit('FEHLER bei Byte %d: %s' % (p, t))


def lesen(d, ibm, n9):
    """-> Seiten (Liste von Farbe -> [(x, y)] in Zoll), Blattlaengen"""
    p, einheit, zeile, laenge = 0, 216.0 if n9 or ibm else 180.0, 1 / 6, 11.0
    x = y = 0.0
    farbe, seiten, seite, druck = 0, [], {}, 0

    def punkte(m, n, breite, stift):
        nonlocal p, x, druck
        a = np.frombuffer(d[p:p + n * m], dtype=np.uint8)
        if len(a) != n * m:
            fehler(p, 'Grafikdaten zu kurz')
        p += n * m
        b = np.unpackbits(a.reshape(n, m), axis=1)
        c, r = np.nonzero(b)
        if len(c):
            seite.setdefault(farbe, []).append(
                np.stack([x + c / breite, y + r / stift], axis=1))
            if y + r.max() / stift > laenge:
                fehler(p, 'gedruckt unter dem Blattende (%.3f Zoll)' % (y + r.max() / stift))
        x += n / breite
        druck += 1
        if x > 8.001:
            fehler(p, 'Zeile %.3f Zoll breit' % x)

    while p < len(d):
        b = d[p]
        p += 1
        if b == 13:
            x = 0.0
        elif b == 12:
            seiten.append((seite, laenge))
            seite, x, y = {}, 0.0, 0.0
        elif b != 27:
            fehler(p - 1, 'Byte %02X ausserhalb eines Befehls' % b)
        else:
            c = chr(d[p])
            p += 1
            if c == '@' and not ibm:
                einheit, zeile, farbe = 216.0 if n9 else 180.0, 1 / 6, 0
            elif c == 'O':
                pass
            elif c == '2' and ibm:
                pass
            elif c == 'A' and ibm:
                zeile = d[p] / 72
                p += 1
            elif c == '3':
                zeile = d[p] / einheit
                p += 1
            elif c == 'C':
                if d[p]:
                    laenge = d[p] * zeile
                else:
                    p += 1
                    laenge = float(d[p])
                p += 1
            elif c == 'J':
                y += d[p] / einheit
                p += 1
            elif c == 'r' and not ibm:
                farbe = d[p]
                if farbe not in CMY:
                    fehler(p, 'Farbe %d' % farbe)
                p += 1
            elif c in 'LZ' and n9:
                n = d[p] + 256 * d[p + 1]
                p += 2
                punkte(1, n, 120 if c == 'L' else 240, 72)
            elif c == '*' and not ibm and not n9:
                m, n = d[p], d[p + 1] + 256 * d[p + 2]
                p += 3
                punkte(3, n, {38: 90, 39: 180}[m], 180)
            elif c == '[' and ibm and not n9:
                c = d[p]
                if c == 0x5C:
                    if d[p + 1:p + 6] != b'\4\0\0\0\0' or d[p + 6] not in (180, 216):
                        fehler(p, 'Masseinheit')
                    einheit = float(d[p + 6])
                    p += 7
                elif c == 0x67:
                    n, m = d[p + 1] + 256 * d[p + 2] - 1, d[p + 3]
                    p += 4
                    if n % 3:
                        fehler(p, 'Zahl der Grafikbyte')
                    punkte(3, n // 3, {9: 120, 11: 180}[m], 180)
                else:
                    fehler(p, 'ESC [ %02X' % c)
            else:
                fehler(p - 1, 'ESC %r' % c)
    if seite:
        fehler(p, 'letztes Blatt ohne Seitenvorschub')
    return seiten, druck


def bild(seite, laenge, dm):
    h, w = int(laenge * DPI) + 1, int(8.27 * DPI)
    a = np.full((h, w, 3), 255, dtype=np.uint8)
    lx = 0.25                               # Kopf steht 1/4 Zoll neben dem Rand
    r = dm * DPI / 2
    q = int(r)
    um = [(i, k) for i in range(-q, q + 1) for k in range(-q, q + 1) if i * i + k * k <= r * r]
    for f in (4, 1, 2, 0):
        if f not in seite:
            continue
        xy = np.concatenate(seite[f])
        m = np.zeros((h, w), dtype=bool)
        cx = np.rint((xy[:, 0] + lx) * DPI).astype(int)
        cy = np.rint(xy[:, 1] * DPI).astype(int)
        for i, k in um:
            m[np.clip(cy + i, 0, h - 1), np.clip(cx + k, 0, w - 1)] = True
        a[m] = np.minimum(a[m], np.array(CMY[f], dtype=np.uint8))
    return Image.fromarray(a)


def main():
    o = [x for x in sys.argv[1:] if x.startswith('--')]
    f = [x for x in sys.argv[1:] if not x.startswith('--')]
    if len(f) != 2:
        sys.exit(__doc__)
    d = open(f[0], 'rb').read()
    n9 = '--9' in o
    seiten, druck = lesen(d, '--ibm' in o, n9)
    dm = 0 if '--roh' in o else 1 / 72 if n9 else 1 / 127
    for i, (s, l) in enumerate(seiten):
        bild(s, l, dm).save('%s-%d.png' % (f[1], i + 1), dpi=(DPI, DPI))
    print('%s: %d Seiten, Blatt %s Zoll, %d Durchgaenge, %d Byte' %
          (f[0].split('/')[-1], len(seiten), '/'.join('%.2f' % l for _, l in seiten), druck, len(d)))


main()
