#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Festplatten-Manager (DISKMAN) und CONFIG.SYS-Editor (CFGEDIT) in QEMU:
diskmantest.py BUILD [-gpt] [-maus=ps2|usb|tablett] [-uefi] [weitere QEMU-Schalter]

Auf einer leeren zweiten Platte entsteht je Dateisystem eine Partition; die
Pruefer auf dem Baurechner sehen sie danach an. Dann eine loeschen, eine
umformatieren, zuruecknehmen. CFGEDIT traegt eine Variable ein und startet
ueber den Programm-Manager neu."""
import os, shutil, struct, subprocess, sys, tempfile, time
from guitty import HIER, TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]
gpt = '-gpt' in opt
opt = [x for x in opt if x != '-gpt']
T = tempfile.mkdtemp()
P = T + '/platte'
with open(P, 'wb') as f:
    f.truncate(700 << 20)
opt += ['-drive', f'file={P},format=raw,if=ide,index=1']
v = Oberflaeche(build, opt)
ok = v.ok
FS = ['FAT', 'FAT32', 'HPFS', 'ext2', 'ext3', 'ext4', 'NTFS']


def warte(f, was, sek=8):
    if v.bad > 4:                       # der Rest waeren nur Folgen
        sys.exit(v.ende('Festplatten-Manager'))
    bis = time.time() + sek
    while True:
        b = Bild(v)
        r = f(b)
        if r or time.time() > bis:
            ok(r, was)
            return b
        time.sleep(.1)


def da(was, sek=8):
    return warte(lambda b: b.finde(was), f'"{was}" fehlt', sek)


def weg(was, sek=8):
    return warte(lambda b: not b.finde(was), f'"{was}" ist noch da', sek)


def fenster(was, sek=8):
    return warte(lambda b: b.finde(was, 1, TITEL), f'Fenster "{was}" fehlt', sek)


def neu(i, mb):
    v.keys('alt-n')
    fenster('Neue Partition')
    if not gpt and i:                   # alle weiteren in die erweiterte
        v.keys('alt-l')
    v.keys('alt-g')
    v.type(str(mb))
    v.keys('alt-d', *['down'] * i, 'alt-b')
    v.type('teil ' + 'abcdefg'[i])      # mit Leerzeichen
    v.keys('ret')
    warte(lambda b: not b.finde('Neue Partition', 1, TITEL), 'Dialog bleibt offen')


def anwenden(sek=60):
    v.keys('alt-a')
    da('jetzt ausf')
    v.keys('alt-j')                     # Vorgabe ist Nein
    b = warte(lambda b: b.finde('Fertig'), 'wird nicht fertig', sek)
    ok(not b.finde('aber nicht alles'), 'Fehler beim Anwenden')
    v.keys('ret')
    da('Schritte: keine')


def teile():
    """[(Anfang, Laenge, Typ)] wie der Baurechner sie sieht"""
    r = []
    with open(P, 'rb') as f:
        def lies(n):
            f.seek(n * 512)
            return f.read(512)
        if gpt:
            f.seek(1024)
            for _ in range(128):
                e = f.read(128)
                if any(e[:16]):
                    a, z = struct.unpack_from('<QQ', e, 32)
                    r.append((a, z - a + 1, e[:4].hex()))
            return r
        erst = tab = 0
        while True:
            s, naechst = lies(tab), 0
            for i in range(4):
                t, a, n = struct.unpack_from('<4xB3xII', s, 446 + 16 * i)
                if t in (5, 15):
                    naechst = erst + a
                elif t:
                    r.append((tab + a, n, t))
            if not naechst:
                return r
            erst = erst or naechst
            tab = naechst


def pruefe(p, fs, name):
    a, n, typ = p
    t = f'{T}/teil'
    subprocess.run(['dd', f'if={P}', f'of={t}', 'bs=64K', 'iflag=skip_bytes,count_bytes',
                    f'skip={a * 512}', f'count={n * 512}', 'conv=sparse', 'status=none'], check=True)
    tun = {'F': ['fsck.fat', '-n', t], 'H': ['python3', HIER + '/../tools/hpfsck.py', t],
           'e': ['e2fsck', '-fn', t], 'N': ['python3', HIER + '/../tools/ntfsck.py', t]}[fs[0]]
    r = subprocess.run(tun, capture_output=True, text=True, errors='replace')
    gut = r.returncode == 0 or fs[:3] == 'FAT' and \
        [x for x in r.stdout.splitlines() if x and not x.startswith((
            'fsck.fat', 'Dirty bit', ' Automatically', 'Leaving', t))] == []    # noch eingehaengt
    if not ok(gut, f'{fs}: {tun[0]} beanstandet es'):
        print(r.stdout[-600:], r.stderr[-300:])
    d = open(t, 'rb').read(200 << 10)
    os.remove(t)
    if fs[0] == 'e':
        ok(d[1024 + 0x78:].startswith(name.encode() + b'\0'), f'{fs}: Bezeichnung')
        ok(bool(d[1024 + 0x60] & 0x40) == (fs == 'ext4') and
           bool(d[1024 + 0x5C] & 4) == (fs != 'ext2'), f'{fs}: ist etwas anderes')
    elif fs != 'NTFS':
        o = 0x47 if fs == 'FAT32' else 0x2B
        ok(d[o:o + 11].rstrip() == name.upper().encode(), f'{fs}: Bezeichnung {d[o:o + 11]}')
    soll = {'FAT': (6, 4), 'FAT32': (11, 12), 'HPFS': (7,), 'NTFS': (7,)}.get(fs, (0x83,))
    ok(gpt or typ in soll, f'{fs}: Typ {typ}')


def zeig(n):
    if os.environ.get('ZEIGEN'):
        Bild(v)
        shutil.copy(v.T + '/s.ppm', f'/tmp/dm{n}.ppm')


v.type('display progman')
v.keys('ret')
b = fenster('Programm-Manager', 20)
v.da(b)
v.beiseite()


def starte(was):
    v.keys('alt-d', 'a')
    fenster('Ausführen')
    v.type(was)
    v.keys('ret')


starte('diskman')
fenster('Festplatten-Manager', 15)
da('System, aktiv')
v.keys('tab')
b = da('Freier Platz')
if gpt:
    v.keys('alt-p', 'm')
    da('Eine neue GPT-Tabelle')
    v.keys('ret')
    da('bekommt eine GPT')
for i, fs in enumerate(FS):
    neu(i, 60 if fs != 'NTFS' else 90)
    v.keys('end')
zeig('a')
b = da('Schritte: 8' if gpt else 'Schritte: 7')
v.keys('ctrl-y')                        # Strg+Z, deutsche Tastatur
da('Schritte: 7' if gpt else 'Schritte: 6')
neu(6, 90)
anwenden(90)
v.keys('home')
zeig('b')
b = Bild(v)
for i, fs in enumerate(FS):
    ok(b.finde('TEIL A' if not i else ('teil ' if i > 2 else 'TEIL ') + ('abcdefg' if i > 2 else 'ABCDEFG')[i]),
       f'{fs} steht nicht in der Liste')
p = teile()
ok(len(p) == 7, f'{len(p)} Partitionen statt 7')
for x, fs, c in zip(p, FS, 'abcdefg'):
    if fs != 'NTFS':                    # das erst nach dem Abmelden
        pruefe(x, fs, 'teil ' + c)

# ext3 wird NTFS, FAT32 faellt weg
v.keys('home', *['down'] * (4 if gpt else 5))
da('Primär 1' if not gpt else 'Partition 1')
v.keys('alt-f')
b = fenster('Formatieren')
ok(b.finde('ext3'), 'ext3 nicht erkannt')
v.keys('alt-d', 'end', 'alt-b')
v.type('neu')
v.keys('ret')
da('NTFS "neu"')
v.keys('home', *['down'] * (1 if gpt else 2), 'delete')
da('Schritte: ' + ('2' if gpt else '2'))
zeig('c')
anwenden()
p = teile()
if ok(len(p) == 6, f'{len(p)} Partitionen statt 6'):
    pruefe(p[0], 'FAT', 'teil a')
    pruefe(p[4], 'ext4', 'teil f')
v.keys('alt-f4')
weg('Schritte')

# CFGEDIT
time.sleep(.5)
starte('cfgedit')
fenster('CONFIG.SYS bearbeiten', 15)
da('RUN=DHCP.EXE')
da('Umgebung aller Programme')          # Erklaerung zum ersten Eintrag
zeig('d')
v.keys('alt-u')
fenster('Neuer Eintrag')
v.type('set probe=geht')
v.keys('ret')
da('set probe=geht')
v.keys('alt-s')
da('Jetzt neu starten')
v.keys('ret')
v.aus([v.hd], 'Neustart')              # -no-reboot: QEMU endet
v.start('-hda', v.hd, *opt)
v.type('echo %probe%')
v.keys('ret')
v.wait('geht', 'die Zeile gilt nach dem Neustart')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')
if len(p) == 6:
    pruefe(p[3], 'NTFS', 'neu')
    pruefe(p[5], 'NTFS', 'teil g')
    pruefe(p[2], 'ext2', 'teil d')
shutil.rmtree(T)
sys.exit(v.ende('Festplatten-Manager'))
