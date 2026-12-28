#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Anzeigedienst, Fenster und Maus in QEMU: guitest.py BUILD [-maus=ps2|usb|tablett]
[-uefi] [weitere QEMU-Schalter]

Geprueft wird das Bild: das von WINTEST Punkt fuer Punkt (dieselbe Pruefsumme
auf jeder Karte; eine fuer 16 Bit je Punkt), und nach jedem Durcheinander mit Fenstern, ob ein voellig neu
gezeichnetes Bild genauso aussieht."""
import random, re, sys, time, zlib
from guitty import Bild as Bild_, Oberflaeche

build, *opt = sys.argv[1:]
v = Oberflaeche(build, opt)
BILD = 0x1f629667 if v.grob else 0x8c8ca022      # Pruefsumme von WINTEST
ok, hin, taste, ziehe = v.ok, v.hin, v.taste, v.ziehe


def Bild():
    return Bild_(v)


def finde(b, titel):
    return b.fenster(titel)


def neu_gleich(was):
    """alles neu zeichnen lassen (andere Sitzung und zurueck): kein Unterschied"""
    hin(W - 5, H - 5)
    a = Bild()
    for _ in range(20):                 # die Programme zeichnen vielleicht noch
        time.sleep(.25)
        c, a = a, Bild()
        if c.d == a.d:
            break
    v.keys('alt-esc')
    time.sleep(.5)
    v.keys('alt-esc')
    time.sleep(.7)
    b = Bild()
    ok(a.d == b.d, was + ': neu gezeichnet sieht es anders aus')


v.cmd('start cmd', '>')
time.sleep(.5)
v.keys('alt-esc')
time.sleep(.3)
v.cmd('display wintest term', r'WINTEST Bild')
time.sleep(1.5)
b = v.da()
W, H = v.w, v.h
ok(v.uefi or (W, H) == (1024, 768), f'Aufloesung {W} x {H}')
p = finde(b, 'Prüfbild')
t = finde(b, 'CMD')
if ok(p and t, 'Fenster fehlen'):
    hin(W - 5, H - 5)
    v.keys('alt-tab')
    time.sleep(.5)
    b = Bild()
    p = finde(b, 'Prüfbild')
    summe = zlib.crc32(b.teil(*p, 480, 360))
    ok(summe == BILD, f'WINTEST: Bild {summe:#x} statt {BILD:#x}')
    v.keys('k')
    v.wait('WINTEST Bild', 'Taste K')
    time.sleep(.4)
    ok(zlib.crc32(Bild().teil(*p, 480, 360)) == BILD, 'WINTEST: Bild mit DM_COPY')

# verschieben: ueber den Rand hinaus und zurueck
b0 = b
ziehe(p[0] + 100, p[1] - 10, p[0] + 400, p[1] + 200)
p = (p[0] + 300, p[1] + 210)
b = Bild()
ok(finde(b, 'Prüfbild') == p, f'Verschieben: {finde(b, "Prüfbild")} statt {p}')
hin(W - 5, H - 5)
b = Bild()
ok(zlib.crc32(b.teil(*p, 480, 360)) == BILD, 'Bild nach dem Verschieben')
neu_gleich('Verschoben')
ziehe(p[0] + 100, p[1] - 10, W - 60, H - 40)
ok(Bild().p(W - 10, H - 34) == v.farbe((0, 0, 128)), 'ueber den Rand')
ziehe(W - 60, H - 40, p[0] + 100, p[1] - 10)
time.sleep(.5)
hin(W - 5, H - 5)
b = Bild()
ok(zlib.crc32(b.teil(*p, 480, 360)) == BILD, 'Bild nach dem Weg ueber den Rand')

# tippen im Fenster, dabei rollt es; ein Klick holt es nach vorn
t = finde(b, 'CMD')
hin(t[0] + 20, t[1] + 30)
taste(1)
taste(0)
v.cmd('clock', '.')
time.sleep(1.5)
b = Bild()
u = finde(b, 'Uhr')
if ok(u, 'Uhr fehlt'):
    ziehe(u[0] + 50, u[1] - 10, 400, 100)
    u = (u[0] + 400 - u[0] - 50, u[1] + 100 - u[1] + 10)
    ok(finde(Bild(), 'Uhr') == u, 'Uhr verschieben')
    # unten rechts groesser ziehen, dann Doppelklick auf den Titel
    ziehe(u[0] + 202, u[1] + 222, u[0] + 332, u[1] + 382)
    time.sleep(.5)
    b = Bild()
    ok(b.p(u[0] + 325, u[1] + 375) == v.farbe((192,) * 3) and b.p(u[0] + 335, u[1]) == (0, 0, 0),
       'Uhr vergroessern')
    hin(u[0] + 60, u[1] - 10)
    for i in 1, 0, 1, 0:
        v.s.sendall(f'mouse_button {i}\n'.encode())
        time.sleep(.05)
    time.sleep(1)
    b = Bild()
    ok(finde(b, 'Uhr') == (0, 20) and b.p(20, H - 40) == v.farbe((192,) * 3), 'Uhr als Vollbild')
    hin(W - 10, 10)                 # derselbe Knopf stellt es zurueck
    taste(1)
    taste(0)
    time.sleep(1)
    ok(finde(Bild(), 'Uhr') == u, 'Uhr zurueck')
    f = finde(Bild(), 'Uhr') or u       # Systemmenue: ein Klick zeigt es, zwei schliessen
    v.klick(f[0] + 9, f[1] - 10)
    ok(Bild().finde('Schließen'), 'Systemmenue')
    v.keys('esc')
    time.sleep(.6)
    v.klick(f[0] + 9, f[1] - 10, 2)
    v.wait('>', 'Uhr schliessen')
v.cmd('dir c:\\dos', 'frei(.|\n)*>')
v.cmd('ps -e', 'DISPLAY(.|\n)*>')
time.sleep(.5)
b = Bild()
t = finde(b, 'CMD')
ok(t and '\\>' in ''.join(b.text(t[0], t[1] + 16 * k, 20) for k in range(25)),
   'Text im Fenster')
neu_gleich('Text')

# Unsinn von Programmen
v.cmd('start wintest falsch', 'WINTEST FALSCH fertig', sek=40)
time.sleep(1)
v.keys('alt-f4')
time.sleep(.5)
v.cmd('ver', 'Build(.|\n)*>', 'nach WINTEST FALSCH')
neu_gleich('nach WINTEST FALSCH')


# alles schliessen: der Text der Sitzung steht wieder da
def zu(n):
    for i in range(n):
        v.keys('alt-f4')
        time.sleep(.5)
    v.wait('>', 'Ende des Anzeigedienstes')
    time.sleep(.7)
    v.sieht(r'C:\\>[^\n]*\n(.*\n)*.*Alt\+Esc', 'Text nach dem Ende')
zu(2)

# die Fensterbibliothek (gui/): Dialog, Fenster im Fenster, Thread
v.type('display ctltest')
v.keys('ret')
time.sleep(1.5)
v.da()
v.keys('ctrl-n', 'f2')
time.sleep(.6)
b = Bild()
ok(all(b.finde(x) for x in ('Bedienelemente', 'Schwarz', 'Häkchen')), 'CTLTEST: Dialog')
neu_gleich('CTLTEST: Dialog')
v.type('Neuer Name')
v.keys('ret')
time.sleep(.4)
ok(Bild().finde('Neuer Name'), 'CTLTEST: Text aus dem Dialog')
v.keys('alt-d', 't')
time.sleep(2)
ok(Bild().finde('Thread 20'), 'CTLTEST: Nebenthread')
v.keys('alt-f', 'u')
time.sleep(.7)
ok(Bild().finde('Fenster 2'), 'CTLTEST: zweites Fenster')
neu_gleich('CTLTEST: untereinander')
zu(1)

# viele Fenster durcheinander, zum Teil ausserhalb und verdeckt
klein = '' if v.uefi else '800x600 '
v.cmd('display ' + klein + 'wintest wintest term wintest clock', 'WINTEST Bild')
time.sleep(2)
b = v.da()
W, H = v.w, v.h
ok(v.uefi or W == 800, '800 x 600')
v.keys('alt-f4')                        # die Uhr liefe beim Vergleich weiter
zufall = random.Random(7)
for r in range(3):
    for i in range(12):
        ziehe(zufall.randrange(W), zufall.randrange(H), zufall.randrange(W),
              zufall.randrange(H))
        if i & 1:
            v.keys('alt-tab')
    neu_gleich(f'Durcheinander {r}')

# der Dienst wird von aussen beendet: Text zurueck, und er startet wieder
v.keys('alt-esc')
time.sleep(.5)
v.cmd('kill display', '>')
time.sleep(1)
v.keys('alt-esc')
time.sleep(.7)
# die Karte steht noch im Grafikmodus, der Kernel zeigt den Text darin
ok(re.search(r'>', v.punkte(v.T + '/b')), 'Text nach KILL')
v.cmd('ps -e', r'CMD(.|\n)*>')
v.type('display term clock')
v.keys('ret')
time.sleep(2.5)
b = Bild()
ok(finde(b, 'Uhr') and finde(b, 'CMD'), 'Start nach KILL')
zu(2)
sys.exit(v.ende('GUI'))
