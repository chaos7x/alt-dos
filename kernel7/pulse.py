# SPDX-License-Identifier: GPL-2.0-or-later
"""Ein PulseAudio nur fuer einen Prueflauf: gibt der Soundkarte von QEMU links 440 Hz und
rechts 1000 Hz auf den Eingang und schneidet ihren Ausgang mit (rectest.py, recui.py)."""
import atexit, math, os, shutil, subprocess, sys, time, wave
import numpy as np

RAW = ['--raw', '--format=s16le', '--rate=44100', '--channels=2']


class Eingang:
    def __init__(self, T):
        """T: Verzeichnis fuer Anschluss und Mitschnitt"""
        if not shutil.which('pulseaudio'):
            sys.exit('braucht pulseaudio und pulseaudio-utils')
        self.T = T
        env = dict(os.environ, PULSE_SERVER=f'unix:{T}/pa', HOME=T, XDG_RUNTIME_DIR=T)
        self.p = [subprocess.Popen(
            ['pulseaudio', '-n', '--daemonize=no', '--exit-idle-time=-1',
             '--use-pid-file=no', '--disable-shm=yes',
             '-L', f'module-native-protocol-unix socket={T}/pa auth-anonymous=1',
             '-L', 'module-null-sink sink_name=ein rate=44100',
             '-L', 'module-null-sink sink_name=aus rate=44100'],
            env=env, stderr=subprocess.DEVNULL)]
        atexit.register(self.ende)
        while not os.path.exists(T + '/pa'):
            time.sleep(.1)
        t = np.arange(44100 * 2) / 44100
        roh = np.stack([np.sin(2 * math.pi * f * t) * 12000 for f in (440, 1000)], 1)
        with open(T + '/ton', 'wb') as f:
            f.write(roh.astype('<i2').tobytes() * 90)
        self.p += [subprocess.Popen(['pacat', '-p', '-d', 'ein', *RAW, T + '/ton'], env=env),
                   subprocess.Popen(['pacat', '-r', '-d', 'aus.monitor', *RAW, T + '/hoert'],
                                    env=env)]

    def schalter(self):
        return ['-audiodev', f'pa,id=a,server=unix:{self.T}/pa,in.name=ein.monitor,out.name=aus']

    def gehoert(self):
        d = np.fromfile(self.T + '/hoert', '<i2')
        return d[:len(d) // 2 * 2].reshape(-1, 2) / 32768

    def ende(self):
        for p in self.p:
            p.kill()
        self.p = []


def toene(d, rate, je_seite, rausch=.02):
    """d: Werte je Seite, -1 bis 1. Wo sind es nicht genau diese Toene? 0,1 s am Rand frei"""
    N, wo = 2048, []
    x = np.arange(N) / rate
    rand = rate // 10
    if len(d) < 4 * N:
        return [f'nur {len(d)} Werte']
    for i in range(rand, len(d) - N - rand, N):
        for k, ff in enumerate(je_seite):
            y = d[i:i + N, k]
            b = np.stack([g(2 * math.pi * f * x) for f in ff for g in (np.sin, np.cos)] +
                         [np.ones(N)], 1)
            c = np.linalg.lstsq(b, y, rcond=None)[0]
            p = np.hypot(c[:-1:2], c[1::2])
            if p.min() < .05 or np.std(y - b @ c) > rausch * p.max() + .003:
                wo.append(f'{"LR"[k]} {i / rate:.2f} s')
    return wo


def datei(hd, name, T, rate, ch, bits, sek, rausch=.02, spiel=.02, naht=0):
    """Eine aufgenommene WAV-Datei von der Platte pruefen -> Liste der Fehler. naht: so oft
    wurde angehaengt, dort springt der Ton"""
    r = subprocess.run(['mcopy', '-n', '-o', '-i', hd + '@@32256', '::' + name, T + '/x.wav'],
                       env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))
    if r.returncode:
        return [f'{name} fehlt']
    with wave.open(T + '/x.wav') as w:
        ist = (w.getframerate(), w.getnchannels(), w.getsampwidth() * 8)
        d = w.readframes(w.getnframes())
    if ist != (rate, ch, bits):
        return [f'{name}: Format {ist}']
    d = np.frombuffer(d, '<i2') / 32768 if bits == 16 else np.frombuffer(d, 'u1') / 128. - 1
    d = d.reshape(-1, ch)
    out = [] if abs(len(d) / rate - sek) <= spiel else [f'{name}: {len(d) / rate:.2f} s statt {sek}']
    wo = toene(d, rate, ((440,), (1000,)) if ch == 2 else ((440, 1000),), rausch)
    return out + ([f'{name}: {len(wo)} Stellen falsch: {", ".join(wo[:6])}'] if len(wo) > naht * 2 else [])
