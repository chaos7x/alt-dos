#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Aufnahme mit der Oberflaeche in QEMU: recui.py BUILD [-karte=GERAET]
[-maus=ps2|usb|tablett] [-uefi] [weitere QEMU-Schalter]

Klangrecorder: aufnehmen, spielen, ab der Mitte ersetzen, anderes Format, speichern.
Dazu die Aufnahme ueber MCI-Befehle (MCITEST). Am Eingang der Karte liegt ein
bekannter Ton (pulse.py), geprueft werden die Dateien und was zu hoeren war."""
import os, shutil, subprocess, sys, tempfile, time
import numpy as np
from guitty import TITEL, Bild, Oberflaeche
from pulse import Eingang, datei, toene

build, *opt = sys.argv[1:]
karte = 'ES1370'
for x in [x for x in opt if x.startswith('-karte=')]:
    karte = x[7:]
    opt.remove(x)
opt = [x for x in opt if x != '-bild']
T = tempfile.mkdtemp()
pa = Eingang(T)
MCI = r'''capability waveaudio can record
open new type waveaudio alias x
status x mode
set x bitspersample 16 channels 1 samplespersec 22050
record x to 1500 wait
status x length
record x
status x mode
sleep 700
stop x
status x mode
status x samplespersec
save x c:\m1.wav
save x c:\gibts\nicht.wav
play x wait
close x
open c:\p.wav alias y
capability y can save
record y to 1000 wait
save y c:\m2.wav
close y
open new type waveaudio alias z
set z samplespersec 100
close z
'''
SOLL = ['true', 'stopped', 'recording', 'stopped', '22050', 'nicht schreiben', 'true',
        'nicht aufnehmen']


def fuellen(hd):
    open(T + '/M.TXT', 'w', newline='').write(MCI.replace('\n', '\r\n'))
    subprocess.run(['python3', '-c', '''import sys, wave
w = wave.open(sys.argv[1], "wb"); w.setnchannels(1); w.setsampwidth(1); w.setframerate(8000)
w.writeframes(bytes([128]) * 8000)''', T + '/P.WAV'], check=True)
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    subprocess.run(['mcopy', '-i', hd + '@@32256', T + '/M.TXT', T + '/P.WAV', '::'],
                   check=True, env=env)
    subprocess.run(['mcopy', '-i', hd + '@@32256', build + '/mcitest.elf', '::MCITEST.EXE'],
                   check=True, env=env)


v = Oberflaeche(build, [*pa.schalter(), '-device', karte + ',audiodev=a', *opt], fuellen)
ok = v.ok


def warte(frage, was, sek=8):
    if v.bad > 3:
        sys.exit(v.ende('Klangrecorder'))
    ende = time.time() + sek
    while True:
        b = Bild(v)
        r = frage(b)
        if r or time.time() > ende:
            return r if ok(r, was) else None
        time.sleep(.1)


def sichern(name):
    v.keys('alt-d', 's')
    warte(lambda b: b.finde('Speichern unter', 1, TITEL), 'Speichern unter')
    v.type('c:\\' + name)
    v.keys('ret')
    warte(lambda b: b.finde(f'Klangrecorder - {name}', 1, TITEL), f'Titel nach dem Speichern: {name}')


def pruefe(name, *a, **kw):
    for f in datei(v.hd, name, T, *a, **kw):
        ok(0, f)


# --- MCI von der Kommandozeile
v.type('mcitest m.txt')
v.keys('ret')
m = v.wait(r'(?s)(.*)fertig', 'MCITEST', 20)
t = m[1] if m else ''
for s in SOLL:
    i = t.find(s)
    if i < 0:
        v.fehler(f'MCI: "{s}" fehlt in\n{m and m[1]}')
        break
    t = t[i + len(s):]

# --- Klangrecorder
v.wait('>', 'Ende von MCITEST')
v.type('gui')
v.keys('ret')
v.da(warte(lambda b: b.finde('Programm-Manager', 1, TITEL) and b, 'Programm-Manager', 15))
time.sleep(1.5)
v.keys('alt-d', 'a')
time.sleep(.5)
v.type('soundrec')
v.keys('ret')
warte(lambda b: b.finde('Klangrecorder', 1, TITEL), 'Klangrecorder')
time.sleep(.3)
v.keys('a')
time.sleep(3)
b = Bild(v)
v.keys('s')
time.sleep(.5)
if '-bild' in sys.argv or v.bad:
    shutil.copy(v.T + '/s.ppm', '/tmp/recui.ppm')
sichern('a.wav')
ab = len(pa.gehoert())
v.keys('w')
time.sleep(4)
laut = pa.gehoert()[ab:]
n = np.flatnonzero(np.abs(laut).max(1) > .01)
if ok(len(n), 'Wiedergabe: nichts zu hoeren'):
    laut = laut[n[0]:n[-1]]
    ok(2.4 < len(laut) / 44100 < 3.8, f'Wiedergabe: {len(laut) / 44100:.2f} s')
    wo = toene(laut, 44100, ((440, 1000),) * 2, .1)
    ok(not wo, f'Wiedergabe: {wo[:6]}')
v.keys('alt-d', 'n')                    # neu, wie CD
v.keys('alt-a', 'w', 'a')
time.sleep(2)
v.keys('s')
time.sleep(.5)
sichern('b.wav')
v.keys('alt-f4')
warte(lambda b: not b.finde('Klangrecorder', 1, TITEL), 'Klangrecorder zu')
v.keys('alt-f4')
warte(lambda b: b.finde('Oberfläche beenden', 1, TITEL), 'Beenden')
v.keys('ret')
v.wait('>', 'Ende der Oberfläche')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')
pruefe('M1.WAV', 22050, 1, 16, 2, spiel=.35, naht=1)    # QEMU faengt etwas spaeter an
pruefe('M2.WAV', 11025, 1, 8, 1, .08)
pruefe('A.WAV', 11025, 1, 8, 3.2, .08, spiel=.4)
pruefe('B.WAV', 44100, 2, 16, 2.2, spiel=.4)
r = subprocess.run(['mdir', '-b', '-i', v.hd + '@@32256', '::'], capture_output=True, text=True,
                   env=dict(os.environ, MTOOLS_SKIP_CHECK='1')).stdout
ok('~WR' not in r and '.TMP' not in r, f'Zwischendatei liegt noch da: {r}')
pa.ende()
shutil.rmtree(T)
sys.exit(v.ende('Klangrecorder'))
