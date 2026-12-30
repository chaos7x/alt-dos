#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Programm-Manager in QEMU: Gruppen von Windows 3.x uebernehmen, Tastenkombinationen,
Einschraenkungen, dazu Kopieren und Einfuegen im Textfenster. grptest.py BUILD
[-maus=ps2|usb|tablett] [-uefi] [weitere QEMU-Schalter]"""
import struct, subprocess, sys, time
from guitty import TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]


def grp(name, items, zeigen=1, leer=()):
    """Gruppendatei: items = (Titel, Befehl, Symboldatei, Nummer, Verzeichnis, Taste, klein);
    leer = Plaetze, die frei bleiben"""
    n = len(items) + len(leer)
    plaetze = [i for i in range(n) if i not in leer]
    d = bytearray(34 + 2 * n)
    marken = b''

    def lege(b):
        at = len(d)
        d.extend(b)
        return at
    text = lambda s: lege(s.encode('cp1252') + b'\0')
    struct.pack_into('<H', d, 22, text(name))
    for p, (titel, befehl, bild, nr, wo, taste, klein) in zip(plaetze, items):
        a, b, c = text(titel), text(befehl), text(bild)
        struct.pack_into('<H', d, 34 + 2 * p, lege(struct.pack(
            '<hhHHHHHHHHHH', 0, 0, nr, 0, 0, 0, 0, 0, 0, a, b, c)))
        for art, inhalt in ((0x8101, wo and wo.encode('cp1252') + b'\0'),
                            (0x8102, taste and struct.pack('<H', taste)),
                            (0x8103, klein and b'')):
            if inhalt or klein and art == 0x8103:
                marken += struct.pack('<HHH', art, p, 6 + len(inhalt)) + inhalt
    cb = len(d)
    d += struct.pack('<HHH4s', 0x8000, 0xFFFF, 10, b'PMCC') + marken + \
        struct.pack('<HHH', 0xFFFF, 0xFFFF, 0)
    struct.pack_into('<4sHHH', d, 0, b'PMCC', 0, cb, zeigen)
    struct.pack_into('<H', d, 32, n)
    return bytes(d)


ZEILEN = [f'Zeile {i:02} ' + 'abcdefghijklmnopqrstuvwxyz ' * 2 + 'Ende' for i in range(18)]


def fuellen(hd):
    haupt = grp('Hauptgruppe', [('Noch ein Editor', r'C:\WIN\NOTEPAD.EXE', '', 0, '', 0, 0),
                                ('Hilfe lesen', 'WINHELP.EXE', '', 0, '', 0, 0)])
    zub = grp('Windows-Zubehör', [
        ('Rechnen', 'CALC.EXE', '', 0, 'C:\\', 0x652, 0),
        ('Textprogramm', 'ALT.EXE brief.txt', '', 0, r'C:\WIN', 0x741, 0),
        ('Größe|Test', 'CLOCK.EXE', 'CLOCK.EXE', 0, '', 0, 1)], leer=(0, 2))
    kaputt = bytearray(grp('Kaputt', [('A' * 90, 'MEM.EXE', '', 0, '', 0, 0)], leer=(1,)))
    struct.pack_into('<H', kaputt, 32, 60000)
    struct.pack_into('<H', kaputt, 34 + 2, len(kaputt) - 3)
    dat = {'PROGMAN.INI': b'[Settings]\r\nWindow=1 2 3\r\n[Groups]\r\nGroup1=C:\\WIN\\MAIN.GRP\r\n'
                          b'Group2=KAPUTT.GRP\r\nGroup4=FEHLT.GRP\r\nGroup7=ZUB.GRP\r\n',
           'MAIN.GRP': haupt, 'ZUB.GRP': zub, 'KAPUTT.GRP': bytes(kaputt),
           'NICHTS.GRP': b'PMCC', 'ALT.EXE': b'MZ' + bytes(22) + b'\x40' + bytes(35) + b'\x40\0\0\0NE' + bytes(200),
           'SPERRE.INI': b'[Restrictions]\r\nNoRun=1\r\nEditLevel=3\r\n',
           'ZEILEN.TXT': '\r\n'.join(ZEILEN + ['']).encode()}
    p = hd + '@@32256'
    subprocess.run(['mmd', '-i', p, '::WIN'], check=True)
    for name, inhalt in dat.items():
        subprocess.run(['mcopy', '-i', p, '-', '::WIN/' + name], input=inhalt, check=True)


v = Oberflaeche(build, opt, fuellen)
ok = v.ok


def bild(was=None, fett=None, sek=5):
    for _ in range(sek * 5):
        b = Bild(v)
        if was is None or (b.finde(was, 1, TITEL) if fett else b.finde(was)):
            return b
        time.sleep(.1)
    ok(0, f'"{was}" fehlt im Bild')
    return b


def weg(was, fett=1):
    for _ in range(25):
        if not (Bild(v).fenster(was) if fett else Bild(v).finde(was)):
            return
        time.sleep(.1)
    ok(0, f'"{was}" ist noch da')


def gui():
    v.type('gui')
    v.keys('ret')
    time.sleep(1)
    return bild('Programm-Manager', 1)


def nimm(pfad):
    v.keys('alt-d', 'w')
    bild('Dateiname:')
    v.keys('home', 'shift-end')
    v.type(pfad)
    v.keys('ret')


def fertig():
    if v.bad:
        sys.exit(v.ende('Gruppen'))


v.da(gui())
# --- Gruppen von Windows
nimm(r'c:\win\nichts.grp')
bild('Darin sind keine Gruppen: c:\\win\\nichts.grp')
v.keys('ret')
nimm(r'c:\win\progman.ini')
bild('Dazugekommen: 2 Gruppen, 5 Programme.')
v.keys('ret')
b = bild('Windows-Zubehör')
ok(b.finde('Größe Test'), 'Umlaut im Titel')
ok(b.finde('Kaputt'), 'beschaedigte Datei: was lesbar ist')
nimm(r'c:\win\zub.grp')
bild('Alles aus diesen Gruppen ist schon da.')
v.keys('ret')
fertig()

# --- Tastenkombinationen
v.keys('ctrl-alt-r')
bild('Rechner', 1)
v.keys('alt-tab')
time.sleep(.4)
ok(not Bild(v).fenster('Rechner', True), 'Rechner liegt hinten')
v.keys('ctrl-alt-r')
time.sleep(.6)
ok(Bild(v).fenster('Rechner', True), 'Rechner kommt nach vorn')
v.keys('alt-f4')
weg('Rechner')                          # es gab nur einen
v.keys('ctrl-alt-shift-a')
bild('Dieses Programm ist für Windows oder OS/2. Das läuft in der 7.x noch nicht:')
v.keys('ret')

v.klick(*Bild(v).finde('Speicher'))     # holt Zubehoer nach vorn
v.klick(*bild('Uhr').finde('Uhr'))
v.beiseite()
v.keys('alt-ret')
bild('Tastenkombination:')
v.keys('alt-t', 'r')
bild('Strg+Alt+R')
v.keys('ret')
bild('Diese Tastenkombination hat schon: Rechnen')
v.keys('ret')
v.keys('ctrl-shift-f5')
bild('Strg+Umschalt+F5')
v.keys('delete')
bild('Keine')
v.keys('u', 'ret')
weg('Programmeigenschaften')
v.keys('ctrl-alt-u')
bild('Uhr', 1)
v.keys('alt-f4')
weg('Uhr')
fertig()

# --- Textfenster: markieren, kopieren, einfuegen
v.klick(*bild('Befehlszeile').finde('Befehlszeile'), 2)
b = bild('Befehlszeile', 1)
v.wait('>', 'CMD im Fenster')
v.cmd('cls', '>')
v.cmd('echo Karpfen im Teich', 'Teich\r?\n(.|\n)*>')
time.sleep(.3)
x, y = Bild(v).fenster('Befehlszeile')


def zelle(r, c):
    return x + c * 8 + 4, y + r * 16 + 8


def zeile(text):                        # wo steht es im Fenster
    b = Bild(v)
    for r in range(25):
        if b.text(x, y + r * 16, 80).startswith(text):
            return r
    ok(0, f'"{text}" steht nicht im Fenster')
    return 0


r = zeile('Karpfen im Teich')
v.klick(*zelle(r, 13), 2)               # "Teich"
b = Bild(v)
ok(b.p(*[a + d for a, d in zip(zelle(r, 11), (-4, 7))]) != (0, 0, 0), 'Wort ist markiert')
v.keys('ret')
v.type('echo ')
v.keys('ctrl-shift-v')
v.keys('ret')
v.wait('\nTeich\r?\n', 'Wort einfuegen')
v.ziehe(*zelle(r, 0), *zelle(r, 6))
v.hin(*zelle(r, 40))                    # mit dem Menue
v.taste(2), v.taste(0)
v.klick(*bild('Kopieren').finde('Kopieren'))
v.beiseite()
v.type('echo x')
v.hin(*zelle(r, 40))
v.taste(2), v.taste(0)
v.klick(*bild('Einfügen').finde('Einfügen'))
v.keys('ret')
v.wait('\nxKarpfen\r?\n', 'mit dem Menue')

# viele Zeilen auf einmal: mehr, als die Tastatur im Voraus nimmt
v.cmd('cls', '>')
v.cmd(r'type c:\win\zeilen.txt', 'Zeile 17.*Ende\r?\n(.|\n)*>')
time.sleep(.3)
r = zeile('Zeile 00')
v.ziehe(*zelle(r, 0), *zelle(r + 17, 79))
v.keys('ctrl-c')                        # kopiert, solange etwas markiert ist
v.type('copy con c:\\neu.txt')
v.keys('ret')
time.sleep(.3)
v.keys('ctrl-shift-v')
time.sleep(1.5)
v.keys('ret', 'ctrl-y', 'ret')         # Strg+Z, deutsche Belegung
v.wait('>', 'copy con')
v.cmd(r'fc c:\win\zeilen.txt c:\neu.txt', '>')
v.type('exit')
v.keys('ret')
weg('Befehlszeile')

# --- alles gemerkt; dann mit Einschraenkungen
v.keys('alt-f4')
bild('Zurück zur Textoberfläche')
v.keys('ret')
v.wait('>', 'Ende der Oberflaeche')
time.sleep(.5)
v.cmd(r'copy c:\win\sperre.ini c:\dos\progman.ini', '>')
gui()
v.keys('ctrl-alt-u')                    # gilt noch
bild('Uhr', 1)
v.keys('alt-f4')
weg('Uhr')
v.keys('delete')
bild('Diese Funktion ist vom Systemverwalter gesperrt.')
v.keys('ret')
v.keys('alt-d')
bild('Beenden...')
v.keys('a')                             # Ausfuehren: grau
time.sleep(.3)
ok(not Bild(v).finde('Befehlszeile:'), 'Ausfuehren ist gesperrt')
v.keys('esc', 'esc')
v.keys('alt-f4')
bild('Zurück zur Textoberfläche')
v.keys('ret')
v.wait('>', 'Ende der Oberflaeche')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')


def lies(name):
    return subprocess.run(['mtype', '-i', v.hd + '@@32256', '::' + name],
                          capture_output=True).stdout
ini = lies('DOS/ATPROG.INI').decode('cp1252').split('\r\n')
for z in (r'Rechnen|CALC.EXE||0|C:\|1618|0', r'Textprogramm|C:\WIN\ALT.EXE brief.txt||0|C:\WIN|1857|0',
          'Größe Test|CLOCK.EXE|CLOCK.EXE|0||0|1', 'Uhr|CLOCK.EXE||0||1621|0'):
    ok(any(l.lower().endswith('=' + z.lower()) for l in ini), f'ATPROG.INI: {z}')
if v.bad:
    print('\n'.join(ini))
neu = lies('NEU.TXT').decode('cp437').split()
alt = ' '.join(ZEILEN).split()
ok(neu == alt, f'viele Zeilen einfuegen: {len(neu)} von {len(alt)} Woertern, {neu[:30]}')
sys.exit(v.ende('Gruppen'))
