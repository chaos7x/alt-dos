#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Programm-Manager in QEMU mit Maus und Tasten bedienen: pmtest.py BUILD
[-maus=ps2|usb|tablett] [-uefi] [weitere QEMU-Schalter]

Gelesen wird das Bild (Text in der Schrift der Oberflaeche), am Ende ATPROG.INI
und die Platte."""
import sys, time
from guitty import TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]
v = Oberflaeche(build, opt)
ok = v.ok


def bild(was=None, fett=None, sek=5):
    """Bild, sobald der Text was darin steht; fett=1: als Titel"""
    for _ in range(sek * 5):
        b = Bild(v)
        if was is None or (b.finde(was, 1, TITEL) if fett else b.finde(was)):
            return b
        time.sleep(.1)
    ok(0, f'"{was}" fehlt im Bild')
    return b


def weg(titel):
    for _ in range(25):
        if not Bild(v).fenster(titel):
            return
        time.sleep(.1)
    ok(0, f'Fenster "{titel}" ist noch da')


def neu_gleich(was):
    """andere Sitzung und zurueck: das neu gezeichnete Bild ist dasselbe"""
    v.beiseite()
    time.sleep(.2)
    a = Bild(v)
    v.keys('alt-esc')
    time.sleep(.4)
    v.keys('alt-esc')
    time.sleep(.6)
    ok(a.d == Bild(v).d, was + ': neu gezeichnet sieht es anders aus')


def gui():
    v.type('gui')
    v.keys('ret')
    time.sleep(1)
    b = bild('Zubehör', 1)
    ok(b.fenster('Programm-Manager'), 'Programm-Manager fehlt')
    return b


v.cmd('start cmd', '>')
time.sleep(.5)
v.keys('alt-esc')
time.sleep(.3)
b = v.da(gui())
ok(all(b.finde(x) for x in ('Befehlszeile', 'Editor', 'Task-Manager', 'Uhr',
                            'Autostart', 'Verwaltung')), 'Symbole fehlen')
neu_gleich('Anfang')

# Menues: Maus, Pfeile, Alt allein; danach sieht alles aus wie vorher
v.beiseite()
b0 = Bild(v)
v.klick(*b0.finde('Datei', 1))
b = bild('Ausführen...')
neu_gleich('Menue')
v.keys('right')
bild('Beim Start verkleinern' if b.finde('Beim Start verkleinern') else 'Fenster')
v.keys('esc', 'esc', 'esc')
v.keys('alt')
time.sleep(.2)
v.keys('down')
bild('Eigenschaften...')
v.keys('esc', 'esc')
v.beiseite()
time.sleep(.3)
ok(Bild(v).d == b0.d, 'Bild nach den Menues')

# das andere Aussehen und zurueck
v.keys('alt-o', '2')
time.sleep(1)
f = Bild(v).fenster('Programm-Manager')
ok(f and Bild(v).p(5, 5) == (58, 110, 165), 'Aussehen AT-DOS')
neu_gleich('Aussehen AT-DOS')
v.keys('alt-o', '1')
time.sleep(1)
ok(Bild(v).d == b0.d, 'zurueck zum Aussehen NT 3.51')

# Programme starten: mit eigenem Fenster und im Textfenster
v.klick(*b0.finde('Uhr'), 2)
b = bild('Uhr', 1)
ok(b.fenster('Uhr', True), 'Uhr nicht vorn')
v.keys('alt-f4')
weg('Uhr')
v.klick(*b0.finde('Speicher'), 2)
v.wait('Konventionell', 'MEM im Fenster')
bild('Speicher - fertig, weiter mit einer Taste', 1)
v.keys('spc')
weg('Speicher - fertig, weiter mit einer Taste')

# neues Programm ueber Dialoge, starten, loeschen
v.keys('alt-d', 'n')
bild('Gruppe')
v.keys('ret')
bild('Beschreibung:')
v.type('Mein Befehl')
v.keys('tab')
v.type('cmd /c echo Hallo aus der Oberflaeche')
v.keys('ret')
bild('Mein Befehl')
v.keys('ret')
v.wait('Hallo aus', 'eigener Befehl')
bild('Mein Befehl - fertig, weiter mit einer Taste', 1)
v.keys('spc')
weg('Mein Befehl - fertig, weiter mit einer Taste')
v.keys('delete')
bild('Dieses Programm aus der Gruppe nehmen?')
v.keys('ret')
time.sleep(.4)
ok(not Bild(v).finde('Mein Befehl'), 'Loeschen')

# neue Gruppe, ein Symbol hineinziehen
v.keys('alt-d', 'n')
bild('Gruppe')
v.keys('up', 'ret')
bild('Name:')
v.type('Eigene')
v.keys('ret')
b = bild('Eigene', 1)
g = b.finde('Eigene', 1, TITEL)
v.ziehe(*g, 760, 480)
b = bild('Eigene', 1)
g = b.finde('Eigene', 1, TITEL)
ok(abs(g[0] - 760) < 3 and abs(g[1] - 480) < 3, f'Gruppe verschieben: {g}')
v.ziehe(*b.finde('Editor'), g[0] + 20, g[1] + 60)
b = Bild(v)
e = b.finde('Editor')
ok(e and e[1] > g[1], f'Symbol in die Gruppe ziehen: {e}')
neu_gleich('Gruppen')

# Symbole verschieben: Gruppen immer, Programme ohne "Automatisch anordnen"
def bei(was, x, y, w=3):
    p = Bild(v).finde(was)
    ok(p and abs(p[0] - x) <= w and abs(p[1] - y) <= w, f'"{was}" liegt bei {p}, nicht {x},{y}')
    return p or (x, y)


b = Bild(v)
p, q = b.finde('Verwaltung'), b.finde('Autostart')
x, y = p[0] + 260, p[1] - 60
v.ziehe(p[0], p[1], x, y)
bei('Verwaltung', x, y)
bei('Autostart', *q)
neu_gleich('Gruppensymbol')
v.keys('alt-f', 's')                    # Symbole anordnen
time.sleep(.3)
bei('Verwaltung', *p)
v.ziehe(p[0], p[1], x, y)
v.klick(*Bild(v).finde('Editor'))
v.beiseite()
v.keys('alt-o', 'a')
time.sleep(.3)
e = bild('Editor').finde('Editor')
v.ziehe(e[0], e[1], e[0] + 130, e[1] + 20)
e = bei('Editor', e[0] + 130, e[1] + 20)
neu_gleich('Programmsymbol')

# Programm-Manager als Symbol und zurueck, Vollbild
f = b.fenster('Programm-Manager')
v.klick(f[0] + v.w * 7 // 8 - 37, f[1] - 10)
weg('Programm-Manager')
b = bild()
v.ziehe(40, v.h - 56, 300, 300)         # auch auf dem Grund laesst es sich ziehen
neu_gleich('Symbol auf dem Grund')
v.klick(300, 300, 2)
b = bild('Eigene', 1)
ok(b.fenster('Programm-Manager', True), 'vom Symbol zurueck')
v.klick(f[0] + 100, f[1] - 10, 2)
time.sleep(.5)
b = Bild(v)
ok(b.fenster('Programm-Manager') == (0, 20), 'Vollbild')
neu_gleich('Vollbild')

# eine Befehlszeile, in der noch etwas laeuft, fragt vor dem Schliessen
v.klick(*b.finde('Befehlszeile'), 2)
bild('CMD' if not Bild(v).fenster('Befehlszeile') else 'Befehlszeile', 1)
v.wait('>', 'CMD im Fenster')
v.cmd('cmd', '>')
v.keys('alt-f4')
time.sleep(.6)
b = Bild(v)
if ok(b.finde('Nein'), 'keine Frage vor dem Schliessen'):
    v.klick(*b.finde('Nein'))
    v.cmd('ver', 'Build(.|\n)*>', 'CMD nach dem Nein')
    v.cmd('exit', '>')
v.type('exit')
v.keys('ret')
time.sleep(.8)

# zur Textoberflaeche: alles gemerkt
v.beiseite()
v.keys('alt-f4')
bild('Zurück zur Textoberfläche')
v.keys('ret')
v.wait('>', 'Ende der Oberflaeche')
time.sleep(.5)
v.cmd('type c:\\dos\\atprog.ini', r'6=Eigene\|(.|\n)*Editor\|NOTEPAD.EXE\|\|0\|\|0\|0\|\d+\|\d+\n(.|\n)*>')
b = gui()
ok(b.fenster('Programm-Manager') and b.finde('Eigene', 1, TITEL), 'gemerkte Gruppen')

# ausschalten aus der Oberflaeche
v.beiseite()
v.keys('alt-f4')
bild('Rechner ausschalten')
v.keys('down')
time.sleep(.3)
neu_gleich('Dialog')
v.keys('ret')
v.aus([v.hd], 'Ausschalten aus der Oberflaeche')
sys.exit(v.ende('PROGMAN'))
