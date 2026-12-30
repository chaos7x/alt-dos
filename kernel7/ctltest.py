#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Systemsteuerung und Bildschirmschoner in QEMU: ctltest.py BUILD
[-maus=ps2|usb|tablett] [-uefi] [weitere QEMU-Schalter]

Die Platte bekommt eine WIN.INI mit Farbe, Muster, Bild und einem Schoner mit
Kennwort nach sechs Sekunden: so zeigt der Start, dass der Anzeigedienst sie
liest. Danach stellt die Systemsteuerung alles um; am Ende steht es in den
Dateien."""
import hashlib, os, subprocess, sys, tempfile, time
from guitty import HIER, TITEL, WEISS, Bild, Oberflaeche

build, *opt = sys.argv[1:]
PETROL, LILA = (0, 128, 128), (200, 40, 160)
KENNWORT = 'abc'
TTF = open(HIER + '/../fonts/ATMONO.TTF', 'rb').read()


def hash_():                            # apps/savepw.c
    salz, h = bytes(range(8)), b''
    for _ in range(64):
        h = hashlib.sha256(h + salz + KENNWORT.encode()).digest()
    return (salz + h).hex().upper()


def bmp(w, h, bits):
    """obere Haelfte lila, untere weiss"""
    z = (w * bits + 31) // 32 * 4
    if bits == 24:
        pal, a, b = b'', bytes(LILA[::-1]) * w, WEISS * w
    else:
        pal = bytes(LILA[::-1]) + b'\0' + WEISS + b'\0'
        a, b = bytes(z), b'\xff' * z
    d = b.ljust(z, b'\0') * (h - h // 2) + a.ljust(z, b'\0') * (h // 2)
    k = 54 + len(pal)
    n = lambda *q: b''.join(x.to_bytes(4, 'little') for x in q)
    return (b'BM' + n(k + len(d), 0, k, 40, w, h) + b'\1\0' + bytes([bits, 0]) +
            n(0, len(d), 0, 0, 0, 0) + pal + d)


def fuellen(hd):
    t = tempfile.mkdtemp()
    for name, d in {
            'DOS/WIN.INI': b'[colors]\r\nBackground=0 128 128\r\n[windows]\r\nScreenSaveActive=1\r\n'
                           b'ScreenSaveTimeOut=6\r\nMouseSpeed=0\r\n[Desktop]\r\n'
                           b'Pattern=255 0 0 0 255 0 0 0\r\nWallpaper=BILD24.BMP\r\n',
            'DOS/SYSTEM.INI': b'[boot]\r\nSCRNSAVE.EXE=C:\\DOS\\ATSAVER.SCR\r\n',
            'DOS/CONTROL.INI': b'[Schoner.AT-DOS]\r\nArt=0\r\nSchutz=1\r\nKennwort=' +
                               hash_().encode() + b'\r\n',
            'DOS/BILD24.BMP': bmp(101, 160, 24), 'DOS/KLEIN.BMP': bmp(32, 32, 1),
            'NEU.TTF': TTF}.items():
        open(t + '/x', 'wb').write(d)
        subprocess.run(['mcopy', '-o', '-i', hd + '@@32256', t + '/x', '::' + name], check=True)


v = Oberflaeche(build, opt, fuellen)
ok = v.ok


def warte(frage, was, sek=8):
    if v.bad > 4:
        sys.exit(v.ende('Systemsteuerung'))
    ende = time.time() + sek
    while True:
        b = Bild(v)
        r = frage(b)
        if r or time.time() > ende:
            return r if ok(r, was) else None
        time.sleep(.1)


def fenster(titel, sek=8):
    return warte(lambda b: b.finde(titel, 1, TITEL), f'Fenster "{titel}" fehlt', sek)


def knopf(was, fett=None):
    p = warte(lambda b: b.finde(was, fett), f'"{was}" fehlt')
    if p:
        v.klick(*p)
    v.beiseite()


def grund(b):                           # Desktop unten rechts, abseits von allem
    return b.p(b.w - 40, b.h - 40)


def schwarz(b):
    return not any(b.d)


# --- der Dienst liest WIN.INI; der Schoner kommt von selbst und fragt
v.type('display control')
v.keys('ret')
v.da(warte(lambda b: b.finde('Systemsteuerung', 1, TITEL) and b, 'Systemsteuerung', 10))
b = Bild(v)
spalte = [b.p(b.w - 40, y) for y in range(b.h - 48, b.h - 40)]
ok(sorted(spalte) == [(0, 0, 0)] * 2 + [PETROL] * 6, f'Muster und Farbe: {spalte}')
x, y = (b.w - 101) // 2, (b.h - 160) // 2 + 79          # letzte lila Zeile, unter dem Fenster
warte(lambda b: b.p(x, y) == b.p(x + 100, y) == LILA and b.p(x, y + 1) == (255,) * 3 and
      b.p(x - 1, y) != LILA != b.p(x + 101, y), 'Bild mit 24 Bit', 3)
warte(schwarz, 'der Bildschirmschoner startet nicht', 10)
v.keys('ctrl')
warte(lambda b: b.finde('Der Bildschirm ist gesperrt.'), 'keine Frage nach dem Kennwort')
v.type('abx')
v.keys('ret')
warte(lambda b: b.finde('Das Kennwort ist falsch.'), 'falsches Kennwort')
v.type(KENNWORT)
v.keys('ret')
fenster('Systemsteuerung')

# --- Desktop: anderes Muster, Bild mit 1 Bit gekachelt, Schoner zur Probe, dann keiner
v.keys('down', 'right', 'right', 'ret')
fenster('Desktop')
v.keys('home', 'down', 'down', 'down', 'down', 'down', 'tab', 'end')     # Ziegel, KLEIN.BMP
warte(lambda b: b.finde('32 x 32 Punkte'), 'Angaben zum Bild')
knopf('Kacheln')
for n, text in enumerate(('Laufzeile', 'Polygone', 'Schwarzer Schirm', 'Sternenfeld'), 1):
    v.keys('alt-m', 'home', *['down'] * n)
    warte(lambda b: b.finde(text), text)
    v.klick(*(Bild(v).finde('Test') or (1, 1)))     # und die Maus dort lassen
    warte(lambda b: not b.finde('Kacheln') and b.d.count(b'\0') > len(b.d) * .9 and
          any(b.d) == (n != 3), text + ' läuft nicht')
    time.sleep(.5)
    v.klick(v.w // 2, v.h // 2)
    fenster('Desktop')
v.keys('alt-m', 'home', 'ret')

# --- was jetzt gilt: Kacheln, spaeter ohne Bild
def kachel(b):
    y = b.h - 40
    return [b.p(b.w - 40, k) for k in range(y - y % 32, y - y % 32 + 32)] == \
        [LILA] * 16 + [(255,) * 3] * 16


warte(kachel, 'gekacheltes Bild mit 1 Bit')
v.keys('right', 'ret')                  # Anschluesse: COM1 auf 19200
fenster('Anschlüsse')
v.keys('alt-b', 'down', 'ret')

# --- Farben: Schema, eine einzelne Farbe, zurueck zur Vorgabe
v.keys('up', 'left', 'left', 'left', 'ret')
fenster('Farben')
v.keys('home', 'down', 'down', 'ret')   # Ozean, hinter Redmond
warte(lambda b: b.finde('Systemsteuerung', 1, ((WEISS, bytes(PETROL)),)), 'Titel nach dem Schema')
v.keys('ret')
warte(lambda b: b.finde('Ozean', 0, ((WEISS, bytes(PETROL)),)), 'das Schema steht nicht in der Liste')
v.keys('alt-t', 'home', 'down', 'down', 'tab', 'end')   # Aktive Titelleiste: Rot auf 255
knopf('Speichern...')
v.type('Probe')
v.keys('ret')
time.sleep(.5)
v.keys('alt-t', 'ret')
OZEAN_ROT = ((WEISS, bytes([255, 128, 128])),)
warte(lambda b: b.finde('Systemsteuerung', 1, OZEAN_ROT), 'einzelne Farbe')
v.keys('ret')
warte(lambda b: b.finde('Farben', 1, OZEAN_ROT), 'Farben')
v.keys('home', 'ret')
warte(lambda b: not b.finde('Farben', 1, TITEL) and b.finde('Systemsteuerung', 1, TITEL[:1]),
      'Vorgabe der Farben')

# --- Maus: rechte Taste ist die linke
v.keys('right', 'ret')
fenster('Maus')
v.keys('end')                           # Doppelklick 100 ms
v.klick(*(Bild(v).finde('Linke und rechte Taste vertauschen') or (1, 1)))
v.keys('ret')
time.sleep(.5)


def rechts(x, y):
    v.hin(x, y)
    v.taste(2)
    v.taste(0)
    time.sleep(.3)


rechts(*Bild(v).finde('Einstellungen'))
warte(lambda b: b.finde('Schriftarten...'), 'die rechte Taste klappt kein Menue auf')
v.keys('esc', 'esc', 'ret')
fenster('Maus')
v.keys('home', *['pgdn'] * 4)           # 1 + 4 * 4: 400 ms
rechts(*Bild(v).finde('Linke und rechte Taste vertauschen'))
v.keys('ret')

# --- Tastatur, Datum, Land
v.keys('right', 'ret')
fenster('Tastatur')
v.keys('home', 'tab', 'home', 'tab')
v.type('abc')
v.keys('ret', 'right', 'ret')
fenster('Datum/Uhrzeit')
v.type('24.12.2031')
v.keys('tab')
v.type('10:20:30')
v.keys('ret', 'ret')
warte(lambda b: b.finde('24.12.2031', 0, ((WEISS, bytes([0, 0, 128])),)), 'Datum gestellt')
b = Bild(v)
ok(any(b.finde(f'10:20:{s}') for s in range(30, 40)), 'Uhrzeit gestellt')
v.keys('esc', 'down', 'left', 'left', 'left', 'ret')
fenster('Ländereinstellungen')
v.keys('home')
warte(lambda b: b.finde('1,234.56'), 'Beispiel des Landes')
v.keys('ret')
warte(lambda b: b.finde('CONFIG.SYS', None) or b.finde('Das Land steht jetzt auch in der CONFIG.SYS:'),
      'Meldung zur CONFIG.SYS')
v.keys('ret')
time.sleep(.3)

# --- Schriftarten: eine laden, eine entfernen
v.keys('right', 'ret')
fenster('Schriftarten')
warte(lambda b: b.finde('AT Mono (TrueType)', 0) or
      b.finde('AT Mono (TrueType)', 0, TITEL[:1]), 'Liste der Schriften')
knopf('Laden...')
fenster('Schriftart laden')
v.type('c:\\neu.ttf')
v.keys('ret')
warte(lambda b: not b.finde('Schriftart laden', 1, TITEL), 'Laden')
time.sleep(.5)
v.keys('alt-i', 'home', 'down', 'down')  # AT Mono gibt es jetzt zweimal, dahinter AT Mono Bold
knopf('Entfernen')
warte(lambda b: b.finde('ATMONOB.TTF wird gelöscht.') or b.finde('Die Datei ATMONOB.TTF wird gelöscht.'),
      'Frage vor dem Entfernen')
v.keys('j')
time.sleep(.5)
v.keys('ctrl-shift-esc')                # der Task-Manager; der Dialog merkt davon nichts
time.sleep(2)
v.keys('esc')
fenster('Schriftarten')
v.keys('esc')
warte(lambda b: not b.finde('Schriftarten', 1, TITEL), 'Schriftarten zu')

v.keys('alt-f4')
v.wait('>', 'Ende der Oberflaeche')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')

# --- die Platte
def lies(p):
    return subprocess.run(['mtype', '-i', v.hd + '@@32256', '::' + p], capture_output=True).stdout


win = lies('DOS/WIN.INI').decode('cp437')
for z in ('[windows]', 'ScreenSaveActive=0', 'DoubleClickSpeed=400', 'SwapMouseButtons=0',
          'KeyboardSpeed=0', 'KeyboardDelay=3', 'Pattern=255 128 128 128 255 8 8 8',
          'Wallpaper=KLEIN.BMP', 'TileWallpaper=1', 'COM1:=19200,n,8,1', 'iCountry=1', 'sCountry=USA'):
    ok(z in win.split('\r\n'), f'WIN.INI: {z}')
ok('[colors]' not in win, 'WIN.INI: Farben stehen noch da')
ok('SCRNSAVE' not in lies('DOS/SYSTEM.INI').decode('cp437'), 'SYSTEM.INI: Schoner')
ok('Probe=' in lies('DOS/CONTROL.INI').decode('cp437'), 'CONTROL.INI: Schema')
ok('COUNTRY=001' in lies('CONFIG.SYS').decode('cp437'), 'CONFIG.SYS: Land')
ok(lies('DOS/FONTS/NEU.TTF') == TTF and not lies('DOS/FONTS/ATMONOB.TTF'), 'Schriften')
if v.bad:
    print(win)
sys.exit(v.ende('Systemsteuerung'))
