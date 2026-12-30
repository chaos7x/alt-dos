#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Programme der Oberflaeche aus der 6.x (Rechner, Solitaer, Zeichentabelle,
Kalender, Task-Manager) in QEMU: apptest.py BUILD [-maus=ps2|usb|tablett] [-uefi]
[weitere QEMU-Schalter]

Bedient wird mit Maus und Tasten, geprueft am Bild und zum Schluss an der Platte."""
import os, subprocess, sys, time
from guitty import TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]
v = Oberflaeche(build, opt)
ok = v.ok


def bild(was=None, fett=None, sek=5):
    if v.bad > 4:                       # der Rest waeren nur Folgen
        sys.exit(v.ende('Programme'))
    for _ in range(sek * 5):
        b = Bild(v)
        if was is None or (b.finde(was, 1, TITEL) if fett else b.finde(was)):
            return b
        time.sleep(.1)
    ok(0, f'"{was}" fehlt im Bild')
    return b


def weg(was, fett=None, sek=5):
    for _ in range(sek * 5):
        b = Bild(v)
        if not (b.finde(was, 1, TITEL) if fett else b.finde(was)):
            return b
        time.sleep(.1)
    ok(0, f'"{was}" ist noch da')
    return b


def knopf(was):
    v.klick(*(bild(was).finde(was) or (1, 1)))


def neu_gleich(was):
    v.beiseite()
    for _ in range(2):                  # die Uhr im Kalender kann weiterspringen
        time.sleep(.3)
        a = Bild(v)
        v.keys('alt-esc')
        time.sleep(.4)
        v.keys('alt-esc')
        time.sleep(.6)
        if a.d == Bild(v).d:
            return
    ok(0, was + ': neu gezeichnet sieht es anders aus')


def start(was, titel):
    v.type('display ' + was)
    v.keys('ret')
    b = bild(titel, 1, 10)
    v.da(b)
    v.beiseite()


def ende(titel):
    v.keys('alt-f4')
    for _ in range(25):                 # zurueck auf dem Textbild
        time.sleep(.2)
        if Bild(v).w < 640 or not Bild(v).finde(titel, 1, TITEL):
            break
    time.sleep(.5)


v.cmd('start cmd', '>')
time.sleep(.5)
v.keys('alt-esc')
time.sleep(.3)

# Rechner: Punkt vor Strich, wissenschaftlich (aendert seine Groesse), Ablage
start('calc', 'Rechner')
v.type('2+3*4')
v.keys('ret')
bild('14')
neu_gleich('Rechner')
knopf('Ansicht')
knopf('Wissenschaftlich')
b = bild('Umkehrung (arcsin ...)')
ok(b.finde('Neugrad') and b.finde('cbrt'), 'Rechner: wissenschaftlich')
neu_gleich('Rechner wissenschaftlich')
v.keys('esc')
v.type('5')
knopf('n!')
bild('120')
knopf('Ansicht')
v.keys('s')
weg('Neugrad')
ende('Rechner')

# Solitaer: Karte aufdecken, zuruecknehmen
start('sol', 'Solitär')
b = bild('Zeit: 0')
x, y = b.fenster('Solitär')
stapel = b.teil(x + 90, y + 28, 72, 96)
v.klick(x + 40, y + 70)
v.beiseite()
b = bild()
ok(b.teil(x + 90, y + 28, 72, 96) != stapel, 'Solitär: keine Karte aufgedeckt')
knopf('Spiel')
bild('Kartenrückseite...')
v.keys('esc', 'esc')
v.keys('ctrl-y')                        # auf der deutschen Tastatur Z
v.beiseite()
time.sleep(.5)
ok(Bild(v).teil(x + 90, y + 28, 72, 96) == stapel, 'Solitär: Strg+Z')
ende('Solitär')

# Zeichentabelle: Zeichen waehlen und kopieren
start('charmap', 'Zeichentabelle')
b = bild('Tastenanschlag:')
x, y = b.fenster('Zeichentabelle')
v.keys('tab')
for spalte, code in (4, 196), (31, 223):        # Ä und ß, Felder von 17 x 19
    v.klick(x + 17 + spalte * 17, y + 143, 2)
    bild(f'Tastenanschlag: Alt+0{code}')
neu_gleich('Zeichentabelle')
ende('Zeichentabelle')

# Kalender: Termine mit Umlaut, sichern, Monat, wieder oeffnen
start('calendar', 'Kalender - Unbenannt')
v.type('zahnarzt um')
v.keys('down')
v.type('b')
v.keys('apostrophe')                    # ä
v.type('cker')
v.beiseite()
bild('bäcker')
v.keys('f9')
bild('Mo')
neu_gleich('Kalender, Monat')
v.keys('f8')
v.keys('alt-d', 's')
b = bild('Abbrechen')
v.type('termine')
v.keys('ret')
bild('Kalender - termine.CAL', 1)
ende('Kalender - termine.CAL')
start('"calendar termine.cal"', 'Kalender - termine.cal')
bild('ahnarzt um')                     # davor steht der Cursor
bild('bäcker')
v.keys('alt-d', 'o')
if not Bild(v).finde('Abbrechen'):
    v.keys('down', 'ret')
bild('termine.cal')
v.keys('esc')
ende('Kalender - termine.cal')

# Schreibprogramm: Formate, Schriftdialog, sichern, wieder oeffnen
start('write', 'Schreibprogramm - Unbenannt')
v.type('normal ')
v.keys('ctrl-f')
v.type('fett ')
v.keys('ctrl-f', 'ctrl-k')
v.type('schräg')
v.keys('ret')
knopf('Zeichen')
v.keys('s')
b = bild('Schriftart', 1)
ok(b.finde('AT Sans') and b.finde('AT Mono'), 'Schriftdialog')
v.type('AT Serif')
v.keys('alt-g')
v.type('24')
v.keys('ret')
weg('Schriftart', 1)
v.type('Gross')
v.keys('shift-left', 'shift-left', 'ctrl-c', 'end', 'ctrl-v', 'ctrl-v', 'ctrl-y')
v.beiseite()
time.sleep(.5)
b = Bild(v)
x, y = b.fenster('Schreibprogramm - Unbenannt')
blatt = b.teil(x + 4, y + 60, 300, 120)
v.keys('ctrl-s')
bild('Dokument speichern', 1)
v.type('c:\\brief.wri')
v.keys('ret')
bild('Schreibprogramm - brief.wri', 1)
ende('Schreibprogramm - brief.wri')
start('"write c:\\brief.wri"', 'Schreibprogramm - brief.wri')
v.keys('ctrl-end')
x, y = Bild(v).fenster('Schreibprogramm - brief.wri')
for _ in range(20):                     # die Schreibmarke blinkt
    time.sleep(.13)
    if Bild(v).teil(x + 4, y + 60, 300, 120) == blatt:
        break
else:
    ok(0, 'Schreibprogramm: geoeffnet sieht es anders aus')
ende('Schreibprogramm - brief.wri')

# Task-Manager: wechseln, schliessen, ein Programm, das haengt
v.type('display clock "wintest haengt" taskmgr')
v.keys('ret')
bild('Prüfbild', sek=10)
for _ in range(3):                      # alle drei starten zugleich; er soll oben liegen
    time.sleep(1)
    b = Bild(v)
    if b.finde('Task-Manager', 1, TITEL[:1]):
        break
    v.keys('alt-tab')
v.da(b)
v.beiseite()
b = bild('Prüfbild')
x, y = b.fenster('Task-Manager')
def zeile(was):
    for _ in range(25):                 # die Liste zeichnet sich gerade neu
        p = [q for q in bild(was).suche(was, 1) if q[1] > y + 50 and q[0] < x + 40]
        if p:
            break
        time.sleep(.2)
    ok(p, f'Task-Manager: {was} fehlt')
    v.klick(p[0][0] + 8, p[0][1] + 8)


bild('Keine Rückmeldung', sek=12)
neu = [q for q in Bild(v).suche('Keine Rückmeldung', 1)]
ok(len(neu) == 1, f'{len(neu)} statt 1 Programm ohne Rueckmeldung')
zeile('Uhr')
knopf('Task beenden')
weg('Uhr')
zeile('Prüfbild')
knopf('Task beenden')
bild('Task beenden', 1)
knopf('Ja')
weg('Prüfbild')
knopf('Prozesse')
b = bild('TASKMGR.EXE')
ok(b.finde('DISPLAY.EXE') and not b.finde('WINTEST.EXE'), 'Task-Manager: Prozesse')
# Menue ganz unten am Bildschirm: es liegt unter dem Zeiger, ein kurzer Rechtsklick waehlt
# trotzdem nichts, erst der naechste Klick
x, y = b.fenster('Task-Manager')
q = b.finde('DISPLAY.EXE')
v.ziehe(x + 80, y - 10, x + 80, y - 10 + v.h - 12 - q[1])
b = bild('DISPLAY.EXE')
q = b.finde('DISPLAY.EXE')
if ok(q and q[1] > v.h - 24, f'Task-Manager: nicht unten, {q}'):
    v.hin(q[0], q[1])
    v.taste(2)
    time.sleep(.5)
    v.taste(0)
    time.sleep(.5)
    ok(Bild(v).finde('Prozess beenden'), 'Kontextmenue unten: gleich gewaehlt')
    v.keys('esc')
    weg('Prozess beenden')
x2, y2 = b.fenster('Task-Manager')
v.ziehe(x2 + 80, y2 - 10, x + 80, y - 10)
bild('TASKMGR.EXE')
v.keys('ctrl-tab')                      # jetzt hat die Liste die Tasten
b = bild('CPU-Auslastung')
ok(b.finde('Speicherauslastung'), 'Task-Manager: Leistung')
v.keys('alt-f4')
v.wait('>', 'Ende der Oberflaeche')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')
os.environ['MTOOLS_SKIP_CHECK'] = '1'
d = subprocess.run(['mtype', '-i', v.hd + '@@32256', '::TERMINE.CAL'],
                   capture_output=True).stdout
w = subprocess.run(['mtype', '-i', v.hd + '@@32256', '::BRIEF.WRI'],
                   capture_output=True).stdout
ok(w[:2] == b'\x31\xbe' and b'normal fett schr\xe4g\r\nGrossss\0' in w, f'BRIEF.WRI: {w[128:200]}')
ok(b'zahnarzt um' in d and b'b\xe4cker' in d, 'TERMINE.CAL')
sys.exit(v.ende('Programme'))
