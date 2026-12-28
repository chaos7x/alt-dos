#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Aufnahme in QEMU: rectest.py BUILD [-karte=ac97|es1370|hda|micro] [-uefi] [weitere
QEMU-Schalter]

Ein PulseAudio nur fuer diesen Lauf gibt der Soundkarte links 440 Hz und rechts 1000 Hz
auf den Eingang. REC nimmt in mehreren Formaten auf; geprueft werden Dauer, Toene und
Luecken, auch waehrend PLAY laeuft (dessen Ton wird am Ausgang mitgehoert). Der Sound
Blaster von QEMU hat keinen Eingang."""
import math, os, shutil, subprocess, sys, tempfile, time, wave
import numpy as np
from pulse import Eingang, toene, datei as pulse_datei
from qemutty import Maschine

build, *opt = sys.argv[1:]
karte = 'ac97'
for x in [x for x in opt if x.startswith('-karte=')]:
    karte = x[7:]
    opt.remove(x)
GERAET = {'ac97': ['AC97,audiodev=a'], 'es1370': ['ES1370,audiodev=a'],
          'hda': ['intel-hda', 'hda-duplex,audiodev=a'],
          'micro': ['ich9-intel-hda', 'hda-micro,audiodev=a']}[karte]
T = tempfile.mkdtemp()
pa = Eingang(T)
spiel = np.sin(2 * math.pi * 700 * np.arange(22050 * 4) / 22050) * 12000
with wave.open(T + '/P.WAV', 'wb') as w:
    w.setnchannels(1), w.setsampwidth(2), w.setframerate(22050)
    w.writeframes(spiel.astype('<i2').tobytes())
hd = T + '/hd.img'
shutil.copy(build + '/atdos7-hd.img', hd)
mt = dict(os.environ, MTOOLS_SKIP_CHECK='1')
subprocess.run(['mcopy', '-i', hd + '@@32256', T + '/P.WAV', '::'], check=True, env=mt)
m = Maschine()


def datei(name, *a, **kw):
    for f in pulse_datei(hd, name, T, *a, **kw):
        m.fehler(f)


try:
    m.start('-drive', f'file={hd},format=raw,if=ide',
            *pa.schalter(), *[y for g in GERAET for y in ('-device', g)], *opt)
    m.cmd('mixer', r'Aufnahme vom[^>]*>')
    for name, sch in (('A.WAV', '/t:3 /r:44100 /s'), ('B.WAV', '/t:2'),
                      ('C.WAV', '/t:2 /r:11025 /8'), ('D.WAV', '/t:2 /r:48000 /s')):
        t0 = time.time()
        m.cmd(f'rec {name} {sch}', r'\nC:\\>', sek=15)
        print(name, f'{time.time() - t0:.1f} s', flush=True)
    m.cmd('start play p.wav', 'mono')           # beides zugleich, eigene Sitzung vorn
    time.sleep(.3)
    m.keys('alt-esc')
    time.sleep(.3)
    m.cmd('rec e.wav /t:3', r'\nC:\\>', sek=15)
    m.cmd('rec f.wav', 'beendet sie')           # von Hand beenden
    time.sleep(1.5)
    m.keys('esc')
    m.wait(r'\nC:\\>', 'Ende mit Esc')
    m.cmd('rec x.mid /t:1', 'keinen MIDI-Eingang')
    m.cmd('rec x.wav /t:0', 'falsche Angabe')
    m.cmd('chkdsk', 'Keine Fehler')
    time.sleep(2)
    datei('A.WAV', 44100, 2, 16, 3)
    datei('B.WAV', 22050, 1, 16, 2)
    datei('C.WAV', 11025, 1, 8, 2, .06)
    datei('D.WAV', 48000, 2, 16, 2)
    datei('E.WAV', 22050, 1, 16, 3)
    d = pa.gehoert()
    laut = np.flatnonzero(np.abs(d).max(1) > .01)
    if not len(laut) or abs((laut[-1] - laut[0]) / 44100 - 4) > .2:
        m.fehler('PLAY neben REC: %s' % ('nichts zu hoeren' if not len(laut) else
                                         f'{(laut[-1] - laut[0]) / 44100:.2f} s statt 4'))
    else:
        # der ES1370 hat einen Takt fuer beides: beim Umstellen fehlt einmal etwas
        wo = toene(d[laut[0]:laut[-1]], 44100, ((700,), (700,)), .05)
        if len(wo) > 2 * (karte == 'es1370'):
            m.fehler(f'PLAY neben REC: {", ".join(wo[:6])} falsch')
    m.keys('ctrl-alt-delete')
    m.aus([hd])
finally:
    pa.ende()
    m.q.kill()
shutil.rmtree(T)
sys.exit(m.ende(f'Aufnahme ({karte})'))
