#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Datei-Manager, Editor und Zwischenablage in QEMU: filetest.py BUILD
[-maus=ps2|usb|tablett] [-uefi] [weitere QEMU-Schalter]

Bedient wird mit Maus und Tasten, geprueft am Bild und zum Schluss an der Platte:
Inhalt, Datum und Attribute mit mtools, dazu fsck.fat."""
import os, re, subprocess, sys, time
from guitty import TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]
hd = None
os.environ['MTOOLS_SKIP_CHECK'] = '1'


def mt(*a, ein=None):
    return subprocess.run([a[0], '-i', hd + '@@32256', *a[1:]], input=ein,
                          capture_output=True).stdout


gross = bytes(range(256)) * 4096                # 1 MB
viel = {f'D{i:02}.DAT': os.urandom(1000 + 777 * i) for i in range(12)}


def fuellen(name):
    global hd
    hd = name
    global disk
    disk = os.path.dirname(name) + '/a.img'
    subprocess.run(['mformat', '-C', '-i', disk, '-f', '1440', '::'], check=True)
    opt.extend(['-drive', f'file={disk},format=raw,if=floppy'])
    mt('mmd', '::T', '::T/BAUM', '::T/BAUM/TIEF', '::T/ZIEL')
    mt('mcopy', '-', '::T/GROSS.BIN', ein=gross)
    mt('mcopy', '-', '::T/ALT.TXT', ein=b'neuer Stand\r\n')
    mt('mcopy', '-', '::T/ZIEL/ALT.TXT', ein=b'alter Stand\r\n')
    mt('mcopy', '-', '::T/WEG.TXT', ein=b'auf die Diskette\r\n')
    mt('mcopy', '-', '::T/FEST.TXT', ein=b'gesch\x81tzt\r\n')
    mt('mattrib', '+r', '::T/FEST.TXT')
    mt('mcopy', '-', '::T/UTF.TXT', ein='Größe: Käse\nzweite Zeile\n'.encode())
    for n, d in viel.items():
        mt('mcopy', '-', '::T/BAUM/' + n, ein=d)
        mt('mcopy', '-', '::T/BAUM/TIEF/' + n, ein=d[::-1])


v = Oberflaeche(build, opt, fuellen)
ok = v.ok


def bild(was=None, fett=None, sek=5):
    if v.bad > 4:                       # der Rest waeren nur Folgen
        sys.exit(v.ende('WINFILE'))
    for _ in range(sek * 5):
        b = Bild(v)
        if was is None or (b.finde(was, 1, TITEL) if fett else b.finde(was)):
            return b
        time.sleep(.1)
    ok(0, f'"{was}" fehlt im Bild')
    return b


def liste(was):
    """Mitte von was in der rechten Haelfte"""
    v.beiseite()
    b = bild(was)
    for x, y in b.suche(was):
        if x > 295:
            return x + 8, y + 8
    ok(0, f'"{was}" fehlt in der Liste')
    return 300, 300


def baum(was):
    x, y = next(bild(was).suche(was))
    return x + 8, y + 8


def weg(was, fett=None, sek=5):
    for _ in range(sek * 5):
        b = Bild(v)
        if not (b.finde(was, 1, TITEL) if fett else b.finde(was)):
            return b
        time.sleep(.1)
    ok(0, f'"{was}" ist noch da')
    return b


def neu_gleich(was):
    v.beiseite()
    time.sleep(.3)
    a = Bild(v)
    v.keys('alt-esc')
    time.sleep(.4)
    v.keys('alt-esc')
    time.sleep(.6)
    ok(a.d == Bild(v).d, was + ': neu gezeichnet sieht es anders aus')


def pfad(p):
    return bild(f'{p}*.* - [AT-DOS7]', 1)


v.cmd('start cmd', '>')
time.sleep(.5)
v.keys('alt-esc')
time.sleep(.3)
v.type('display winfile')
v.keys('ret')
time.sleep(1)
v.da(bild('AUTOEXEC.CMD'))
b = pfad('C:\\')
ok(b.finde('TEMP') and b.finde('CONFIG.SYS'), 'Stamm')
neu_gleich('Stamm')

# mit der Maus hinein, "Alle Angaben", mit den Tasten im Baum
v.klick(*liste('T'), 2)
v.beiseite()
b = pfad('C:\\T\\')
ok(all(b.finde(x) for x in ('BAUM', 'ZIEL', 'GROSS.BIN', 'FEST.TXT')), 'Inhalt von T')
v.keys('alt-a', 'a')
b = bild('1.048.576')
neu_gleich('Alle Angaben')

# kopieren mit F8, der Name ist neu; danach ersetzen mit Nachfrage
v.klick(*liste('GROSS.BIN'))
v.keys('f8')
bild('Kopieren', 1)
v.type('ziel\\kopie.bin')
v.keys('ret')
weg('Kopieren', 1)
b = pfad('C:\\T\\')
v.klick(*liste('ALT.TXT'))
v.keys('f8')
bild('Kopieren', 1)
v.type('ziel')
v.keys('ret')
bild('Ersetzen bestätigen', 1)
v.keys('ret')
weg('Ersetzen bestätigen', 1)

# einen Baum mit der Maus in ein anderes Verzeichnis ziehen, mit Strg: Kopie
b = weg('Kopieren', 1)
a = liste('BAUM')
z = baum('ZIEL')
v.klick(*a, warte=.6)
v.s.sendall(b'sendkey ctrl 1500\n')
v.ziehe(*a, *z)
time.sleep(1.2)
bild('Mausaktion bestätigen', 1)
v.keys('ret')
weg('Mausaktion bestätigen', 1)
time.sleep(1)
weg('Kopieren', 1)
neu_gleich('Kopierter Baum')

# geschuetzte Datei loeschen: erst nein, dann ja
b = pfad('C:\\T\\')
for k in 'n', 'j':
    v.klick(*liste('FEST.TXT'))
    v.keys('delete')
    bild('Löschen', 1)
    v.keys('ret')
    bild('Das ist eine System-, versteckte oder schreibgeschützte Datei.')
    v.beiseite()
    v.keys(k)
    b = weg('Löschen bestätigen', 1)
    if k == 'n':
        bild('Nicht vollständig ausgeführt', 1)
        v.keys('ret')
    b = weg('Löschen', 1)
    time.sleep(.5)
    b = Bild(v)
    ok(bool(b.finde('FEST.TXT')) == (k == 'n'), f'geschuetzte Datei, {k}')

# umbenennen, anlegen, verschieben, einen Baum loeschen
v.klick(*liste('ALT.TXT'))
v.beiseite()
v.keys('alt-d', 'u')
bild('Umbenennen', 1)
v.type('Umgetauft.txt')
v.keys('ret')
bild('Umgetauft.txt')
v.keys('alt-d', 'e')
bild('Verzeichnis erstellen', 1)
v.type('Neu')
v.keys('ret')
b = bild('Neu')
v.klick(*liste('Umgetauft.txt'))
v.keys('f7')
bild('Verschieben', 1)
v.type('neu')
v.keys('ret')
b = weg('Umgetauft.txt')
b = weg('Verschieben', 1)
v.klick(*liste('WEG.TXT'))             # auf ein anderes Laufwerk
v.keys('f7')
bild('Verschieben', 1)
v.type('a:\\')
v.keys('ret')
weg('WEG.TXT', sek=15)
weg('Verschieben', 1)
v.klick(*liste('BAUM'))
v.keys('delete')
bild('Löschen', 1)
v.keys('ret')
bild('Verzeichnis löschen:')            # beides fuer alle
v.keys('a')
bild('Datei löschen:')
v.keys('a')
weg('BAUM', sek=15)
neu_gleich('nach dem Loeschen')

# Eigenschaften: versteckt, dann ist es weg
v.klick(*liste('GROSS.BIN'))
v.keys('alt-ret')
bild('Eigenschaften', 1)
b = bild('Versteckt')
v.klick(*b.finde('Versteckt'))
v.keys('ret')
weg('GROSS.BIN')

# Texte: oeffnen im Editor, kopieren, in einem zweiten einfuegen und speichern
b = Bild(v)
v.klick(*liste('UTF.TXT'), 2)
b = bild('Editor - UTF.TXT', 1)
v.beiseite()
e = b.fenster('Editor - UTF.TXT')
v.keys('down')                          # die Marke aus der ersten Zeile
time.sleep(.3)
b = Bild(v)
ok(e and b.text(e[0] + 4, e[1] + 19, 11) == 'Größe: Käse',
   'UTF-8 im Editor: ' + (b.text(e[0] + 4, e[1] + 19, 11) if e else '-'))
v.keys('up', 'shift-end', 'ctrl-c', 'ctrl-end')
v.type('dritte Zeile')
v.keys('ret', 'ctrl-v')
neu_gleich('Editor')
v.keys('alt-f4')
bild('Speichern?')
v.keys('ret')
weg('Editor - UTF.TXT', 1)

# die Zwischenablage ueberlebt das Programm; Laufwerksleiste
b = pfad('C:\\T\\')
v.keys('alt-d', 'a')
bild('Ausführen', 1)
v.type('notepad')
v.keys('ret')
bild('Editor', 1)
v.keys('ctrl-v')
b = bild('Editor', 1)
v.keys('ctrl-s')
bild('Speichern unter', 1)
v.type('c:\\t\\neu\\zwei.txt')
v.keys('ret')
weg('Speichern unter', 1)
# das Rad: vom Ende eines langen Textes zurueck nach oben
e = bild('Editor - zwei.txt', 1).fenster('Editor - zwei.txt')
v.keys(*['ret'] * 60)
time.sleep(.5)
b = Bild(v)
if ok(e, 'zweiter Editor'):
    zeile = lambda b: b.text(e[0] + 4, e[1] + 19, 11)
    ok(zeile(b) != 'Größe: Käse', 'der Text rollt nicht')
    v.hin(e[0] + 200, e[1] + 100)
    for _ in range(25):
        v.rad(1)
    time.sleep(.4)
    ok(zeile(Bild(v)) == 'Größe: Käse', 'Rad nach oben: ' + zeile(Bild(v)))
    v.rad(-1)
    time.sleep(.4)
    ok(zeile(Bild(v)) != 'Größe: Käse', 'Rad nach unten')
v.keys('alt-f4')
bild('Speichern?')
v.keys('n')
weg('Editor', 1)
v.keys('alt-f4')
v.wait('>', 'Ende der Oberflaeche')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')

# --- die Platte
lies = lambda p: mt('mtype', '::T/' + p)
ok(lies('ZIEL/KOPIE.BIN') == gross and lies('GROSS.BIN') == gross, 'Kopie, 1 MB')
ok(lies('ZIEL/ALT.TXT') == b'neuer Stand\r\n', 'ersetzte Datei')
ok(lies('NEU/UMGETA~1.TXT') == b'neuer Stand\r\n' or
   lies('Neu/Umgetauft.txt') == b'neuer Stand\r\n', 'umbenannt und verschoben')
d = subprocess.run(['mtype', '-i', disk, '::WEG.TXT'], capture_output=True).stdout
ok(d == b'auf die Diskette\r\n' and not lies('WEG.TXT'), f'auf die Diskette verschoben: {d}')
ok(lies('UTF.TXT') == 'Größe: Käse\nzweite Zeile\ndritte Zeile\nGröße: Käse'.encode(),
   f'UTF.TXT: {lies("UTF.TXT")}')
ok(lies('NEU/ZWEI.TXT') == 'Größe: Käse'.encode('cp437'), f'ZWEI.TXT: {lies("NEU/ZWEI.TXT")}')
for n, d in viel.items():
    ok(lies('ZIEL/BAUM/' + n) == d and lies('ZIEL/BAUM/TIEF/' + n) == d[::-1], 'Baum: ' + n)
alle = mt('mdir', '-b', '-/', '-a', '::T').decode('cp437')
ok(not re.search(r'FEST|::/?T/BAUM|\$|TMP', alle), 'Reste: ' + alle)
ok(re.search(r'H', mt('mattrib', '::T/GROSS.BIN').decode().split('::')[0]), 'versteckt')
sys.exit(v.ende('WINFILE'))
