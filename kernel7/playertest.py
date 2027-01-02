#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Medienplayer in QEMU: playertest.py BUILD CODVERZEICHNIS [-bilder=VERZ] [-maus=...]
[weitere QEMU-Schalter]

Die Filme tragen ihre Bildnummer als acht helle oder dunkle Felder: so ist auf dem
Schirm abzulesen, welches Bild gerade steht, auch gestreckt und verdeckt."""
import glob, os, shutil, subprocess, sys, tempfile, time
import numpy as np
from guitty import TITEL, Bild, Oberflaeche

build, cods, *opt = sys.argv[1:]
bilder = None
for x in opt[:]:
    if x.startswith('-bilder='):
        bilder = x[8:]
        opt.remove(x)
T = tempfile.mkdtemp()
GRUND = (200, 30, 120)
ROT = (230, 40, 20)


def roh(w, h, n):
    a = np.empty((h, w, 3), 'u1')
    a[:] = GRUND
    for b in range(8):
        a[h * 3 // 8:h * 5 // 8, w * (2 * b + 1) // 18:w * (2 * b + 2) // 18] = 240 if n >> b & 1 else 20
    a[h * 6 // 8:h * 7 // 8, w // 4:w * 3 // 4] = (30, 200, 60)
    return a.tobytes()


def film(name, w, h, n, *aus):
    p = subprocess.Popen(['ffmpeg', '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s',
                          f'{w}x{h}', '-r', '25', '-i', '-', '-f', 'lavfi', '-i', f'sine=440:d={n / 25}:r=44100',
                          '-ac', '2', *aus, f'{T}/{name}'], stdin=subprocess.PIPE)
    for i in range(n):
        p.stdin.write(roh(w, h, i))
    p.stdin.close()
    if p.wait():
        sys.exit('ffmpeg geht nicht')


film('KLEIN.MPG', 320, 240, 250, *'-c:v mpeg1video -b:v 1500k -c:a mp2 -f mpeg'.split())
film('HD.MKV', 1280, 720, 200, *'-c:v libvpx -b:v 2M -g 50 -deadline realtime -cpu-used 8 -c:a libvorbis'.split())


def fuellen(hd):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    for f in glob.glob(cods + '/*.cod') + glob.glob('../codec/av*/*.COD'):
        subprocess.run(['mcopy', '-D', 'o', '-i', hd + '@@32256', f,
                        '::DOS/SYSTEM/' + os.path.basename(f).upper()], check=True, env=env)
    subprocess.run(['mcopy', '-i', hd + '@@32256', f'{T}/KLEIN.MPG', f'{T}/HD.MKV', '::'], check=True, env=env)


if '-m' not in opt:
    opt += ['-m', '128']
v = Oberflaeche(build, ['-audiodev', f'wav,id=a,path={T}/rec.wav', '-device', 'sb16,audiodev=a',
                        '-audiodev', f'wav,id=b,path={T}/fm.wav', '-device', 'adlib,audiodev=b', *opt], fuellen)
ok = v.ok
lauf = 0


def bild():
    """(Nummer, Breite, Hoehe, links, oben) des Films auf dem Schirm oder None"""
    global lauf
    b = Bild(v)
    d = np.frombuffer(b.d, 'u1').reshape(b.h, b.w, 3).astype(int)
    g = np.abs(d - GRUND).max(2) < 24
    if bilder:
        lauf += 1
        from PIL import Image
        Image.fromarray(d.astype('u1')).save(f'{bilder}/p{lauf:03}.png')
    # Zeilen und Spalten, die ueberwiegend zum Film gehoeren
    ys, xs = np.nonzero(g.sum(1) > 60)[0], np.nonzero(g.sum(0) > 40)[0]
    if len(ys) < 40 or len(xs) < 60:
        return None
    x0, x1, y0, y1 = xs[0], xs[-1] + 1, ys[0], ys[-1] + 1
    w, h, n = x1 - x0, y1 - y0, 0
    for i in range(8):
        t = d[y0 + h * 7 // 16, x0 + w * (4 * i + 3) // 36].mean()
        if 90 < t < 170:
            return None
        n |= (t > 128) << i
    gr = d[y0 + h * 13 // 16, x0 + w // 2]
    if abs(gr - (30, 200, 60)).max() > 30:
        return None
    return int(n), int(w), int(h), int(x0), int(y0)


def warte(frage, was, sek=10):
    if v.bad > 3:
        sys.exit(v.ende('Medienplayer'))
    ende = time.time() + sek
    while True:
        r = frage()
        if r or time.time() > ende:
            return r if ok(r, was) else None
        time.sleep(.1)


def still(was):
    time.sleep(.5)
    a = bild()
    time.sleep(.6)
    b = bild()
    ok(a and a == b, f'{was}: steht nicht ({a}, {b})')
    return b or (0, 0, 0, 0, 0)


v.type('gui')
v.keys('ret')
v.da(warte(lambda: (lambda b: b.finde('Programm-Manager', 1, TITEL) and b)(Bild(v)), 'Programm-Manager', 15))
v.keys('alt-d', 'a')
time.sleep(.5)
v.type('c:\\KLEIN.MPG')                 # ueber die Endung
v.keys('ret')
a = warte(bild, 'KLEIN.MPG zu sehen', 15)
t0 = time.time()
ok(a and abs(a[1] - 320) < 3 and abs(a[2] - 240) < 3, f'Groesse {a}')
folge = []
while time.time() - t0 < 3:
    folge.append((bild() or (-1,))[0])
t1 = time.time() - t0
ok(-1 not in folge and folge == sorted(folge), f'Folge {folge}')
if a:
    ok(abs(folge[-1] - a[0] - t1 * 25) < 12, f'Tempo: Bild {a[0]} bis {folge[-1]} in {t1:.1f} s')
v.keys('spc')
n = still('Pause')[0]
v.keys('right')
ok(still('Bild weiter')[0] == n + 1, f'ein Bild weiter von {n}')
v.keys('left')
ok(still('Bild zurueck')[0] == n, f'ein Bild zurueck nach {n}')
v.keys('home')
ok(still('Anfang')[0] == 0, 'Pos1: nicht Bild 0')
v.keys('end')
ok(still('Ende')[0] == 249, 'Ende: nicht das letzte Bild')
v.keys('home')
still('Anfang')
# etwas darueber: der Film darf nicht hindurch malen
v.keys('i')
time.sleep(.5)
v.keys('spc')
time.sleep(1)
ok(Bild(v).finde('Codec-Informationen', None), 'Codec-Informationen')
v.keys('i')
v.keys('alt-d')
time.sleep(.5)
b1 = Bild(v)
time.sleep(.5)
ok(b1.finde('Beenden') and Bild(v).finde('Beenden'), 'Menue ueber dem Film')
v.keys('esc', 'esc')
# im Lauf verschieben
x, y = next(Bild(v).alle_fenster('KLEIN.MPG - Medienplayer'), (0, 0))
a = bild()
v.ziehe(x + 100, y - 9, x + 400, y + 241)
b = warte(bild, 'nach dem Verschieben')
ok(a and b and (b[3] - a[3], b[4] - a[4]) == (300, 250) and b[1:3] == a[1:3], f'verschoben: {a} {b}')
# Vollbild
v.keys('f')
time.sleep(1)
b = Bild(v)
r = warte(bild, 'Vollbild')
ok(r and (r[2] == b.h or r[1] == b.w), f'Vollbild fuellt nicht: {r} auf {b.w}x{b.h}')
ok(not Bild(v).finde('KLEIN.MPG - Medienplayer', 1, TITEL), 'Vollbild ohne Titel')
v.keys('esc')
time.sleep(1)
r = warte(bild, 'wieder Fenster')
ok(r and abs(r[1] - 320) < 3, f'Fenster nach dem Vollbild: {r}')
# HD; mit wenig Speicher muss er das sagen
v.keys('ctrl-o')
time.sleep(1)
v.type('c:\\HD.MKV')
v.keys('ret')
if int(opt[opt.index('-m') + 1]) < 32:
    warte(lambda: (lambda b: b.finde('Der Speicher reicht nicht.') or b.finde('Der Dekoder nimmt die Datei nicht an.'))(Bild(v)),
          'HD.MKV: Meldung', 20)
    v.keys('ret')
else:
    warte(lambda: Bild(v).finde('HD.MKV - Medienplayer', 1, TITEL), 'HD.MKV offen', 15)
    r = warte(bild, 'HD.MKV zu sehen')
    ok(r and r[1] > 500 and abs(r[1] / r[2] - 16 / 9) < .03, f'HD: {r}')
    time.sleep(1)
    v.keys('spc')
    still('HD Pause')
    v.keys('end')
    warte(lambda: (bild() or (0,))[0] == 199, 'HD: nicht das letzte Bild')
# MIDI, ohne Bild
v.keys('ctrl-o')
time.sleep(1)
v.type('c:\\DEMO\\ODE.MID')
v.keys('ret')
warte(lambda: Bild(v).finde('ODE.MID - Medienplayer', 1, TITEL), 'ODE.MID offen')
time.sleep(4)
d = np.fromfile(T + '/fm.wav', '<i2', offset=44)[::2].astype(float)[-2 * 44100:]
f, hz = np.abs(np.fft.rfft(d)), np.fft.rfftfreq(len(d), 1 / 44100)
lied = sum(f[abs(hz - h) < 3].max() for h in (261.6, 293.7, 329.6, 349.2, 392.0)) if len(d) else 0
ok(np.abs(d).max() > 500 and lied > 25 * f[(hz > 200) & (hz < 420)].mean(), 'ODE.MID: Töne')
v.keys('alt-f4')
warte(lambda: not Bild(v).finde('Medienplayer', 1, TITEL), 'beendet')
if not bilder:
    shutil.rmtree(T)
sys.exit(v.ende('Medienplayer'))
