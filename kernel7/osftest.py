#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Minesweeper, Reversi, Paintbrush und Kartei (osfree/) in QEMU:
osftest.py BUILD [-maus=ps2|usb|tablett] [-uefi] [weitere QEMU-Schalter]

Spielen, zeichnen, Karten schreiben, speichern, wieder laden; zuletzt sieht
der Baurechner die gespeicherten Dateien an (BMP mit eigenem Leser)."""
import os, struct, subprocess, sys, time
from guitty import TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]
HD = '@@' + str(63 * 512)


def mtools(*a):
    subprocess.run(a, check=True, capture_output=True)


def fuellen(hd):
    """FOTO.BMP: 60 x 40 in 24 Bit, links rot, rechts blau"""
    z = (b'\0\0\xff' * 30 + b'\xff\0\0' * 30) * 40
    f = f'/tmp/foto{os.getpid()}.bmp'
    with open(f, 'wb') as o:
        o.write(b'BM' + struct.pack('<IIIIIIHHIIIIII', 54 + len(z), 0, 54, 40, 60, 40, 1, 24,
                                    0, len(z), 0, 0, 0, 0) + z)
    mtools('mcopy', '-o', '-i', hd + HD, f, '::FOTO.BMP')
    os.remove(f)


v = Oberflaeche(build, opt, fuellen)
ok = v.ok


def warte(f, was, sek=8):
    if v.bad > 4:                       # der Rest waeren nur Folgen
        sys.exit(v.ende('Spiele und Zubehör'))
    bis = time.time() + sek
    while True:
        b = Bild(v)
        r = f(b)
        if r or time.time() > bis:
            ok(r, was)
            return b, r or (0, 0)
        time.sleep(.1)


def da(was, sek=8):
    return warte(lambda b: b.finde(was), f'"{was}" fehlt', sek)


def fenster(was, sek=8):
    return warte(lambda b: b.fenster(was, True), f'Fenster "{was}" fehlt', sek)


def punkt(x, y, c, was, sek=8):
    return warte(lambda b: b.p(x, y) == v.farbe(c), was, sek)


def starte(was, titel):
    v.keys('alt-d', 'a')
    fenster('Ausführen')
    v.type(was)
    v.keys('ret')
    return fenster(titel, 15)


def schliesse(titel):
    v.keys('alt-f4')
    warte(lambda b: not b.finde(titel, 1, TITEL), f'{titel} schliesst nicht')
    fenster('Programm-Manager')


v.type('display progman')
v.keys('ret')
b, _ = fenster('Programm-Manager', 20)
v.da(b)
v.beiseite()

# Minesweeper: Feld aufdecken, neu, Groesse aendern (steht beim naechsten Mal noch)
starte('winmine', 'Minesweeper')
v.keys('alt-s', 'a')
time.sleep(.5)
b, (x, y) = fenster('Minesweeper')
feld = lambda b: b.teil(x, y + 40, 150, 160)
leer = feld(b)
v.klick(x + 70, y + 110)
v.beiseite()
warte(lambda b: feld(b) != leer, 'Minesweeper: Klick ohne Wirkung')
v.keys('f2')
warte(lambda b: feld(b) == leer, 'Minesweeper: F2 raeumt nicht auf')
v.keys('alt-s', 'd')
fenster('Benutzerdefiniert')
v.type('12')
v.keys('ret')
time.sleep(.5)
b, (x, y) = fenster('Minesweeper')
hoch = feld(b)
ok(hoch != leer, 'Minesweeper: Groesse unveraendert')
v.keys('alt-s', 'y')                    # Z, deutsche Tastatur
fenster('Bestzeiten')
v.keys('esc')
fenster('Minesweeper')
schliesse('Minesweeper')
starte('winmine', 'Minesweeper')
warte(lambda b: b.fenster('Minesweeper') == (x, y) and feld(b) == hoch,
      'Minesweeper: Groesse oder Platz vergessen')
schliesse('Minesweeper')

# Reversi: ein Zug, der Computer antwortet
b, (x, y) = starte('reversi', 'Reversi')
ROT, BLAU = (255, 0, 0), (0, 0, 255)
steine = lambda b, c: sum(b.p(x + 60 + i * 40, y + 70 + k * 35) == v.farbe(c)
                          for i in range(8) for k in range(8))
b, _ = warte(lambda b: steine(b, BLAU) == 2 and steine(b, ROT) == 2, 'Reversi: Anfang')
v.klick(x + 60 + 2 * 40, y + 70 + 3 * 35, warte=1)
v.beiseite()
warte(lambda b: steine(b, BLAU) == 3 and steine(b, ROT) == 3, 'Reversi: Zug und Antwort', 20)
v.keys('ctrl-n')
warte(lambda b: steine(b, BLAU) == 2 and steine(b, ROT) == 2, 'Reversi: neues Spiel')
schliesse('Reversi')

# Paintbrush
b, (x, y) = starte('pbrush', 'Paintbrush')
SCHWARZ, WEISS = (0, 0, 0), (255, 255, 255)
def flaeche(b):                         # erst, wenn sie ganz gezeichnet ist
    return next(((px, py) for py in range(y + 21, y + 60) for px in range(x + 78, x + 110)
                 if b.p(px, py) == WEISS and b.p(px - 1, py) != WEISS and b.p(px, py - 1) != WEISS and
                 b.p(px + 380, py) == b.p(px, py + 290) == b.p(px + 380, py + 290) == WEISS), None)
_, (wx, wy) = warte(flaeche, 'Paintbrush: keine Zeichenflaeche')
WZ = {'fuellen': (x + 57, y + 79), 'rechteck': (x + 20, y + 256)}
v.klick(*WZ['rechteck'])
v.ziehe(wx + 50, wy + 30, wx + 150, wy + 90)
punkt(wx + 100, wy + 30, SCHWARZ, 'Paintbrush: kein Rechteck')
v.klick(*WZ['fuellen'])
v.klick(wx + 100, wy + 60)
v.beiseite()
punkt(wx + 60, wy + 40, SCHWARZ, 'Paintbrush: nicht gefuellt')
punkt(wx + 40, wy + 40, WEISS, 'Paintbrush: Farbe laeuft aus')
v.keys('ctrl-s')
fenster('Speichern unter')
v.type('bild')
v.keys('ret')
da('Paintbrush - bild.BMP')
v.keys('ctrl-o')
fenster('Öffnen')
v.type('foto.bmp')
v.keys('ret')
da('Paintbrush - FOTO.BMP')
punkt(wx + 10, wy + 20, ROT, 'Paintbrush: Foto links nicht rot')
punkt(wx + 50, wy + 20, BLAU, 'Paintbrush: Foto rechts nicht blau')
v.keys('alt-i', 'w')                    # waagerecht spiegeln
punkt(wx + 10, wy + 20, BLAU, 'Paintbrush: nicht gespiegelt')
v.keys('ctrl-a', 'ctrl-c', 'esc')
time.sleep(.5)
v.keys('ctrl-s')
time.sleep(1.5)
if Bild(v).finde('Speichern unter', 1, TITEL):
    v.keys('ret')
    time.sleep(1)
v.keys('ctrl-o')
fenster('Öffnen')
v.type('bild.bmp')
v.keys('ret')
da('Paintbrush - BILD.BMP')
punkt(wx + 60, wy + 40, SCHWARZ, 'Paintbrush: BILD.BMP kommt anders zurueck')
# Strg+A, waehrend es noch fuellt: der Zustand von Strg gehoert zur Taste
v.klick(*WZ['fuellen'])
v.hin(wx + 200, wy + 150)
v.s.sendall(b'mouse_button 1\nmouse_button 0\nsendkey ctrl-a 1\n')
time.sleep(1.5)
v.keys('delete')
v.beiseite()
punkt(wx + 60, wy + 40, WEISS, 'Paintbrush: Strg+A waehrend des Fuellens verloren')
v.keys('ctrl-y')                        # Z, deutsche Tastatur
v.keys('alt-f4')
time.sleep(1)
if not Bild(v).fenster('Programm-Manager', True):
    v.keys('alt-n')
fenster('Programm-Manager')

# das Foto kam in die Zwischenablage: in ein neues Paintbrush und ins Schreibprogramm
ox, oy = x, y
b, (x, y) = starte('pbrush', 'Paintbrush')
wx, wy = wx + x - ox, wy + y - oy
v.keys('ctrl-v')
punkt(wx + 10, wy + 20, BLAU, 'Paintbrush: Bild nicht eingefuegt')
punkt(wx + 50, wy + 20, ROT, 'Paintbrush: Bild nicht eingefuegt')
v.keys('alt-f4')
time.sleep(1)
if not Bild(v).fenster('Programm-Manager', True):
    v.keys('alt-n')                     # nicht speichern
fenster('Programm-Manager')
b, (x, y) = starte('write', 'Schreibprogramm')
rot = lambda b: sum(b.teil(x, y + 40 + k, 400, 1).count(bytes(v.farbe(ROT)) * 20) for k in range(120))
ok(not rot(b), 'Schreibprogramm: schon rot')
v.keys('ctrl-v')
warte(lambda b: rot(b) >= 30, 'Schreibprogramm: Bild nicht eingefuegt')
soll = rot(Bild(v))
v.type('x')
v.keys('shift-left', 'ctrl-c')          # Text verdraengt das Bild
v.keys('ctrl-v', 'ctrl-v')
time.sleep(.5)
ok(rot(Bild(v)) == soll, 'Schreibprogramm: Text verdraengt das Bild nicht')
v.keys('alt-f4')
time.sleep(1)
if not Bild(v).fenster('Programm-Manager', True):
    v.keys('alt-n')
fenster('Programm-Manager')

# eine Datei statt eines Programms: .BMP und .CRD finden ihres
starte('foto.bmp', 'Paintbrush - FOTO.BMP')
schliesse('Paintbrush - FOTO.BMP')

# Kartei
starte('cardfile', 'Kartei - (unbenannt)')
v.type('Milch')
v.keys('ret')
v.type('und Brot')
v.keys('f7')
fenster('Karte hinzufügen')
v.type('Zucker')
v.keys('ret')
fenster('Kartei - (unbenannt)')
v.type('zwei Pfund')
v.keys('ctrl-s')
fenster('Speichern unter')
v.type('liste')
v.keys('ret')
da('Kartei - liste.CRD')
b = Bild(v)
for t in 'Zucker', 'zwei Pfund':
    ok(b.finde(t), f'Kartei: "{t}" fehlt')
v.keys('ctrl-n')
warte(lambda b: not b.finde('zwei Pfund'), 'Kartei: nicht leer')
v.keys('ctrl-o')
fenster('Öffnen')
v.type('liste.crd')
v.keys('ret')
da('Kartei - liste.crd')
warte(lambda b: b.finde('zwei Pfund') or b.finde('und Brot'), 'Kartei: Karten fehlen')
schliesse('Kartei - liste.crd')
starte('liste.crd', 'Kartei - liste.crd')
da('und Brot')
schliesse('Kartei - liste.crd')

v.keys('alt-f4')                        # Oberflaeche beenden
time.sleep(1)
v.keys('ret')
v.wait('C:', 'zurueck zum Text')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')

T = v.T + '/raus'
os.mkdir(T)
mtools('mcopy', '-n', '-i', v.hd + HD, '::BILD.BMP', '::FOTO.BMP', '::LISTE.CRD', T)


def bmp(n):
    """Funktion (x, y) -> Farbe, dazu Breite und Hoehe"""
    d = open(T + '/' + n, 'rb').read()
    lang, _, ab, kopf, w, h, _, bit = struct.unpack_from('<IIIIIIHH', d, 2)
    ok(lang == len(d), f'{n}: {len(d)} statt {lang} Byte')
    zeile = (w * bit + 31) // 32 * 4
    def p(x, y):
        a = ab + (h - 1 - y) * zeile
        if bit == 24:
            return tuple(d[a + 3 * x:a + 3 * x + 3][::-1])
        i = d[a + x * bit // 8] >> (8 - bit - x * bit % 8) & (1 << bit) - 1
        return tuple(d[14 + kopf + 4 * i:][:3][::-1])
    return p, w, h


p, w, h = bmp('BILD.BMP')
ok(p(60, 40) == SCHWARZ and p(40, 40) == WEISS and p(160, 40) == WEISS, 'BILD.BMP: anderes Bild')
p, w, h = bmp('FOTO.BMP')
ok((w, h) == (60, 40) and p(10, 20) == BLAU and p(50, 20) == ROT, 'FOTO.BMP: anderes Bild')
d = open(T + '/LISTE.CRD', 'rb').read()
ok(d[:3] == b'MGC' and struct.unpack_from('<H', d, 3)[0] == 2, 'LISTE.CRD: keine zwei Karten')
ok(b'Milch\r\nund Brot' in d and b'Zucker' in d, 'LISTE.CRD: Text fehlt')
sys.exit(v.ende('Spiele und Zubehör'))
