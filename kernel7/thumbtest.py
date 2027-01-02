#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Vorschaubilder im Datei-Manager in QEMU: thumbtest.py BUILD
[-maus=ps2|usb|tablett] [-uefi] [weitere QEMU-Schalter]. Braucht ffmpeg.

Bild, Groesse und Laufzeit eines Films; eine Datei, die keiner ist; schnelles Blaettern,
bei dem THUMB mitten in der Arbeit beendet wird; Abschalten. Danach ein Programm, das
beendet wird, waehrend seine Dateien auf die Diskette warten; QEMU bremst sie dafuer (in der 6.x bis 02.01.2027
eine Panik, docs/BIGLOCK.md "kill_req")."""
import os, re, subprocess, sys, tempfile, time
from guitty import TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]
os.environ['MTOOLS_SKIP_CHECK'] = '1'
T = tempfile.mkdtemp()
disk = T + '/a.img'


def film(name, w, h, sek, *c, r=25):
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'lavfi', '-i', f'testsrc2=s={w}x{h}:r={r}:d={sek}',
                    *c, f'{T}/{name}'], check=True)


film('B.MPG', 320, 240, 20, '-c:v', 'mpeg1video', '-b:v', '600k')
film('C.AVI', 160, 120, 65, '-c:v', 'cinepak', r=5)     # der Kodierer ist langsam
film('D.MKV', 320, 180, 10, '-c:v', 'libvpx', '-b:v', '500k', '-g', '250')
open(T + '/A.TXT', 'w').write('kein Film\r\n')
open(T + '/E.MP4', 'wb').write(os.urandom(30000))
subprocess.run(['mformat', '-C', '-i', disk, '-f', '1440', '::'], check=True)


def fuellen(hd):
    subprocess.run(['mmd', '-i', hd + '@@32256', '::F', '::F/SUB'], check=True)
    subprocess.run(['mcopy', '-i', hd + '@@32256', *(f'{T}/{n}' for n in ('A.TXT', 'B.MPG', 'C.AVI', 'D.MKV', 'E.MP4')),
                    '::F'], check=True)
    for i in range(12):
        open(T + '/x', 'wb').write(os.urandom(90000))
        subprocess.run(['mcopy', '-i', hd + '@@32256', T + '/x', f'::F/SUB/G{i}.DAT'], check=True)


def weg(name):
    """KILL name: gab es das Programm nicht?"""
    v.at += len(v.rest())
    v.type('kill ' + name)
    v.keys('ret')
    time.sleep(1)
    return 'kein Prozess' in v.rest()


v = Oberflaeche(build, ['-drive', f'file={disk},format=raw,if=floppy,throttling.bps-total=30000', *opt], fuellen)
ok = v.ok


def warte(text, sek=20):
    for _ in range(sek * 5):
        b = Bild(v)
        o = b.finde(text)
        if o:
            return b, o
        time.sleep(.2)
    ok(0, f'"{text}" fehlt')
    return b, None


def farben(b, o):
    """im Feld ueber der Zeile: wie viele Farben"""
    x, y = o[0], o[1]
    return len({b.p(x + i, y - 10 - k) for i in range(-60, 60, 4) for k in range(8, 90, 4)})


v.cmd('cd \\f', r'(?i)f>')
v.type('display winfile')
v.keys('ret')
time.sleep(3)
v.keys('tab')
v.da(warte('B.MPG')[0])
v.beiseite()
v.keys('down')                          # A.TXT
time.sleep(1)
ok(not Bild(v).finde('Vorschau...'), 'Vorschau zu einer Textdatei')
# die Dekoder aus libavcodec brauchen einen Pentium Pro (docs/CODEC-AVV.md)
VP8 = 'Keine Vorschau (5)' if '486' in opt else '320 x 180  0:10'
for text in '320 x 240  0:20', '160 x 120  1:05', VP8:
    v.keys('down')
    b, o = warte(text)
    if o and text[0] != 'K':
        n = farben(b, o)
        ok(n >= 6, f'{text}: kein Bild, {n} Farben')
v.keys('down')
warte('Keine Vorschau')

# --- blaettern: im Speicher Gehaltenes sofort, sonst wird THUMB immer wieder beendet
v.keys('up')
t = time.time()
warte(VP8)
ok(VP8[0] == 'K' or time.time() - t < 3, 'das Bild aus dem Speicher dauert zu lange')
v.keys('f5')
for i in range(12):
    v.keys('down', 'up', 'up', 'down')
    v.keys('down')
    time.sleep(.43 + i * .02)           # E.MP4: wird jedes Mal neu versucht
    v.keys('up')
warte(VP8)

# --- abschalten: Feld weg; wieder an: es kommt zurueck
v.keys('alt-o', 'f')
time.sleep(1)
ok(not Bild(v).finde(VP8), 'Filmvorschau laesst sich nicht abschalten')
v.keys('alt-o', 'f')
warte(VP8)
v.keys('alt-f4')
time.sleep(2)
ok(weg('thumb'), 'THUMB lebt noch')

# --- beenden, waehrend die Dateien auf die Diskette warten
for i in range(4):
    v.type('detach xcopy c:\\f\\sub\\*.* a:\\ /y')
    v.keys('ret')
    time.sleep(3 + i * .7)
    ok(not weg('xcopy'), f'XCOPY war schon fertig ({i})')
    for _ in range(15):                 # was laeuft, schreibt es noch zu Ende
        if weg('xcopy'):
            break
    else:
        ok(0, 'XCOPY lebt noch')
v.cmd('copy c:\\f\\a.txt a:\\', r'1 Datei', sek=60)
v.cmd('type a:\\a.txt', r'kein Film', sek=30)
v.keys('ctrl-alt-delete')
v.aus([v.hd])
r = subprocess.run(['fsck.fat', '-n', disk], capture_output=True, text=True)
ok(not r.returncode, 'Diskette: ' + r.stdout[-300:])
sys.exit(v.ende('Vorschaubilder'))
