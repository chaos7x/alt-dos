#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Hilfe in QEMU: helptest.py BUILD [-maus=ps2|usb|tablett] [-uefi] [weitere QEMU-Schalter]

F1 in jedem Programm muss die richtige Seite zeigen. Danach Verweise, Popup, Suchen,
Zurueck, Blaettern, Kopieren, Drucken und ein zweiter Auftrag an die laufende Hilfe,
zum Schluss dasselbe auf Englisch."""
import os, sys, tempfile, time
from guitty import TITEL, WEISS, Bild, Oberflaeche

GRUEN = ((bytes([0, 128, 0]), WEISS),)
HILFE = 'Hilfe zu AT-DOS'
# Programm, sein Titel, was fett oder normal nur auf seiner Seite steht
SEITEN = [('notepad', 'Editor - Unbenannt', 'Strg+F, F3'),
          ('winfile', 'Datei-Manager', 'Strg+Laufwerksbuchstabe'),
          ('write', 'Schreibprogramm', 'Strg+Eingabe'),
          ('calendar', 'Kalender', 'Strg+Bild auf, Strg+Bild ab'),
          ('calc', 'Rechner', 'Strg+P, Strg+L'),
          ('charmap', 'Zeichentabelle', 'Wählen Sie oben die Schriftart.'),
          ('sol', 'Solitär', 'Klick auf den Stapel, Leertaste'),
          ('taskmgr', 'Task-Manager', 'zum Programm wechseln'),
          ('printman', 'Druck-Manager', 'Anhalten, Fortsetzen'),
          ('control', 'Systemsteuerung', 'Schreibweise von Datum, Zahlen und Währung')]

build, *opt = sys.argv[1:]
LPT = tempfile.mkdtemp() + '/lpt'
v = Oberflaeche(build, opt + ['-parallel', f'file:{LPT}'])


def warte(f, was, sek=8):
    if v.bad > 4:                       # der Rest waeren nur Folgen
        sys.exit(v.ende('Hilfe'))
    bis = time.time() + sek
    while True:
        b = Bild(v)
        r = f(b)
        if r or time.time() > bis:
            return r if v.ok(r, was) else None
        time.sleep(.1)


def da(was, sek=8, fett=None):
    return warte(lambda b: b.finde(was, fett), f'"{was}" fehlt', sek)


def titel(was, sek=15):
    b = warte(lambda b: b.finde(was, 1, TITEL) and b, f'Fenster "{was}" fehlt', sek)
    if b:
        v.da(b)
        v.beiseite()


def gruen(was):
    p = warte(lambda b: b.finde(was, None, GRUEN), f'Verweis "{was}" fehlt')
    v.klick(*(p or (1, 1)))
    v.beiseite()


def start(was, tit):
    v.type('display ' + was)
    v.keys('ret')
    titel(tit)


def zu(n=1):
    for _ in range(n):
        v.keys('alt-f4')
        time.sleep(.5)
    for _ in range(30):                 # zurueck auf dem Textbild
        if Bild(v).w < 800 and Bild(v).h < 480:
            break
        time.sleep(.1)
    time.sleep(.4)


for prog, tit, soll in SEITEN:
    start(prog, tit)
    v.keys('f1')
    warte(lambda b: b.finde(HILFE, 1, TITEL) and b.finde(soll), f'{prog}: "{soll}" fehlt', 15)
    zu(2)

# --- die laufende Hilfe bekommt den zweiten Auftrag
start('progman', 'Programm-Manager')
v.keys('f1')
da('Strg+F6, Strg+Tab', 15)
v.keys('alt-tab')
time.sleep(.5)
v.keys('alt-h')
time.sleep(.3)
v.type('h')
da('Bild auf, Bild ab')
gruen('kurze Erklärung')
da('So sieht eine kurze Erklärung aus.')
v.keys('esc')
warte(lambda b: not b.finde('So sieht eine kurze Erklärung aus.'), 'Popup bleibt stehen')
v.type('i')                             # Inhalt
da('wartende Druckaufträge')
gruen('Druck-Manager')
da('Anhalten, Fortsetzen')
v.type('>')                             # Task-Manager
da('zum Programm wechseln')
v.type('<')
da('Anhalten, Fortsetzen')
v.type('z')
da('zum Programm wechseln')
v.type('s')
da('Geben Sie ein Wort ein')
v.type('drucker')
time.sleep(.3)
v.keys('ret')
da('Systemsteuerung')
v.keys('ret')
da('Schreibweise von Datum, Zahlen und Währung')
v.beiseite()                            # neu gezeichnet dasselbe Bild?
time.sleep(.3)
a = Bild(v)
v.keys('alt-esc')
time.sleep(.5)
v.keys('alt-esc')
time.sleep(1)
v.ok(a.d == Bild(v).d, 'neu gezeichnet sieht es anders aus')
v.keys('ctrl-c')
time.sleep(.3)
v.keys('alt-d')                         # Thema drucken
time.sleep(.3)
v.type('d')
time.sleep(3)
v.ok(Bild(v).finde(HILFE, 1, TITEL), 'nach dem Drucken ist die Hilfe weg')
v.keys('alt-f4')
warte(lambda b: not b.finde(HILFE, 1, TITEL), 'Hilfe schliesst nicht')
v.keys('alt-d')                         # kopiert? Der Editor zeigt es
time.sleep(.3)
v.type('a')
da('Befehlszeile:')
v.type('notepad')
v.keys('ret')
titel('Editor - Unbenannt')
v.keys('ctrl-v')
time.sleep(.5)
v.keys('ctrl-home')
e = warte(lambda b: b.fenster('Editor - Unbenannt *'), 'nichts eingefügt') or (0, 0)
z = Bild(v).text(e[0] + 4, e[1] + 19 + 3 * 16, 70)
v.ok(z == 'Jedes Symbol öffnet einen Bereich. Die meisten Änderungen gelten sofor'[:70], 'kopiert: ' + z)
v.keys('alt-f4')
time.sleep(.5)
v.type('n')
warte(lambda b: not b.finde('Editor - Unbenannt', 1, TITEL), 'Editor schliesst nicht')
v.keys('alt-f4')
da('Zurück zur Textoberfläche')
v.keys('ret')
time.sleep(2)

# --- auf Englisch
v.cmd('set LANG=EN', '>')
start('notepad', 'Editor - Unbenannt')
v.keys('f1')
warte(lambda b: b.finde('AT-DOS Help', 1, TITEL) and b.finde('Ctrl+F, F3'), 'englische Hilfe fehlt', 15)
zu(2)
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')
n = os.path.getsize(LPT)
v.ok(n > 5000, f'gedruckt: {n} Byte')
sys.exit(v.ende('Hilfe'))
