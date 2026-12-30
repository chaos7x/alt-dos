#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Ton in QEMU: soundtest.py BUILD [-karte=sb16|ac97|es1370|hda|ich9|adlib|keine]
[-uefi] [weitere QEMU-Schalter]

Spielt bekannte Toene mit PLAY, nimmt auf, was die Karte ausgibt, und prueft die
Aufnahme: richtige Frequenzen auf jeder Seite, nichts anderes dabei, keine Luecke."""
import math, os, re, shutil, struct, subprocess, sys, tempfile, time, wave
import numpy as np
from qemutty import Maschine

build, *opt = sys.argv[1:]
karte = 'sb16'
behalten = '-behalten' in opt
opt = [x for x in opt if x != '-behalten']
for x in opt[:]:
    if x.startswith('-karte='):
        karte = x[7:]
        opt.remove(x)
GERAET = {'sb16': ['sb16,audiodev=a'], 'ac97': ['AC97,audiodev=a'],
          'es1370': ['ES1370,audiodev=a'], 'adlib': ['adlib,audiodev=a'],
          'hda': ['intel-hda', 'hda-output,audiodev=a'],
          'ich9': ['ich9-intel-hda', 'hda-duplex,audiodev=a'], 'keine': []}
TEXT = {'sb16': 'Sound Blaster 16, DSP 4.05', 'ac97': "Intel AC'97", 'es1370': r'ES1370',
        'hda': 'HD Audio', 'ich9': 'HD Audio', 'adlib': 'AdLib'}

T = tempfile.mkdtemp()


def welle(name, rate, bits, links, rechts=None, sek=2.0, pegel=.4):
    n = np.arange(int(rate * sek)) / rate
    k = [np.sin(2 * math.pi * f * n) * pegel for f in (links, rechts) if f]
    d = np.stack(k, 1).ravel()
    d = (d * 32767).astype('<i2') if bits == 16 else (d * 127 + 128).astype('u1')
    with wave.open(f'{T}/{name}', 'wb') as w:
        w.setnchannels(len(k))
        w.setsampwidth(bits // 8)
        w.setframerate(rate)
        w.writeframes(d.tobytes())


welle('A.WAV', 44100, 16, 440, 1000)
welle('B.WAV', 11025, 8, 600)
welle('C.WAV', 48000, 16, 3000, 300)
welle('LANG.WAV', 22050, 16, 700, 900, 5)
welle('KURZ.WAV', 11025, 8, 1500, sek=.05)
subprocess.run([sys.executable, '../tools/mkaudio.py', T], check=True)
hd = T + '/hd.img'
shutil.copy(build + '/atdos7-hd.img', hd)
subprocess.run(['mcopy', '-i', hd + '@@32256', *(f'{T}/{f}.WAV' for f in
                ('A', 'B', 'C', 'LANG', 'KURZ')), T + '/ODE.MID', T + '/ODE.IMF', '::'],
               check=True, env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))
subprocess.run(['nasm', '-f', 'bin', '-o', T + '/SNDTEST.COM', '../tests/box/sndtest.asm'], check=True)
subprocess.run(['mcopy', '-i', hd + '@@32256', T + '/SNDTEST.COM', '::'], check=True,
               env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))

m = Maschine()
rec = T + '/rec.wav'
dev = [y for g in GERAET[karte] for y in ('-device', g)]
qemu = ['-drive', f'file={hd},format=raw,if=ide', '-audiodev', f'wav,id=a,path={rec}', *dev, *opt]
m.start(*qemu)


def aufnahme():
    d = np.fromfile(rec, '<i2', offset=44) if os.path.exists(rec) and \
        os.path.getsize(rec) > 44 else np.zeros(0)
    return d[:len(d) // 2 * 2].reshape(-1, 2).astype(float)


def warte():
    """bis QEMU geschrieben hat, was es zuletzt hoerte"""
    n = len(aufnahme()) if karte == 'adlib' else -1     # die laeuft immer
    while karte != 'adlib' and n != (n := len(aufnahme())):
        time.sleep(.3)
    return n


def pruefe(was, ab, sek, links, rechts, rauschen=.02, luecke=0):
    """In der Aufnahme ab Rahmen ab stehen sek Sekunden mit genau diesen Toenen"""
    warte()
    d = aufnahme()[ab:]
    laut = np.flatnonzero(np.abs(d).max(1) > 200)
    if not len(laut):
        return m.fehler(f'{was}: nichts zu hoeren')
    d = d[laut[0]:laut[-1] + 1]
    if abs(len(d) / 44100 - sek) > .06:
        m.fehler(f'{was}: {len(d) / 44100:.3f} s statt {sek}')
    N, schlecht, aus, p = 2048, 0, 0, None
    t = np.arange(N) / 44100
    for i in range(N, len(d) - 2 * N, N):
        for k, toene in enumerate((links, rechts)):
            x = d[i:i + N, k]
            b = np.stack([f(2 * math.pi * h * t) for h in toene for f in (np.sin, np.cos)], 1)
            c = np.linalg.lstsq(b, x, rcond=None)[0]
            p = np.hypot(c[::2], c[1::2])
            aus += p.min() < 1500
            schlecht += np.std(x - b @ c) > rauschen * p.max() + 60
    if aus + schlecht > luecke:
        m.fehler(f'{was}: {aus} Stellen ohne den Ton, {schlecht} mit Stoerung')
    return p


def spiel(zeile, *a, **kw):
    ab = warte()
    m.cmd(zeile, r'Takte \d+\s+C:\\>' if zeile[:3] == 'snd' else r'\nC:\\>', sek=30)
    return pruefe(zeile, ab, *a, **kw)


if karte == 'keine':
    m.cmd('play a.wav', 'keine Soundkarte')
    m.cmd('mixer', 'keine Soundkarte')
    m.cmd('beep 440 100', '>')
    m.cmd('sndtest a', 'keine da')
    m.cmd('sndtest d', r'IRQ 1, Takte (1[89]|2[0-2])\D')      # stumm, aber im Takt
elif karte == 'adlib':
    m.cmd('play a.wav', 'Format nicht')
    ab = warte()
    m.cmd('play ode.mid', r'FM \(OPL2\)')
    time.sleep(3)
    m.keys('esc')
    m.wait('>', 'Esc')
    warte()
    d = aufnahme()[ab:]
    if len(d) < 2 * 44100 or np.std(d) < 300:
        m.fehler('Musik ueber FM ist nicht zu hoeren')
    s = np.abs(np.fft.rfft(d[:88200, 0] * np.hanning(88200)))
    f = np.argsort(s)[::-1][:200] / 2
    ab = warte()
    m.cmd('sndtest a', 'AdLib gut')              # aus der DOS-Box
    time.sleep(1)
    d = aufnahme()[ab:]
    laut = np.flatnonzero(np.abs(d[:, 0]) > 2000)
    if len(laut) < 30000:
        m.fehler('AdLib der DOS-Box ist nicht zu hoeren')
    else:
        x = d[laut[4000]:laut[4000] + 22050, 0]
        g = np.abs(np.fft.rfft(x * np.hanning(len(x)))).argmax() * 2
        if abs(g - 440) > 4:
            m.fehler(f'AdLib der DOS-Box: {g} statt 440 Hz')
    if not np.any(np.abs(f - 329.6) < 3) and not np.any(np.abs(f - 659.3) < 4):
        m.fehler(f'erster Ton der Melodie fehlt: {sorted(f[:20])}')
else:
    m.cmd('mixer', TEXT[karte])
    # HD Audio kann nur 44100 und 48000, der Rest wird umgerechnet
    acht = .06                                  # Rauschen der 8 Bit
    spiel('play a.wav', 2, (440,), (1000,))
    spiel('play b.wav', 2, (600,), (600,), rauschen=acht)
    spiel('play c.wav', 2, (3000,), (300,))
    spiel('play kurz.wav', .05, (1500,), (1500,), rauschen=1)
    # zwei Stroeme zugleich
    ab = warte()
    m.cmd('detach play /q lang.wav', '>')
    time.sleep(.5)
    m.cmd('play b.wav', '>', sek=30)
    time.sleep(3)
    warte()
    d = aufnahme()
    pruefe('zwei zugleich', ab, 5, (700,), (900,), rauschen=9)
    laut = np.flatnonzero(np.abs(d[ab:]).max(1) > 200)[0] + ab
    n = 8192
    t = np.arange(n) / 44100
    gut = 0
    for i in range(laut, laut + 4 * 44100, n):
        x = d[i:i + n, 0]
        b = np.stack([f(2 * math.pi * h * t) for h in (700, 600) for f in (np.sin, np.cos)], 1)
        c = np.linalg.lstsq(b, x, rcond=None)[0]
        gut += np.hypot(c[::2], c[1::2]).min() > 2500 and np.std(x - b @ c) < 500
    if gut < 7:
        m.fehler(f'zwei Stroeme gemischt: nur {gut} Stellen mit beiden')
    # Sound Blaster der DOS-Box: 8 Bit mono, SB16 stereo im Umlauf
    spiel('sndtest d', 1, (347.2,), (347.2,), rauschen=acht)
    if not re.search(r'IRQ 1, Takte (1[89]|2[0-2])\D', m.text()):
        m.fehler('SNDTEST D: Interrupt')
    spiel('sndtest s', 1.486, (344.5,), (689.1,), rauschen=acht)
    if not re.search(r'IRQ 16, Takte 2[6-9]\D', m.text()):
        m.fehler('SNDTEST S: Interrupts')
    # Lautstaerke
    voll = spiel('play b.wav', 2, (600,), (600,), rauschen=acht)
    m.cmd('mixer wave 50', r'WAVE +(49|50|51) %')
    m.cmd('mixer wave 100', r'WAVE +100 %')
    # Abbruch mit Esc, danach steht die Karte
    ab = warte()
    m.type('play lang.wav')
    m.keys('ret')
    time.sleep(1.2)
    m.keys('esc')
    m.wait(r'\nC:\\>', 'Esc bricht ab')
    n = warte()
    if not 0.5 * 44100 < n - ab < 2.5 * 44100:
        m.fehler(f'nach Esc: {(n - ab) / 44100:.2f} s aufgenommen')
if karte not in ('keine', 'adlib'):
    m.cmd('mixer wave 40', r'WAVE +(39|40|41) %')
m.keys('ctrl-alt-delete')
m.aus([hd])
if behalten and os.path.exists(rec):                            # zum Anhoeren
    shutil.copy(rec, '/tmp/rec.wav')
if karte not in ('keine', 'adlib'):                             # gemerkt bis zum naechsten Start
    for f in 'mon', 'log':
        os.path.exists(f'{m.T}/{f}') and os.remove(f'{m.T}/{f}')
    m.at = 0
    m.start(*qemu)
    m.cmd('mixer', r'WAVE +(39|40|41) %')
    m.keys('ctrl-alt-delete')
    m.aus([hd])
shutil.rmtree(T)
sys.exit(m.ende(f'Ton ({karte})'))
