#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Makrorecorder in QEMU: macrotest.py BUILD [-maus=ps2|usb|tablett] [-uefi]
[weitere QEMU-Schalter]

Zeichnet im Editor auf (Tasten und Maus), spielt mit Tastenkuerzel ab, sichert,
liest eine Datei der 6.x, bricht eine Endlosschleife ab."""
import os, struct, subprocess, sys, time
from guitty import TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]


def makro(name, key, fl, fenster, tasten):
    """Eintrag einer .REC, wie die 6.x ihn schreibt; tasten: (mt, sh, k, x, y, t, win)"""
    k = struct.pack('<41sBHHHH4x', name, fl, key, len(fenster), len(tasten), 0x1234)
    d = b'aus der 6.x'.ljust(256, b'\0')
    for f in fenster:
        d += (struct.pack('<H', len(f)) + f).ljust(128, b'\0')
    return k + d + b''.join(struct.pack('<BBHhhHBx', *t) for t in tasten)


def fuellen(hd):
    q = b'NOTEPAD\0Notepad\0Editor - (Unbenannt)\0'
    t = lambda k, sh=0, w=0: (0, sh, k, 0, 0, w, 0)
    alt = [makro(b'Alt', 0x200 | ord('Y'), 2, [q],
                 [t(0x2341, 1), t(0x1E6C), t(0x1474), t(0x1C0D),    # Alt, Enter
                  t(0x48E0), t(0x4FE0), t(0x0221, 1)]),             # hoch, Ende, !
           makro(b'Endlos', 0x200 | ord('E'), 4, [q], [t(0x2D78, 0, 100)])]
    open('/tmp/alt.rec', 'wb').write(b'ATREC\x1a\1\0' + struct.pack('<HH4x', len(alt), 54)
                                     + b''.join(alt))
    subprocess.run(['mcopy', '-o', '-i', hd + '@@32256', '/tmp/alt.rec', '::ALT.REC'],
                   check=True, env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))


v = Oberflaeche(build, opt, fuellen)
ok = v.ok


def bild(was, sek=6, da=True, fett=None):
    if v.bad > 4:
        sys.exit(v.ende('Makrorecorder'))
    for _ in range(sek * 5):
        b = Bild(v)
        f = b.finde(was, 1, TITEL) if fett else b.finde(was)
        if bool(f) == da:
            return b
        time.sleep(.1)
    ok(0, f'"{was}" ' + ('fehlt im Bild' if da else 'ist noch da'))
    return b


def edit(sek=.3):
    """Fensterinhalt des Editors"""
    time.sleep(sek)
    return Bild(v).fenster(EDIT)


EDIT = 'Editor - Unbenannt'
v.type('display recorder notepad')
v.keys('ret')
bild('Makrorecorder', 10)
v.da(bild(EDIT, 10))
v.beiseite()

# aufzeichnen: Tasten und ein Klick an den Anfang der ersten Zeile
v.keys('alt-m')
v.type('z')
bild('Beschreibung:')
v.type('Gruss')
v.keys('tab')
v.type('q')
v.keys('ret')
bild('Aufnahme')
bild(EDIT, fett=1)
v.type('hallo')
v.keys('ret')
v.type('welt')
x, y = edit() or (0, 0)
v.klick(x + 3, y + 28)
v.type('-')
v.beiseite()
b = bild('Aufnahme')
x, y = b.finde('Aufnahme')
v.klick(x, y - 20)                      # das Symbol beendet die Aufnahme
bild('Makro speichern')
v.keys('ret')
bild('Strg+Q')

# sichern
v.keys('alt-d')
v.type('s')
bild('Dateiname:')
v.type('neu.rec')
v.keys('ret')
bild('neu.rec', fett=1)

# das Fenster steht jetzt woanders; das Makro sucht es
x, y = edit()
v.ziehe(x + 200, y - 9, x + 280, y + 61)
v.keys('ctrl-end', 'ctrl-q')
time.sleep(2)

# Datei der 6.x: Makro mit Kuerzel Strg+Y
b = bild('Makrorecorder')
v.keys('alt-tab')
bild('Strg+Q')
v.keys('alt-d')
v.keys('down', 'ret')
bild('Dateiname:')
v.type('alt.rec')
v.keys('ret')
bild('Strg+E')
v.keys('alt-tab', 'ctrl-end', 'ret', 'ctrl-z')    # deutsch: Y
time.sleep(1.5)

# Endlosschleife: x, bis Strg+Untbr
v.keys('ctrl-end', 'ctrl-e')
time.sleep(1.5)
v.keys('ctrl-pause')
bild('Strg+Untbr')
v.keys('ret')
bild('Strg+Untbr', da=False)
time.sleep(1)

# noch eine Aufnahme, mit Strg+Untbr beendet und verworfen
v.keys('alt-m')
v.type('z')
bild('Beschreibung:')
v.type('weg')
v.keys('ret')
bild('Aufnahme')
bild(EDIT, fett=1)
v.type('y')
v.keys('ctrl-pause')
bild('Makro speichern')
v.keys('alt-v', 'ret')
bild('Makro speichern', da=False)
v.keys('alt-f4')
time.sleep(.5)

# Text des Editors sichern und pruefen
bild(EDIT, fett=1)
v.keys('alt-d')
v.type('s')
bild('Dateiname:')
v.type('text.txt')
v.keys('ret')
bild('text.txt', fett=1)
v.keys('alt-f4')
v.wait('>', 'Ende der Oberflaeche')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')
hol = lambda n: subprocess.run(['mtype', '-i', v.hd + '@@32256', '::' + n], capture_output=True,
                               env=dict(os.environ, MTOOLS_SKIP_CHECK='1')).stdout
t = hol('TEXT.TXT').replace(b'\r', b'')
ok(t.startswith(b'--hallo\nwelthallo\nwelt\nAlt!\nxxx'), f'Text: {t}')
ok(len(t) < 80 and t.strip(b'x').endswith(b'y'), f'Schleife: {t}')
r = hol('NEU.REC')
ok(r[:12] == b'ATREC\x1a\1\0\1\0\x36\0' and r[16:22] == b'Gruss\0', f'NEU.REC: {r[:70]}')
nw, ne = struct.unpack('<HH', r[60:64]) if len(r) > 64 else (0, 0)
ok(len(r) == 16 + 54 + 256 + nw * 128 + ne * 12 and nw == 1, f'NEU.REC: {nw} {ne} {len(r)}')
ok(b'NOTEPAD\0' in r, 'NEU.REC: Fenster')
sys.exit(v.ende('Makrorecorder'))
