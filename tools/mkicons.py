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
    """Programmgruppe (minimiertes Gruppenfenster im Programm-Manager):
    Fenster mit Schatten, darin 3 x 2 kleine Programmsymbole mit
    Beschriftungsstrich - Anlehnung an Windows 3.1 und OS/2 PM"""
    p = Pic()
    p.rect(3, 5, 30, 29, DGRY)                  # Schatten
    window(p, 1, 3, 28, 27, DBLU)
    p.rect(2, 4, 4, 7, LGRY, BLK)               # Systemfeld
    p.hline(3, 3, 6, WHT)
    minis = (
        (RED, YEL), (GRN, WHT), (BLU, CYN),
        (YEL, DRED), (MAG, WHT), (CYN, DBLU),
    )
    for i, (c, d) in enumerate(minis):
        x = 4 + (i % 3) * 8
        y = 11 + (i // 3) * 8
        p.rect(x, y, x + 5, y + 4, c, BLK)      # Symbolchen
        p.px(x + 2, y + 2, d)
        p.px(x + 3, y + 2, d)
        p.hline(x, x + 5, y + 6, DGRY)          # Beschriftung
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



# ---- Systemsteuerung (CONTROL.EXE) ----
def i_control():
    p = Pic()
    window(p, 1, 3, 30, 28, DBLU)
    p.rect(5, 11, 12, 18, RED, BLK)
    p.rect(14, 11, 21, 18, YEL, BLK)
    p.circle(25, 14.5, 3, LGRY, BLK)
    p.rect(5, 20, 26, 23, LGRY, BLK)
    p.rect(9, 19, 11, 24, DGRY, BLK)
    return p


def i_cpfarbe():
    p = Pic()
    p.circle(15.5, 16, 13, LGRY, BLK)
    for (x, y, c) in ((10, 10, RED), (17, 8, YEL), (23, 13, GRN), (21, 20, BLU), (11, 19, MAG)):
        p.circle(x, y, 2.6, c, BLK)
    p.circle(15, 25, 2, WHT, BLK)
    return p


def i_cpmaus():
    p = Pic()
    p.line(16, 1, 16, 6, BLK)
    p.circle(15.5, 18, 11, WHT, BLK)
    p.rect(8, 7, 23, 16, WHT, BLK)
    p.vline(15, 7, 16, BLK)
    p.vline(16, 7, 16, BLK)
    p.rect(9, 8, 14, 15, LGRY)
    return p


def i_cpkonsol():
    """Konsole: Fenster mit Befehlszeile"""
    p = Pic()
    p.rect(1, 4, 30, 27, LGRY, BLK)             # Rahmen
    p.rect(3, 6, 28, 9, DBLU)                   # Titel
    p.rect(3, 11, 28, 25, BLK)
    p.hline(5, 7, 13, LGRY)                     # C:
    p.vline(5, 13, 17, LGRY)
    p.hline(5, 7, 17, LGRY)
    p.px(9, 14, LGRY)
    p.px(9, 16, LGRY)
    p.line(11, 13, 13, 17, LGRY)                # umgekehrter Strich
    p.line(15, 13, 17, 15, LGRY)                # >
    p.line(17, 15, 15, 17, LGRY)
    p.hline(19, 22, 17, WHT)                    # Cursor
    p.hline(5, 20, 20, DGRY)
    p.hline(5, 15, 22, DGRY)
    return p


def i_cpdienst():
    """Dienste: zwei Zahnraeder"""
    p = Pic()

    def rad(cx, cy, r, f):
        z = r + 3
        for dx, dy in ((0, -z), (0, z), (-z, 0), (z, 0)):
            p.rect(cx + dx - 1, cy + dy - 1, cx + dx + 2, cy + dy + 2, f, BLK)
        k = (r + 2) * 7 // 10 + 1
        for dx, dy in ((-k, -k), (k, -k), (-k, k), (k, k)):
            p.rect(cx + dx - 1, cy + dy - 1, cx + dx + 1, cy + dy + 1, f, BLK)
        for q, c in ((r + 1, BLK), (r, f), (r // 2, BLK), (r // 2 - 1, WHT)):
            for y in range(-q, q + 1):
                for x in range(-q, q + 1):
                    if x * x + y * y <= q * q + q // 2:
                        p.px(cx + x, cy + y, c)

    rad(11, 12, 6, LGRY)
    rad(23, 23, 4, YEL)
    return p


def i_cpmidi():
    """MIDI-Mapper: fuenfpolige DIN-Buchse, darunter eine Note"""
    p = Pic()

    def kreis(cx, cy, r, c):
        for y in range(-r, r + 1):
            for x in range(-r, r + 1):
                if x * x + y * y <= r * r + r // 2:
                    p.px(cx + x, cy + y, c)

    kreis(15, 15, 13, BLK)
    kreis(15, 15, 12, LGRY)
    kreis(15, 15, 9, BLK)
    kreis(15, 15, 8, DGRY)
    p.rect(14, 5, 17, 9, BLK, BLK)              # Fuehrungsnase
    for x, y in ((9, 15), (11, 19), (15, 21), (19, 19), (21, 15)):
        p.rect(x - 1, y - 1, x + 2, y + 2, YEL, BLK)
    return p


def i_cpcodec():
    """Codecs: Baustein mit Beinen, darauf eine Note"""
    p = Pic()
    for y in range(6, 27, 5):                   # Beine
        p.rect(1, y, 4, y + 2, LGRY, BLK)
        p.rect(27, y, 30, y + 2, LGRY, BLK)
    p.rect(4, 2, 27, 29, DGRY, BLK)
    p.hline(5, 26, 3, LGRY)
    p.vline(5, 3, 28, LGRY)
    p.rect(12, 7, 13, 21, YEL)                  # Note
    p.rect(20, 7, 21, 19, YEL)
    p.rect(12, 7, 21, 9, YEL)
    p.rect(9, 20, 13, 23, YEL)
    p.rect(17, 18, 21, 21, YEL)
    return p


def i_cpcursor():
    """Cursor: grosser Pfeil, dahinter Sanduhr und Fadenkreuz"""
    p = Pic()
    p.hline(17, 30, 9, DCYN)                    # Fadenkreuz
    p.vline(24, 2, 16, DCYN)
    for i in range(6):                          # Sanduhr
        p.hline(18 + i, 29 - i, 20 + i, YEL)
        p.hline(18 + i, 29 - i, 30 - i, YEL)
    p.hline(17, 30, 19, BLK)
    p.hline(17, 30, 31, BLK)
    for y in range(18):                         # Pfeil
        p.hline(2, 2 + min(y, 17 - y if y > 12 else y), y + 2, WHT)
        p.px(2, y + 2, BLK)
        if y <= 12:
            p.px(2 + y, y + 2, BLK)
    p.hline(8, 14, 15, BLK)
    for i in range(9):                          # Schaft
        p.hline(6 + i // 2, 9 + i // 2, 15 + i, WHT)
        p.px(6 + i // 2, 15 + i, BLK)
        p.px(10 + i // 2, 15 + i, BLK)
    p.hline(10, 14, 24, BLK)
    p.line(2, 19, 6, 15, BLK)
    return p


def i_cptast():
    p = Pic()
    p.rect(1, 9, 30, 24, LGRY, BLK)
    for r in range(3):
        for c in range(6):
            x = 3 + c * 4 + (r % 2)
            p.rect(x, 11 + r * 4, x + 2, 13 + r * 4, WHT, DGRY)
    p.rect(8, 20, 23, 22, WHT, DGRY)
    return p


def i_cpzeit():
    p = Pic()
    p.rect(1, 4, 20, 26, WHT, BLK)
    p.rect(1, 4, 20, 9, RED, BLK)
    for r in range(3):
        for c in range(4):
            p.rect(3 + c * 4, 12 + r * 4, 4 + c * 4, 13 + r * 4, DGRY)
    p.circle(22, 21, 8.5, WHT, BLK)
    p.line(22, 21, 22, 15, DBLU)
    p.line(22, 21, 26, 23, DRED)
    return p


def i_cpland():
    p = Pic()
    p.circle(15.5, 15.5, 14, CYN, DBLU)
    for (x0, y0, x1, y1) in ((7, 7, 13, 12), (9, 13, 12, 22), (17, 6, 22, 11), (18, 13, 24, 19), (20, 20, 22, 24)):
        p.rect(x0, y0, x1, y1, DGRN)
    p.hline(2, 29, 15, DBLU)
    p.vline(15, 2, 29, DBLU)
    return p


def i_cpklang():
    p = Pic()
    p.rect(4, 11, 10, 20, DGRY, BLK)
    p.line(10, 11, 17, 4, BLK)
    p.line(10, 20, 17, 27, BLK)
    p.vline(17, 4, 27, BLK)
    for y in range(6, 26):
        p.hline(11, 16 if 6 <= y <= 25 else 11, y, DGRY)
    for r in (4, 8):
        for a in range(-6, 7):
            p.px(20 + r - abs(a) // 3, 15 + a, BLK)
    return p


def i_cpschr():
    p = Pic()
    p.rect(3, 3, 28, 28, WHT, BLK)
    # "A"
    p.line(6, 24, 12, 6, DBLU)
    p.line(7, 24, 13, 6, DBLU)
    p.line(13, 6, 19, 24, DBLU)
    p.line(14, 6, 20, 24, DBLU)
    p.hline(9, 17, 17, DBLU)
    # "a"
    p.circle(23, 21, 3, WHT, DRED)
    p.vline(26, 17, 24, DRED)
    return p

def i_cpanz():
    """Anzeige: Bildschirm mit Fenster und Farbleiste"""
    p = Pic()
    p.rect(2, 3, 29, 23, LGRY, BLK)
    p.rect(5, 6, 26, 20, DCYN, BLK)
    window(p, 8, 8, 21, 16)
    for x, c in ((6, RED), (9, YEL), (12, GRN), (15, CYN), (18, BLU), (21, MAG)):
        p.rect(x, 18, x + 2, 19, c)
    p.rect(13, 24, 18, 25, DGRY, BLK)
    p.rect(8, 26, 23, 28, LGRY, BLK)
    return p


def i_cpdesk():
    """Desktop: gemusterte Flaeche mit Bild und Fenster"""
    p = Pic()
    p.rect(1, 3, 30, 28, DCYN, BLK)
    for y in range(4, 28):                      # Muster
        for x in range(2, 30):
            if x % 4 == y % 4:
                p.px(x, y, CYN)
    p.rect(4, 6, 17, 17, CYN, BLK)              # Bild: Himmel, Sonne, Berg
    p.circle(13, 10, 2, YEL, YEL)
    for i in range(5):
        p.hline(5 + i, 13 - i, 16 - i, DGRN)
    window(p, 14, 14, 28, 25)
    return p


def i_cpport():
    """Anschluesse: 9poliger Stecker mit Kabel"""
    p = Pic()
    for i in range(12):                         # Gehaeuse (Trapez)
        p.hline(3 + i // 4, 28 - i // 4, 6 + i, LGRY)
    p.hline(3, 28, 5, BLK)
    p.hline(6, 25, 18, BLK)
    p.line(2, 6, 5, 17, BLK)
    p.line(29, 6, 26, 17, BLK)
    for x in range(7, 26, 4):                   # 5 + 4 Stifte
        p.rect(x, 9, x + 1, 10, BLK)
    for x in range(9, 24, 4):
        p.rect(x, 13, x + 1, 14, BLK)
    p.rect(12, 19, 19, 23, DGRY, BLK)           # Tuelle, Kabel
    p.rect(14, 24, 17, 31, LGRY, BLK)
    return p


def i_cpsys():
    """System: Rechner mit offenem Gehaeuse, Speicherriegel"""
    p = Pic()
    p.rect(2, 8, 29, 24, LGRY, BLK)             # Gehaeuse
    p.rect(5, 11, 17, 21, DGRY, BLK)            # Einblick
    for x in (7, 10, 13):                       # Riegel
        p.rect(x, 13, x + 1, 19, DGRN)
    p.rect(20, 11, 27, 13, WHT, BLK)            # Laufwerk
    p.hline(21, 26, 12, BLK)
    p.rect(20, 16, 27, 18, WHT, BLK)
    p.px(26, 21, RED)                           # Leuchten
    p.px(23, 21, GRN)
    p.rect(5, 25, 8, 27, DGRY, BLK)             # Fuesse
    p.rect(23, 25, 26, 27, DGRY, BLK)
    return p


def i_cpnetz():
    """Netzwerk: zwei Bildschirme an einem Kabel"""
    p = Pic()
    for x in (1, 18):
        p.rect(x, 4, x + 12, 13, LGRY, BLK)
        p.rect(x + 2, 6, x + 10, 11, DCYN, BLK)
        p.rect(x + 4, 14, x + 8, 15, DGRY)
        p.rect(x + 1, 16, x + 11, 18, LGRY, BLK)
        p.vline(x + 6, 19, 25, BLK)
    p.rect(2, 26, 29, 27, DBLU)
    p.rect(6, 25, 8, 28, DBLU)
    p.rect(23, 25, 25, 28, DBLU)
    return p


def i_cpdruck():
    p = Pic()
    p.rect(8, 2, 23, 12, WHT, BLK)              # Blatt oben
    for y in (5, 7, 9):
        p.hline(10, 21, y, DGRY)
    p.rect(2, 12, 29, 24, LGRY, BLK)            # Gehaeuse
    p.rect(4, 14, 27, 16, DGRY)
    p.rect(24, 18, 26, 19, GRN)                 # Lampe
    p.rect(7, 22, 24, 29, WHT, BLK)             # Blatt unten
    for x, c in ((9, CYN), (13, MAG), (17, YEL)):
        p.rect(x, 25, x + 2, 27, c)
    return p


def i_diskman():
    """Festplatten-Manager: Laufwerk, davor der Balken mit Partitionen"""
    p = Pic()
    p.rect(3, 4, 28, 17, LGRY, BLK)             # Laufwerk
    p.hline(4, 27, 5, WHT)
    p.circle(12, 11, 4, WHT, DGRY)              # Platte
    p.circle(12, 11, 1, DGRY, DGRY)
    p.line(17, 8, 22, 13, BLK)                  # Arm
    p.rect(24, 13, 25, 14, GRN)                 # Lampe
    p.rect(1, 20, 30, 28, WHT, BLK)             # Balken
    p.rect(2, 21, 11, 27, BLU)
    p.vline(12, 20, 28, BLK)
    p.rect(13, 21, 20, 27, GRN)
    p.vline(21, 20, 28, BLK)
    p.rect(22, 21, 25, 27, MAG)
    p.vline(26, 20, 28, BLK)
    return p


def i_devmgr():
    """Geraete-Manager: Rechner, davor eine Steckkarte"""
    p = Pic()
    p.rect(2, 2, 22, 17, LGRY, BLK)             # Bildschirm
    p.hline(3, 21, 3, WHT)
    p.rect(5, 5, 19, 14, DBLU, DGRY)
    p.hline(7, 10, 7, CYN)
    p.rect(1, 20, 24, 27, LGRY, BLK)            # Gehaeuse
    p.hline(2, 23, 21, WHT)
    p.rect(3, 24, 4, 25, GRN)
    p.rect(11, 12, 30, 26, DGRN, BLK)           # Karte
    p.rect(14, 15, 19, 19, BLK, DGRY)
    p.rect(23, 15, 27, 18, BLK, DGRY)
    p.hline(14, 27, 22, GRN)
    for x in range(14, 29, 2):                  # Kontakte
        p.vline(x, 27, 29, YEL)
        p.vline(x + 1, 27, 29, DYEL)
    return p


def i_cfgedit():
    """CONFIG.SYS bearbeiten: Blatt mit Kaestchen, davor ein Stift"""
    p = Pic()
    p.rect(4, 2, 24, 29, WHT, BLK)
    for i, y in enumerate((5, 11, 17, 23)):     # Zeilen mit Kaestchen
        p.rect(6, y, 10, y + 4, WHT, BLK)
        if i != 2:
            p.line(7, y + 2, 8, y + 3, RED)
            p.line(8, y + 3, 11, y, RED)
        p.hline(13, 21 if i % 2 else 19, y + 2, DGRY if i == 2 else DBLU)
    for i in range(12):                         # Stift
        p.line(29 - i, 13 + i, 31 - i, 15 + i, BLK if i in (0, 11) else YEL)
    p.rect(17, 25, 18, 26, BLK)
    return p


def i_pifedit():
    """PIF-Editor: DOS-Fenster, davor ein Karteireiter mit Einstellungen"""
    p = Pic()
    window(p, 1, 2, 26, 21)
    p.rect(2, 8, 25, 20, BLK)
    p.line(5, 11, 7, 13, WHT)                   # Eingabezeichen
    p.line(7, 13, 5, 15, WHT)
    p.hline(9, 13, 16, WHT)
    p.rect(13, 13, 30, 30, WHT, BLK)            # Blatt mit Kaestchen
    for y in (16, 21, 26):
        p.rect(15, y - 1, 18, y + 2, WHT, BLK)
        p.hline(20, 27 if y != 21 else 25, y + 1, DBLU)
    p.line(16, 17, 19, 14, RED)
    p.line(16, 27, 19, 24, RED)
    return p


def i_regedit():
    """Registrierungs-Editor: Fenster mit Schluesselbaum, davor ein
    Schluessel"""
    p = Pic()
    window(p, 1, 2, 27, 25)
    p.vline(6, 12, 22, DGRY)                    # Baum
    for y in (14, 18, 22):
        p.hline(6, 9, y, DGRY)
    p.rect(4, 9, 8, 12, YEL, BLK)
    for y in (13, 17, 21):
        p.rect(10, y, 13, y + 2, YEL, BLK)
    p.hline(11, 17, 10, DBLU)
    p.hline(16, 24, 14, DBLU)
    p.circle(16, 24, 5.5, YEL, BLK)             # Griff mit Loch
    p.circle(15, 24, 2, WHT, BLK)
    p.rect(21, 22, 31, 25, YEL, BLK)            # Halm und Bart
    p.rect(21, 23, 21, 24, YEL)
    for x in (25, 29):
        p.rect(x, 25, x + 2, 29, YEL, BLK)
        p.px(x + 1, 25, YEL)
    p.hline(19, 30, 24, DYEL)
    return p


def i_taskmgr():
    """Task-Manager: Fenster mit Auslastungskurve"""
    p = Pic()
    window(p, 1, 3, 30, 28)
    p.rect(2, 9, 29, 27, BLK)
    for x in range(8, 29, 6):                   # Raster
        p.vline(x, 10, 26, DGRN)
    for y in (14, 20):
        p.hline(3, 28, y, DGRN)
    pts = ((3, 24), (7, 22), (10, 24), (14, 13), (17, 18), (20, 15), (23, 22), (28, 19))
    for (a, b) in zip(pts, pts[1:]):
        p.line(a[0], a[1], b[0], b[1], GRN)
        p.line(a[0], a[1] + 1, b[0], b[1] + 1, GRN)
    return p


def i_soundrec():
    """Klangrecorder: Mikrofon vor einer Welle"""
    p = Pic()
    p.rect(1, 4, 30, 20, BLK, DGRY)
    for x in range(2, 30):                      # Welle
        import math
        y = 12 + round(6 * math.sin(x / 2.2) * math.sin(x / 9.0))
        p.vline(x, min(12, y), max(12, y), CYN)
    p.circle(22, 16, 5, DGRY, BLK)              # Kopf
    for y in (13, 15, 17, 19):
        p.hline(19, 25, y, LGRY)
    p.vline(22, 21, 27, BLK)                    # Stiel und Fuss
    p.hline(17, 27, 28, BLK)
    p.px(8, 26, RED)
    p.circle(8, 26, 2, RED, DRED)               # Aufnahmelampe
    return p


def i_cdplayer():
    """CD-Spieler: Scheibe mit Loch und Spielzeichen"""
    p = Pic()
    p.circle(13, 15, 12, LGRY, DGRY)
    p.circle(13, 15, 8, CYN, LGRY)
    p.circle(13, 15, 3, WHT, DGRY)
    p.px(13, 15, T)
    for i in range(7):                          # Dreieck "Spielen"
        p.vline(23 + i, 20 + i // 2, 30 - i // 2, DGRN)
    return p


def i_popup():
    """Nachrichten: Sprechblase mit Zeilen, dahinter ein Brief"""
    p = Pic()
    p.rect(8, 15, 30, 29, WHT, BLK)             # Brief
    p.line(8, 15, 19, 23, BLK)
    p.line(30, 15, 19, 23, BLK)
    p.rect(1, 2, 23, 14, YEL, BLK)              # Sprechblase
    for i in range(6):
        p.hline(4, 9 - i, 14 + i, YEL)
        p.px(3, 14 + i, BLK)
        p.px(10 - i, 14 + i, BLK)
    p.hline(5, 19, 5, DBLU)
    p.hline(5, 19, 8, DBLU)
    p.hline(5, 14, 11, DBLU)
    return p


def i_media():
    """Medienwiedergabe der 7.x: Filmstreifen mit Spielzeichen"""
    p = Pic()
    p.rect(2, 6, 29, 25, BLK, DGRY)
    for x in range(4, 29, 4):                   # Lochreihen
        p.rect(x, 7, x + 1, 8, WHT)
        p.rect(x, 23, x + 1, 24, WHT)
    p.rect(4, 10, 27, 21, CYN)                  # Bild
    for i in range(8):                          # Dreieck "Spielen"
        p.vline(12 + i, 11 + i // 2, 20 - i // 2, DGRN)
    return p


def i_player():
    """Filmplayer: Bild mit Spielzeichen, darunter die Leiste"""
    p = Pic()
    p.rect(2, 5, 29, 26, BLK, LGRY)
    p.rect(4, 7, 27, 20, BLK, BLU)
    for i in range(8):
        p.vline(12 + i, 9 + i // 2, 18 - i // 2, WHT)
    p.rect(4, 22, 6, 24, BLK)
    p.rect(8, 23, 27, 23, DGRY)
    p.rect(14, 22, 16, 24, RED)
    return p


def i_reversi():
    """Ausschnitt des Spielbretts, 3 x 3 Felder mit schwarzen und weissen
    Steinen"""
    p = Pic()
    p.rect(2, 2, 31, 31, DGRY)                  # Schatten
    p.rect(0, 0, 30, 30, DGRN, BLK)
    for i in (10, 20):
        p.hline(1, 29, i, BLK)
        p.vline(i, 1, 29, BLK)
    rund = ((2, 4), (1, 5), (0, 6), (0, 6), (0, 6), (1, 5), (2, 4))
    for r, zeile in enumerate(('.WB', 'WBW', 'BW.')):
        for s, f in enumerate(zeile):
            if f == '.':
                continue
            x, y = 2 + s * 10, 2 + r * 10
            for dy, (a, b) in enumerate(rund):
                p.hline(x + a, x + b, y + dy, WHT if f == 'W' else BLK)
            if f == 'W':                        # Kante unten rechts
                p.hline(x + 2, x + 4, y + 6, LGRY)
                p.vline(x + 6, y + 2, y + 4, LGRY)
            else:                               # Glanz oben links
                p.hline(x + 2, x + 3, y + 1, LGRY)
                p.px(x + 1, y + 2, LGRY)
    return p


def i_winmine():
    """Mine mit Zuendern auf einem erhabenen Feld"""
    p = Pic()
    p.rect(1, 1, 30, 30, LGRY, BLK)
    for i in (2, 3):
        p.hline(i, 31 - i, i, WHT)
        p.vline(i, i, 31 - i, WHT)
        p.hline(i, 31 - i, 31 - i, DGRY)
        p.vline(31 - i, i, 31 - i, DGRY)
    for d in (15, 16):                          # Zuender gerade ...
        p.vline(d, 6, 25, BLK)
        p.hline(6, 25, d, BLK)
    for d in (0, 1):                            # ... und schraeg
        p.line(8 + d, 8, 23, 23 - d, BLK)
        p.line(8, 8 + d, 23 - d, 23, BLK)
        p.line(23 - d, 8, 8, 23 - d, BLK)
        p.line(23, 8 + d, 8 + d, 23, BLK)
    p.circle(15.5, 15.5, 7.2, BLK, BLK)
    p.rect(12, 12, 14, 14, WHT)
    p.px(14, 14, LGRY)
    p.rect(15, 6, 16, 7, RED)                   # Zuenderkappe
    return p


def i_cardfile():
    """Karteikarten hintereinander, vorn eine mit Reiter und Zeilen"""
    p = Pic()
    for i, c in enumerate((CYN, YEL)):
        x, y = 9 - i * 4, 3 + i * 5
        p.rect(x, y, x + 21, y + 14, c, BLK)
        p.rect(x + 2 + i * 6, y - 2, x + 9 + i * 6, y, c, BLK)
        p.hline(x + 3 + i * 6, x + 8 + i * 6, y, c)
    p.rect(1, 13, 25, 29, WHT, BLK)
    p.hline(2, 24, 17, RED)
    for y in (20, 23, 26):
        p.hline(4, 22 if y < 26 else 15, y, DBLU)
    p.hline(4, 12, 15, BLK)
    return p


def i_winhelp():
    """Hilfe: Buch mit Fragezeichen"""
    p = Pic()
    p.rect(5, 3, 26, 28, DBLU, BLK)             # Einband
    p.rect(8, 25, 26, 27, WHT, BLK)             # Seiten
    p.vline(8, 4, 24, BLU)                      # Ruecken
    p.rect(13, 6, 20, 7, YEL)                   # Fragezeichen
    p.rect(11, 8, 13, 10, YEL)
    p.rect(20, 8, 22, 12, YEL)
    p.rect(18, 12, 20, 14, YEL)
    p.rect(16, 14, 18, 18, YEL)
    p.rect(16, 20, 18, 22, YEL)
    return p


def i_charmap():
    """Zeichentabelle: Gitter mit Zeichen, eins vergroessert"""
    p = Pic()
    p.rect(1, 3, 30, 28, WHT, BLK)
    for x in (8, 15, 22):
        p.vline(x, 3, 28, DGRY)
    for y in (9, 15, 21):
        p.hline(1, 30, y, DGRY)
    for x, y in ((3, 5), (25, 5), (3, 23), (25, 17), (10, 23), (25, 23), (3, 11)):
        p.rect(x, y, x + 2, y + 2, DBLU)
    p.rect(10, 8, 24, 24, DGRY)                 # Lupe mit Alpha
    p.rect(8, 6, 22, 22, YEL, BLK)
    for d in (0, 1):
        p.line(11 + d, 10, 18 + d, 18, BLK)
        p.line(19 - d, 10, 12 - d, 17, BLK)
    p.hline(11, 14, 9, BLK)
    p.hline(11, 14, 18, BLK)
    p.vline(10, 10, 17, BLK)
    p.vline(11, 10, 17, BLK)
    p.vline(19, 17, 19, BLK)
    return p


def i_clipbrd():
    """Klemmbrett mit Blatt"""
    p = Pic()
    p.rect(6, 5, 27, 31, DGRY)                  # Schatten
    p.rect(4, 3, 25, 30, DYEL, BLK)
    p.rect(7, 7, 22, 27, WHT, BLK)
    p.rect(10, 1, 19, 5, LGRY, BLK)             # Klemme
    p.rect(13, 0, 16, 2, LGRY, BLK)
    p.hline(11, 18, 2, WHT)
    for y in (11, 14, 17, 20, 23):
        p.hline(9, 20 if y != 23 else 15, y, DBLU)
    return p


def i_sol():
    """Solitaer: drei Karten im Faecher"""
    p = Pic()
    for x, y, c in ((2, 8, BLK), (8, 5, RED), (14, 2, BLK)):
        p.rect(x + 1, y + 1, x + 16, y + 22, DGRY)
        p.rect(x, y, x + 15, y + 21, WHT, BLK)
        p.rect(x + 2, y + 2, x + 3, y + 5, c)
    for i, w in enumerate((0, 1, 2, 3, 4, 5, 5, 4)):    # Pik
        p.hline(22 - w, 22 + w, 7 + i, BLK)
    p.hline(20, 21, 14, BLK)
    p.vline(22, 14, 17, BLK)
    p.hline(20, 24, 18, BLK)
    return p


def i_terminal():
    """Terminal: Bildschirm mit Eingabezeichen, davor ein Telefon"""
    p = Pic()
    p.rect(1, 1, 24, 18, LGRY, BLK)
    p.rect(3, 3, 22, 16, BLK)
    for y, w in ((5, 12), (7, 8), (9, 15), (11, 5)):
        p.hline(5, 5 + w, y, GRN)
    p.rect(12, 11, 14, 12, GRN)
    p.rect(12, 24, 29, 30, RED, BLK)            # Telefon
    p.rect(15, 22, 26, 25, RED, BLK)
    for x in (17, 20, 23):
        for y in (26, 28):
            p.rect(x, y, x + 1, y, WHT)
    p.rect(9, 18, 31, 21, RED, BLK)             # Hoerer
    p.rect(9, 20, 13, 23, RED, BLK)
    p.rect(27, 20, 31, 23, RED, BLK)
    return p


def i_calendar():
    """Kalender: Abreissblatt mit Ringen"""
    p = Pic()
    p.rect(4, 5, 27, 29, WHT, BLK)
    p.rect(5, 6, 26, 11, RED)
    for x in (9, 15, 21):
        p.rect(x, 2, x + 1, 7, DGRY, None)
    for y in range(14, 28, 4):
        for x in range(7, 25, 5):
            p.rect(x, y, x + 2, y + 1, DGRY)
    p.rect(16, 17, 20, 20, YEL, RED)
    p.hline(6, 28, 30, DGRY)
    return p


def i_recorder():
    """Makrorecorder: Kassette mit Aufnahmepunkt"""
    p = Pic()
    p.rect(2, 7, 29, 26, DBLU, BLK)
    p.rect(5, 9, 26, 19, WHT, BLK)
    p.hline(7, 24, 11, RED)
    p.rect(8, 13, 23, 17, LGRY, BLK)
    for x in (11.5, 19.5):
        p.circle(x, 15, 2.2, WHT, BLK)
    p.rect(8, 21, 23, 26, DGRY, BLK)
    p.circle(24.5, 24.5, 5.2, RED, BLK)
    p.px(23, 22, WHT)
    return p


def i_packager():
    """Objekt-Manager: offener Karton mit Blatt"""
    p = Pic()
    p.rect(10, 2, 21, 16, WHT, BLK)
    for y in (5, 8, 11):
        p.hline(12, 19, y, BLU)
    p.rect(4, 14, 27, 29, DYEL, BLK)
    p.rect(1, 11, 9, 15, YEL, BLK)
    p.rect(22, 11, 30, 15, YEL, BLK)
    p.rect(14, 17, 17, 22, YEL)
    p.rect(7, 24, 15, 27, WHT, BLK)
    return p


def i_write():
    """Schreibprogramm: beschriebenes Blatt mit Fueller"""
    p = Pic()
    p.rect(5, 3, 24, 31, DGRY)                  # Schatten
    p.rect(3, 1, 22, 29, WHT, BLK)
    p.rect(6, 4, 11, 9, DBLU)                   # Initiale
    for y, x, w in ((5, 13, 6), (8, 13, 6), (12, 6, 13), (15, 6, 13),
                    (18, 6, 11), (21, 6, 8), (24, 6, 6)):
        p.hline(x, x + w, y, DGRY)
    for i in range(14):                         # Fueller, Spitze unten links
        for d, c in ((0, BLK), (1, RED), (2, RED), (3, BLK)):
            p.line(15 + i + d, 25 - i, 16 + i + d, 25 - i, c)
    p.line(12, 29, 16, 25, BLK)
    p.line(13, 29, 18, 26, YEL)
    p.line(12, 29, 14, 27, BLK)
    return p


ICONS = {
    'SOL': i_sol, 'WRITE': i_write, 'TERMINAL': i_terminal, 'CALENDAR': i_calendar,
    'RECORDER': i_recorder,
    'CLIPBRD': i_clipbrd, 'PACKAGER': i_packager,
    'CHARMAP': i_charmap,
    'PROGMAN': i_programme, 'GRUPPE': i_gruppe, 'WINFILE': i_dateien,
    'NOTEPAD': i_notizen, 'CLOCK': i_uhr, 'CALC': i_rechner,
    'SYSINFO': i_sysinfo, 'FENSTER': i_fenster, 'DOS': i_dos,
    'STANDARD': i_programm, 'CONTROL': i_control, 'CPFARBE': i_cpfarbe,
    'CPMAUS': i_cpmaus, 'CPTAST': i_cptast, 'CPZEIT': i_cpzeit,
    'CPLAND': i_cpland, 'CPKLANG': i_cpklang, 'CPSCHR': i_cpschr,
    'CPDESK': i_cpdesk, 'CPPORT': i_cpport, 'CPSYS': i_cpsys, 'CPNETZ': i_cpnetz, 'CPCURSOR': i_cpcursor,
    'CPKONSOL': i_cpkonsol, 'CPDIENST': i_cpdienst, 'CPMIDI': i_cpmidi, 'CPCODEC': i_cpcodec,
    'CPANZ': i_cpanz, 'CPDRUCK': i_cpdruck, 'SOUNDREC': i_soundrec,
    'CDPLAYER': i_cdplayer, 'POPUP': i_popup, 'PLAYER': i_player, 'MEDIA': i_media,
    'DISKMAN': i_diskman, 'DEVMGR': i_devmgr, 'CFGEDIT': i_cfgedit, 'PIFEDIT': i_pifedit, 'REGEDIT': i_regedit,
    'TASKMGR': i_taskmgr,
    'WINHELP': i_winhelp,
    'REVERSI': i_reversi, 'WINMINE': i_winmine, 'CARDFILE': i_cardfile,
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



# ---- kleine Symbole 16x16 des Geraete-Managers (DEVMGR.EXE) ----------------
# Als Text gezeichnet, '.' = durchsichtig; mkicons.py schreibt sie als 4-Bit-
# Bilder in devicons.h. Reihenfolge = Nummern IC_* in apps/task_devmgr.c.
KEY = 'KrgybmclDRGYBMCW'                    # Farben 0-15, D = dunkelgrau
DEVICONS = [
    # andere Geraete
    """................
....KKKKKK......
...KYYYYYYK.....
..KYYYYYYYYK....
..KYYKKKKYYK....
..KYYK..KYYK....
...KK..KYYYK....
......KYYYK.....
.....KYYYK......
.....KYYK.......
.....KYYK.......
.....KKKK.......
.....KYYK.......
.....KYYK.......
.....KKKK.......
................""",
    # Anschluesse
    """................
.............DD.
............DD..
...........DD...
......KKKKDD....
.....KllllK.....
....KlWWllK.....
...KlWWlllK.....
..KKllllllK.....
.KyKKllllK......
.KYyKKKKK.......
..KYyK.KYK......
...KYK.KyK......
....K...K.......
................
................""",
    # Ton
    """................
.......K........
......KK....B...
.....KYK.B...B..
....KYYK..B..B..
.KKKYYYK..B...B.
.KyKYYYK...B..B.
.KyKYYYK...B..B.
.KyKYYYK...B..B.
.KyKYYYK...B..B.
.KKKYYYK..B...B.
....KYYK..B..B..
.....KYK.B...B..
......KK....B...
.......K........
................""",
    # CD-ROM
    """................
.....DDDDD......
...DDlWWllDD....
..DllWWWlllCD...
..DlllWWllCCD...
.DlllllDDDCCllD.
.DlllllD.DlllDD.
.DGGlllDDDllllD.
..DGGllWWWlllD..
..DGlllWWWWllD..
.KKKDDlWWWDDKKK.
.KllllDDDDllllK.
.KlDDDDDDDDllGK.
.KllllllllllllK.
.KKKKKKKKKKKKKK.
................""",
    # Computer
    """................
..DDDDDDDDDDD...
..DWWWWWWWWWK...
..DWbbbbbbblK...
..DWbCbbbbblK...
..DWbbbbbbblK...
..DWbbbbbbblK...
..DWbbbbbbblK...
..DWlllllllGK...
..KKKKKKKKKKK...
.....DllK.......
.DDDDDDDDDDDDD..
.DWWWWWWWWWWWK..
.DlllllllKKKlK..
.KKKKKKKKKKKKK..
................""",
    # Eingabegeraete (HID)
    """................
......KKK.......
.....KRRRK......
.....KRRRK......
......KKK.......
.......K........
.......K........
.......K........
.......K........
..KKKKKKKKKKK...
.KllllllllllDK..
.KlKKlllllRRDK..
.KlKKlllllRRDK..
.KllllllllllDK..
..KKKKKKKKKKK...
................""",
    # Diskettencontroller
    """................
.KKKKKKKKKKKKKK.
.KgggggggggggGK.
.KgKKKKggKKKggK.
.KgKDDKggKDKggK.
.KgKKKKggKKKggK.
.KgggggggggggGK.
.KKKKKKKKKKKKKK.
....KyKyKyK.....
...KKKKKKKKKK...
...KBlllllWBK...
...KBlllllWBK...
...KBBBBBBBBK...
...KBBWWWWBBK...
...KBBWKWWBBK...
...KKKKKKKKKK...""",
    # Diskettenlaufwerk
    """................
................
................
..DDDDDDDDDDDD..
.DWWWWWWWWWWWDK.
.DllllllllllDDK.
.DllllllllllDDK.
.DKKKKKKKKKKDDK.
.DlDDKKKKDDlDDK.
.DllllllllllDDK.
.DlGllllllDDDDK.
.DDDDDDDDDDDDK..
..KKKKKKKKKKK...
................
................
................""",
    # Grafikkarte
    """................
.DDDDDDDDDDD....
.DWWWWWWWWWK....
.DWbbbbbbblK....
.DWbRRbYYblK....
.DWbRRbYYblK....
.DWbbbbbbblK....
.DWbGGbCCblK....
.DWbbbKKKKKKKKK.
.DllllKgggggggK.
.KKKKKKgKKKgKgK.
.....lKgKDKgKgK.
...DDDKgKKKgggK.
...KKKKgggggggK.
......KKYKYKYKK.
................""",
    # IDE-Controller
    """................
.DDDDDDDDDDDD...
.DWWWWWWWWWWDK..
.DllllllllllDK..
.DlGllllDDDlDK..
.DDDDDDDDDDDDK..
..KKKKKKKKKKKK..
......lWl.......
......lWl.......
.KKKKKlWlKKKKKK.
.KggggKKKgggggK.
.KgKKKggggKKKgK.
.KgKDKggggKDKgK.
.KgKKKggggKKKgK.
.KKYKYKYKYKYKKK.
................""",
    # Laufwerk
    """................
................
................
................
...DDDDDDDDDDD..
..DWWWWWWWWWDDK.
.DWWWWWWWWWDDDK.
.DDDDDDDDDDDDDK.
.DlllllllllDDDK.
.DlGllDDDDlDDK..
.DlllllllllDK...
.DDDDDDDDDDK....
..KKKKKKKKK.....
................
................
................""",
    # Maus
    """................
..KK............
.K..K...........
.K...K..........
..K...KKKK......
...K.KWWlWK.....
....KWWKllWK....
...KWWWKlllWK...
...KWKKKKlllDK..
...KWWWWlKllDK..
....KWWWWlllDK..
.....KWWWWllDK..
......KWWWlDK...
.......KKDDK....
.........KK.....
................""",
    # Netzwerkkarte
    """................
......DDDDDDDD..
......DWWWWWWK..
......DWCCCClK..
......DWCCCClK..
......DWlllllK..
......KKKKKKKK..
.........DK.....
.KKKKKKKKKKKKKK.
.KgggggggggggGK.
.KgKKKKggKKKggK.
.KgKDDKggKDKggK.
.KgKKKKggKKKggK.
.KgggggggggggGK.
.KKKYKYKYKYKKKK.
................""",
    # Treiber ohne Hardware
    """................
.......KK.......
......KWlK......
.....KWllDK.....
....KWllllDK....
...KWllllllDK...
..KWllllllllDK..
.KWllllllllllDK.
.KDllllllllllDK.
..KDllllllllDK..
...KDllllllDK...
....KDllllDK....
.....KDllDK.....
......KDDK......
.......KK.......
................""",
    # PCMCIA
    """................
................
...KKKKKKKKKKK..
..KWWWWWWWWWWDK.
..KWlllllllllDK.
..KWlKKKKKKllDK.
..KWlKCCCCKllDK.
..KWlKKKKKKllDK.
..KWlllllllllDK.
..KWlDDDDDDllDK.
..KWlllllllllDK.
..KyKyKyKyKyKyK.
..KyKyKyKyKyKyK.
..KKKKKKKKKKKKK.
................
................""",
    # SCSI
    """................
.......K........
......KyK.......
.....KyKyK......
....KyK.KyK.....
...KyK...KyK....
..KyK.....KyK...
.KyK..KKKKKKyK..
.KyK..KyyyyyyyK.
..KyK.KKKKKKyK..
...KyK...KyK....
....KyK.KyK.....
.....KyKyK......
......KyK.......
.......K........
................""",
    # Systemgeraete
    """................
.DDDDDDDDDD.....
.DWWWWWWWWK.....
.DWbbbbbblK.....
.DWbCbbbblK.....
.DWbbbbbblK.....
.DWbbbbKKKKKKK..
.DlllllKyyyyyK..
.KKKKK.lKyKKKyK.
...DDDKyyKDKyyK.
.DDDDDlKyKKKyKl.
.DWWWWKyyyyyyyK.
.DllllKKKKKKKKK.
.KKKKKKlKlKlKl..
................
................""",
    # Tastatur
    """................
.....DD.........
.......DD.......
.........D......
.........D......
.KKKKKKKKKKKKKK.
.KWWWWWWWWWWWDK.
.KWKlKlKlKlKlDK.
.KWlllllllllDDK.
.KWlKlKlKlKlKDK.
.KWlllllllllDDK.
.KWKlKKKKKlKlDK.
.KDDDDDDDDDDDDK.
.KKKKKKKKKKKKKK.
................
................""",
    # USB
    """................
.......K........
......KKK.......
.......K........
.......K...KKK..
..KK...K...KKK..
.KKKK..K...KKK..
..KK...K....K...
...K...K...KK...
...KK..K..KK....
....KK.K.KK.....
.....KKKKK......
......KKK.......
......KKK.......
.......K........
................""",
    # Ressourcen (Baustein)
    """................
................
...l.l.l.l.l....
...D.D.D.D.D....
..KKKKKKKKKKKK..
..KDDDDDDDDDDK..
..KDWDDDDDDDDK..
..KDDDDDDDDDDK..
..KDDDDDDDDDDK..
..KDDDDDDDDDDK..
..KKKKKKKKKKKK..
...l.l.l.l.l....
...D.D.D.D.D....
................
................
................""",
    # Knopf Eigenschaften
    """................
..KKKKKKKKK.....
..KWWWWWWWKK....
..KWKKKKWWKWK...
..KWWWWWWWKKKK..
..KWKKKKKKWWWK..
..KWWWWWWWWWWK..
..KWKKKKKKKKWK..
..KWWWWWWWWWWK..
..KWKKKKKKKKWK..
..KWWWWWWWWWWK..
..KWKKKKKKWWWK..
..KWWWWWWWWWWK..
..KKKKKKKKKKKK..
................
................""",
    # Knopf neu suchen
    """................
.DDDDDDDDDD.....
.DWWWWWWWWK.....
.DWbbbbbblK.....
.DWbCbKKKKK.....
.DWbbKCCWCCK....
.DWbKCCWCCCCK...
.DllKCWCCCCCK...
.KKKKCCCCCCCK...
...DKCCCCCCCK...
.DDDDKCCCCCKK...
.DWWWWKKKKKyyK..
.DlllllllKKyyyK.
.KKKKKKKKK.KyyK.
............KK..
................""",
    # Knopf Hilfe
    """................
.....KKKKKK.....
....KBBBBBBK....
...KBBKKKBBBK...
...KBBK.KBBBK...
....KK..KBBBK...
.......KBBBK....
......KBBBK.....
.....KBBBK......
.....KBBK.......
.....KKKK.......
.....KBBK.......
.....KBBK.......
.....KKKK.......
................
................""",
    # Ausrufezeichen (ueber dem Symbol)
    """................
................
................
................
................
................
....KKK.........
...KYYYK........
..KYYKYYK.......
..KYYKYYK.......
..KYYKYYK.......
..KYYYYYK.......
..KYYKYYK.......
...KYYYK........
....KKK.........
................""",
]


def devicons(path):
    """16x16, 4 Bit je Punkt, unten zuerst (DIB); dazu die Maske"""
    out = ['/* von tools/mkicons.py erzeugt */',
           '#define NDEVICON %d' % len(DEVICONS),
           'static const BYTE devicon[NDEVICON][128] = {']
    mask = []
    for n, art in enumerate(DEVICONS):
        rows = art.split('\n')
        if len(rows) != 16 or any(len(r) != 16 for r in rows):
            sys.exit('mkicons.py: Symbol %d ist nicht 16x16' % n)
        b, m = [], []
        for r in reversed(rows):
            v = [0 if c == '.' else KEY.index(c) for c in r]
            b += [v[x] << 4 | v[x + 1] for x in range(0, 16, 2)]
            m.append(sum(1 << (15 - x) for x, c in enumerate(r) if c == '.'))
        out.append('{' + ','.join(map(str, b)) + '},')
        mask.append('{' + ','.join('0x%04X' % x for x in m) + '},')
    out += ['};', 'static const WORD deviconm[NDEVICON][16] = {'] + mask + ['};', '']
    open(path, 'w').write('\n'.join(out))


# ---- Zeichen von AT-DOS fuers Info-Fenster (gui/about.c), 64x64 ------------
# Bildschirm mit "AT" und "DOS" in Blockschrift, je Buchstabe 5x7 Felder
LETTERS = {
    'A': '01110 10001 10001 11111 10001 10001 10001',
    'T': '11111 00100 00100 00100 00100 00100 00100',
    'D': '11110 10001 10001 10001 10001 10001 11110',
    'O': '01110 10001 10001 10001 10001 10001 01110',
    'S': '01111 10000 10000 01110 00001 00001 11110',
}


def logo(path):
    """64x64, 4 Bit: BITMAPINFOHEADER, Farbtabelle, Bild, Maske (Icon-DIB)"""
    p = [[T] * 64 for _ in range(64)]

    def rect(x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                p[y][x] = c

    def text(s, x, y, k, c):
        for ch in s:
            for j, r in enumerate(LETTERS[ch].split()):
                for i, b in enumerate(r):
                    if b == '1':
                        rect(x + i * k, y + j * k, x + i * k + k - 1, y + j * k + k - 1, c)
            x += 6 * k

    rect(1, 1, 62, 53, BLK)                     # Gehaeuse
    rect(2, 2, 61, 52, LGRY)
    rect(2, 2, 61, 2, WHT)
    rect(2, 2, 2, 52, WHT)
    rect(5, 5, 58, 49, BLK)                     # Schirm
    rect(6, 6, 57, 48, DBLU)
    text('AT', 13, 9, 3, YEL)
    text('DOS', 15, 33, 2, WHT)
    rect(24, 54, 39, 57, DGRY)                  # Fuss
    rect(14, 58, 49, 61, BLK)
    rect(15, 59, 48, 60, LGRY)
    b = bytearray(struct.pack('<IiiHHIIiiII', 40, 64, 128, 1, 4, 0, 0, 0, 0, 16, 0))
    for r, g, bl in PAL:
        b += bytes((bl, g, r, 0))
    for r in reversed(p):
        for x in range(0, 64, 2):
            b.append(max(r[x], 0) << 4 | max(r[x + 1], 0))
    for r in reversed(p):
        for x in range(0, 64, 8):
            b.append(sum((r[x + i] < 0) << (7 - i) for i in range(8)))
    out = ['/* von tools/mkicons.py erzeugt */',
           'static const BYTE __far atlogo[%d] = {' % len(b)]
    for i in range(0, len(b), 16):
        out.append('    ' + ', '.join('%d' % v for v in b[i:i + 16]) + ',')
    out.append('};')
    open(path, 'w').write('\n'.join(out) + '\n')


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    for name, f in ICONS.items():
        open(os.path.join(out, name + '.ICO'), 'wb').write(ico(f()))
    devicons(os.path.join(out, 'devicons.h'))
    logo(os.path.join(out, 'atlogo.h'))


if __name__ == '__main__':
    main()
