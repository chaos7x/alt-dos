#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verdichteter Ton in MCI, Klaengen und AVI: deksnd.py BUILD CODVERZEICHNIS [QEMU-Schalter]

MCITEST spielt Dateien, deren Ton jede Sekunde die Hoehe wechselt; verglichen wird, was
an der Karte ankommt."""
import glob, os, re, subprocess, sys, tempfile, time
import numpy as np
from guitty import Oberflaeche

build, cods, *opt = [a for a in sys.argv[1:] if a != '-t']
T = tempfile.mkdtemp()
TON = '+'.join(f'0.4*between(t,{i},{i + .9999})*sin({h * 2}*PI*t)' for i, h in enumerate((440, 660, 880)))


def ton(name, *aus):
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'lavfi', '-i', f"aevalsrc='{TON}':d=3:s=44100",
                    *aus, f'{T}/{name}'], check=True)


ton('IMA.WAV', *'-c:a adpcm_ima_wav -ar 22050'.split())
ton('MS.WAV', *'-c:a adpcm_ms -ac 2'.split())
ton('MP3.WAV', *'-c:a libmp3lame -b:a 128k'.split())
ton('P24.WAV', *'-c:a pcm_s24le'.split())
ton('LIED.MP3', *'-c:a libmp3lame -b:a 128k'.split())
subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'lavfi', '-i', 'color=red:s=160x120:r=10:d=3', '-i', T + '/MP3.WAV',
                '-c:v', 'cinepak', '-c:a', 'copy', T + '/F.AVI'], check=True)
open(T + '/KAPUTT.WAV', 'wb').write(open(T + '/IMA.WAV', 'rb').read()[:30] + b'\xff' * 400)
L = r'''open c:\ima.wav alias a
status a length
play a wait
play a from 1000 to 2000 wait
play a from 2500
sleep 200
status a mode
stop a
status a mode
close a
open c:\ms.wav alias b
play b wait
close b
open c:\mp3.wav alias c
play c from 2000 wait
close c
!c:\p24.wav
!c:\lied.mp3
!c:\kaputt.wav
open c:\kaputt.wav alias d
open c:\f.avi alias f
play f wait
play f from 1000 wait
close f
'''
# gleiche Hoehen hintereinander sind ein Ton
SOLL = [440, 660, 880, 660, 440, 660, 880, 440, 660, 880, 440, 660, 880, 440, 660, 880, 660, 880]
DOPPELT = 6


def fuellen(hd):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    open(T + '/M.TXT', 'w', newline='').write(L.replace('\n', '\r\n'))
    for f in glob.glob(T + '/*.*'):
        subprocess.run(['mcopy', '-o', '-i', hd + '@@32256', f, '::'], check=True, env=env)
    subprocess.run(['mcopy', '-o', '-i', hd + '@@32256', build + '/mcitest.elf', '::MCITEST.EXE'], check=True, env=env)
    for f in glob.glob(cods + '/*.cod'):
        subprocess.run(['mcopy', '-D', 'o', '-i', hd + '@@32256', f, '::DOS/SYSTEM/' + os.path.basename(f).upper()],
                       check=True, env=env)


if '-m' not in opt:
    opt += ['-m', '32']
rec = T + '/rec.wav'
v = Oberflaeche(build, ['-audiodev', f'wav,id=a,path={rec}', '-device', 'sb16,audiodev=a', *opt], fuellen)


def ok(gut, was):
    if not gut:
        v.fehler(was)
    return gut


v.type('display "c:\\mcitest m.txt"')
v.keys('ret')
m = v.wait(r'(?s)(.*)fertig', 'MCITEST', 75)
t = m[1] if m else ''
if v.bad or '-t' in sys.argv:
    print(re.sub(r'[^\x20-\xff\n]|\u207f', '', t))    # dazwischen Saetze an den Anzeigedienst
n = re.search(r'status a length\s+= (\d+)', t)
ok(n and abs(int(n[1]) - 3000) < 60, f'Laenge: {n and n[1]}')
ok(re.search(r'status a mode\s+= playing(.|\n)*status a mode\s+= stopped', t), 'Zustand')
ok(len(re.findall(r'= ja', t)) == 2 and len(re.findall('= nein', t)) == 1, 'Klaenge')
ok(re.search(r'kaputt.wav alias d\s+= \S', t), 'kaputte Datei ohne Fehler')
d = np.fromfile(rec, '<i2', offset=44)[::2].astype(float)
ist = []
for i in range(0, len(d) - 4410, 2205):
    s = d[i:i + 4410]
    if np.abs(s).max() < 1000:
        continue
    hz = np.argmax(np.abs(np.fft.rfft(s * np.hanning(4410), 22050))) * 2
    h = min((440, 660, 880), key=lambda x: abs(x - hz))
    if not ok(abs(hz - h) < 12, f'{i / 44100:.1f} s: {hz} Hz'):
        break
    if ist and ist[-1][0] == h and i - ist[-1][2] <= 2205:
        ist[-1][1] += .05
        ist[-1][2] = i
    else:
        ist.append([h, .05, i])
ist = [(h, round(t, 2)) for h, t, _ in ist if t > .5]
print('Ton:', *ist)
ok([h for h, _ in ist] == SOLL, f'Tonfolge: {[h for h, _ in ist]}')
ok(all(abs(t - (2 if i == DOPPELT else 1)) < .3 for i, (_, t) in enumerate(ist)), 'Dauer')
sys.exit(v.ende('Verdichteter Ton'))
