#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Medienwiedergabe in QEMU: mediatest.py BUILD [-karte=GERAET] [-maus=ps2|usb|tablett]
[weitere QEMU-Schalter]

Spielt WAV, MIDI (ueber AdLib) und Videos (MS Video 1, RLE8, Cinepak, 24 Bit), haelt an,
springt und vergleicht: der Ton nach seiner Hoehe, das Bild mit dem, was
tools/mkavi.py hineingetan hat."""
import math, os, re, shutil, struct, subprocess, sys, tempfile, time, wave
import numpy as np
from guitty import TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]
karte = 'sb16'
for x in opt[:]:
    if x.startswith('-karte='):
        karte = x[7:]
        opt.remove(x)
T = tempfile.mkdtemp()
rec, fm = T + '/rec.wav', T + '/fm.wav'
sys.argv = ['mkavi.py']
sys.path.insert(0, '../tools')
import mkavi

for art, name in ('', 'CRAM'), ('--rle', 'RLE'), ('--cvid', 'CVID'):
    subprocess.run([sys.executable, '../tools/mkavi.py', *art.split(), f'{T}/{name}.AVI'],
                   check=True, stdout=subprocess.DEVNULL)
PAL = np.array(mkavi.palette(), int)
SOLL = [PAL[np.array(mkavi.frame(n))] for n in range(90)]
with wave.open(T + '/TON.WAV', 'wb') as w:      # je 2 s 440, 660, 880 Hz
    w.setparams((1, 2, 22050, 0, 'NONE', ''))
    w.writeframes(b''.join(struct.pack('<h', int(12000 * math.sin(
        2 * math.pi * (440, 660, 880)[i // 44100] * i / 22050))) for i in range(132300)))


def roh24(ziel):
    """2 s ohne Verdichtung, ohne Ton und ohne idx1: 161 x 30, 24 Bit"""
    def ck(i, d):
        return i + struct.pack('<I', len(d)) + d + b'\0' * (len(d) & 1)
    b = [b''.join(bytes((x, y * 8, n * 12)) for x in range(161)) + b'\0' for n in range(20)
         for y in range(30)]
    movi = b''.join(ck(b'00db', b''.join(b[n * 30:n * 30 + 30])) for n in range(20))
    kopf = ck(b'avih', struct.pack('<14I', 100000, 0, 0, 0, 20, 0, 1, 0, 161, 30, 0, 0, 0, 0))
    strl = ck(b'strh', b'vidsDIB ' + struct.pack('<12I', 0, 0, 0, 1, 10, 0, 20, 0, 0, 0, 0, 0))
    strl += ck(b'strf', struct.pack('<IiiHHIIiiII', 40, 161, 30, 1, 24, 0, 0, 0, 0, 0, 0))
    d = b'AVI ' + ck(b'LIST', b'hdrl' + kopf + ck(b'LIST', b'strl' + strl)) + ck(b'LIST', b'movi' + movi)
    open(ziel, 'wb').write(ck(b'RIFF', d))


roh24(T + '/ROH.AVI')


def fuellen(hd):
    dat = [f'{T}/{n}' for n in ('CRAM.AVI', 'RLE.AVI', 'CVID.AVI', 'ROH.AVI', 'TON.WAV')]
    subprocess.run(['mcopy', '-i', hd + '@@32256', *dat, '::'], check=True)


v = Oberflaeche(build, ['-audiodev', f'wav,id=a,path={rec}', '-device', karte + ',audiodev=a',
                        '-audiodev', f'wav,id=b,path={fm}', '-device', 'adlib,audiodev=b', *opt],
                fuellen)
ok = v.ok


def warte(frage, was, sek=8):
    if v.bad > 3:
        sys.exit(v.ende('Medienwiedergabe'))
    ende = time.time() + sek
    while True:
        b = Bild(v)
        r = frage(b)
        if r or time.time() > ende:
            return r if ok(r, was) else None
        time.sleep(.1)


def werte(f):
    d = np.fromfile(f, '<i2', offset=44) if os.path.exists(f) else np.zeros(0)
    return d[:len(d) // 2 * 2:2].astype(float)


def hoehen(ab):
    """was seit Wert ab zu hoeren war: [(Hz, Sekunden)], und wo es endet"""
    d = werte(rec)
    out = []
    for i in range(ab, len(d) - 2205, 2205):
        s = d[i:i + 2205]
        hz = 0
        if np.abs(s).max() > 500:
            hz = min((440, 660, 880), key=lambda h: abs(
                h - np.argmax(np.abs(np.fft.rfft(s * np.hanning(2205), 22050))) * 2))
        if out and out[-1][0] == hz:
            out[-1][1] += .05
        else:
            out.append([hz, .05])
    return [(h, round(t, 2)) for h, t in out if h and t > .11], len(d)


GRUEN = ((bytes((0, 255, 0)), bytes(3)),)


def stand(b):
    """Anzeige: (Sekunden, Laenge, Zustand)"""
    for zustand in 'spielt', 'Pause', '':
        if not zustand or any(any(b.suche(zustand, f, GRUEN)) for f in (0, 1)):
            break
    for m in range(7):
        for ende in range(7):
            if any(any(b.suche(f'0:0{m} / 0:0{ende}', f, GRUEN)) for f in (0, 1)):
                return m, ende, zustand
    return None


def film(titel, soll, w=160, h=120):
    """(Nummer des Bildes im Fenster, mittlere Abweichung)"""
    b = Bild(v)
    best = None
    for x, y in b.alle_fenster(titel):  # die Medienwiedergabe nennt ihn auch
        d = np.frombuffer(b.teil(x, y, w, h), 'u1').reshape(h, w, 3).astype(int)
        a = [float(np.abs(d - s).mean()) for s in soll]
        best = min(best or (999, 0), (min(a), int(np.argmin(a))))
    return best and (best[1], round(best[0], 1))


def oeffne(name):
    v.klick(knopf['Pause'][0], knopf['Pause'][1] - 60)          # Anzeige: Fenster nach vorn
    v.keys('alt-d', 'f')                # Datei, Oeffnen
    warte(lambda b: b.finde('Öffnen', 1, TITEL), 'Dialog Öffnen')
    v.type('c:\\' + name)
    v.keys('ret')


v.type('gui')
v.keys('ret')
v.da(warte(lambda b: b.finde('Programm-Manager', 1, TITEL) and b, 'Programm-Manager', 15))
v.keys('alt-d', 'a')
time.sleep(.5)
v.type('media c:\\TON.WAV')
v.keys('ret')
warte(lambda b: b.finde('Medienwiedergabe - TON.WAV', 1, TITEL), 'Fenster mit TON.WAV', 10)

# --- WAV: ganz, dann anhalten, weiter, springen
warte(lambda b: stand(b) == (6, 6, ''), 'TON.WAV bis zum Ende', 12)
t, ab = hoehen(0)
t = [x for x in t if x[1] > .3][-3:]      # davor evtl. der Klang beim Start, auch um 440 Hz
ok([x[0] for x in t] == [440, 660, 880] and t[0][1] > 1.75 and
   all(abs(x[1] - 2) < .25 for x in t[1:]), f'TON.WAV: {t}')
knopf = {}
x, y = Bild(v).finde('Spielen') or (1, 1)
for i, n in enumerate(('Spielen', 'Pause', 'Stopp')):
    knopf[n] = x + i * 86, y
v.klick(*knopf['Spielen'])
warte(lambda b: stand(b) == (2, 6, 'spielt'), 'spielt, 2 s')
v.klick(*knopf['Pause'])
warte(lambda b: stand(b) and stand(b)[2] == 'Pause', 'Pause')
s1 = stand(Bild(v))
time.sleep(1.2)
ok(stand(Bild(v)) == s1, f'Pause läuft weiter: {s1}')
v.klick(*knopf['Pause'])
warte(lambda b: stand(b) == (6, 6, ''), 'weiter bis zum Ende', 9)
t, ab = hoehen(ab)
dauer = {h: sum(x[1] for x in t if x[0] == h) for h in (440, 660, 880)}
ok(all(abs(x - 2) < .35 for x in dauer.values()), f'mit Pause: {t}')
v.klick(*knopf['Stopp'])
warte(lambda b: stand(b) == (0, 6, ''), 'Stopp geht an den Anfang')

# --- Videos
for name, soll, grenze in ('CRAM', SOLL, 12), ('RLE', SOLL, 1), ('CVID', SOLL, 14):
    oeffne(name + '.AVI')
    warte(lambda b: b.finde(name + '.AVI', 1, TITEL) and stand(b) and stand(b)[0] == 3, f'{name}: 3 s', 12)
    v.klick(*knopf['Pause'])
    warte(lambda b: stand(b) and stand(b)[2] == 'Pause', f'{name}: Pause')
    s, r = stand(Bild(v)), film(name + '.AVI', soll)
    ok(r and s and r[1] < grenze and s[0] * 15 - 1 <= r[0] <= s[0] * 15 + 16, f'{name}: Bild {r} bei {s}')
    v.klick(*knopf['Pause'])
    warte(lambda b: stand(b) == (6, 6, ''), f'{name}: Ende', 9)
    r = film(name + '.AVI', soll)
    ok(r and r[0] >= 88 and r[1] < grenze, f'{name}: letztes Bild {r}')
    t, ab = hoehen(ab)
    dauer = {h: sum(x[1] for x in t if x[0] == h) for h in (440, 660, 880)}
    ok(all(abs(x - 2) < .4 for x in dauer.values()), f'{name}: Ton {t}')
soll = [np.array([[(n * 12, (29 - y) * 8, x) for x in range(161)] for y in range(30)]) for n in range(20)]
oeffne('ROH.AVI')
warte(lambda b: stand(b) == (2, 2, ''), 'ROH.AVI: Ende')
r = film('ROH.AVI', soll, 161, 30)
ok(r == (19, 0), f'ROH.AVI: {r}')

x, y = next(Bild(v).alle_fenster('ROH.AVI'), (18, 20))
v.klick(x + 60, y - 9, 2)                 # Titel doppelt: Vollbild
b = warte(lambda b: b.p(b.w // 2, b.h - 9)[0] == 19 * 12 and b, 'ROH.AVI: Vollbild')
if b:                                   # links oben 0, rechts unten fast alles
    ok(b.p(1, 40)[2] < 3 and b.p(b.w - 3, b.h - 9)[2] >= 158, 'ROH.AVI: gestreckt')
v.keys('alt-tab')
time.sleep(.5)
v.klick(b.w - 8, 9) if b else None        # wieder klein

# --- MIDI ueber FM
oeffne('DEMO\\ODE.MID')
warte(lambda b: b.finde('Medienwiedergabe - ODE.MID', 1, TITEL), 'ODE.MID')
n0 = len(werte(fm))
time.sleep(4)
d = werte(fm)[n0:]
ok(len(d) > 44100 and np.abs(d).max() > 500, f'ODE.MID: still, {len(d)} Werte')
if len(d):
    f = np.abs(np.fft.rfft(d))
    hz = np.fft.rfftfreq(len(d), 1 / 44100)
    lied = sum(f[abs(hz - h) < 3].max() for h in (261.6, 293.7, 329.6, 349.2, 392.0))
    ok(lied > 5 * f[(hz > 200) & (hz < 420)].mean() * 5, 'ODE.MID: Töne')
v.klick(*knopf['Stopp'])
time.sleep(1)
n0 = len(werte(fm))
time.sleep(1)
d = werte(fm)[n0:]
ok(not len(d) or np.abs(d).max() < 200, 'ODE.MID klingt nach dem Stopp weiter')

# --- keine CD, falsche Datei
v.keys('alt-d', 'a')
warte(lambda b: b.finde('Im Laufwerk liegt keine CD.') or b.finde('Das Gerät fehlt in diesem Rechner.'),
      'Audio-CD ohne CD')
v.keys('ret')
oeffne('config.sys')
warte(lambda b: b.finde('Dateien mit dieser Endung lassen sich nicht abspielen.'), 'CONFIG.SYS')
v.keys('ret')
v.keys('alt-f4')
warte(lambda b: not b.finde('Medienwiedergabe', 1, TITEL), 'beendet')
shutil.rmtree(T)
sys.exit(v.ende('Medienwiedergabe'))
