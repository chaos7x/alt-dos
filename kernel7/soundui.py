#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Klaenge der Oberflaeche in QEMU: soundui.py BUILD [-karte=GERAET]
[-maus=ps2|usb|tablett] [-uefi] [weitere QEMU-Schalter]

Nimmt auf, was die Karte ausgibt, und sucht darin die Klaenge der 6.x: Start und
Ende der Oberflaeche, Meldungen, "Test" in der Systemsteuerung."""
import os, shutil, subprocess, sys, tempfile, time, wave
import numpy as np
from guitty import TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]
karte = 'AC97'
for x in opt[:]:
    if x.startswith('-karte='):
        karte = x[7:]
        opt.remove(x)
T = tempfile.mkdtemp()
rec = T + '/rec.wav'
subprocess.run([sys.executable, '../tools/mkaudio.py', T], check=True)


def klang(name):
    with wave.open(f'{T}/{name}.WAV') as w:
        d = np.frombuffer(w.readframes(1 << 20), 'u1').astype(float) - 128
    n = int(len(d) * 44100 / w.getframerate())
    return np.interp(np.arange(n) * len(d) / n, np.arange(len(d)), d)


NAMEN = ('BELL', 'NOTICE', 'STOP', 'QUESTION', 'STAR', 'ATSTART', 'ATEND')
KLANG = {n: klang(n) for n in NAMEN}


def aufnahme():
    n = -1
    while n != (n := os.path.getsize(rec) if os.path.exists(rec) else 0):
        time.sleep(.4)
    if n <= 44:
        return np.zeros(0)
    d = np.fromfile(rec, '<i2', offset=44)
    return d[:len(d) // 2 * 2:2].astype(float)


def gleich(d, k):
    """groesste Uebereinstimmung (0..1) von k irgendwo in d"""
    if len(d) < len(k) * .9:
        return 0
    d = np.concatenate([d, np.zeros(len(k))])
    n = 1 << (len(d) + len(k)).bit_length()
    c = np.fft.irfft(np.fft.rfft(d, n) * np.conj(np.fft.rfft(k, n)), n)[:len(d) - len(k)]
    e = np.concatenate([[0], np.cumsum(d * d)])
    e = np.sqrt(np.maximum(e[len(k):-1] - e[:-len(k) - 1], 1))[:len(c)]
    return float((c[:len(e)] / e).max() / np.sqrt((k * k).sum())) if e.max() > 1000 else 0


v = Oberflaeche(build, ['-audiodev', f'wav,id=a,path={rec}', '-device',
                        karte + ',audiodev=a', *opt])
ok = v.ok
ab = 0


def hoere(was, frage):
    """seit dem letzten Mal war genau der Klang was zu hoeren (None: nichts)"""
    global ab
    d = aufnahme()
    neu, ab = d[ab:], len(d)
    werte = {n: gleich(neu, k) for n, k in KLANG.items()}
    best = max(werte, key=werte.get)
    if was is None:
        ok(not len(neu) or np.abs(neu).max() < 100, f'{frage}: es sollte still sein, {werte}')
    else:
        ok(best == was and werte[was] > .97, f'{frage}: {was} erwartet, {werte}')
    return neu


def warte(frage, was, sek=6):
    if v.bad > 3:
        sys.exit(v.ende('Klang der Oberfläche'))
    ende = time.time() + sek
    while True:
        b = Bild(v)
        r = frage(b)
        if r or time.time() > ende:
            return r if ok(r, was) else None
        time.sleep(.1)


def fenster(titel):
    return warte(lambda b: b.finde(titel, 1, TITEL), f'Fenster "{titel}" fehlt', 10)


def knopf(was):
    v.klick(*(warte(lambda b: b.finde(was), f'"{was}" fehlt') or (1, 1)))
    v.beiseite()


def info(was, frage):
    v.keys('alt-h', 'n')
    warte(lambda b: b.finde('OK'), 'Info')
    d = hoere(was, frage)
    v.keys('ret')
    return d


v.type('gui')
v.keys('ret')
v.da(warte(lambda b: b.finde('Programm-Manager', 1, TITEL) and b, 'Programm-Manager', 15))
time.sleep(1)
hoere('ATSTART', 'Start der Oberfläche')
v.keys('alt-d', 'a')                    # Ausfuehren
time.sleep(.5)
v.type('control')
v.keys('ret')
fenster('Systemsteuerung')
info('BELL', 'Meldung ohne Symbol')

# --- Klang: Test, andere Datei fuer Standard, Lautstaerke
v.keys('down', 'down', 'right', 'ret')
fenster('Klang')
b = Bild(v)
for t in ('Standard', 'Hinweis', 'Sternchen', 'Kritischer Abbruch', 'Oberfläche beenden'):
    ok(b.finde(t), f'Ereignis {t} fehlt')
knopf('Test')
voll = hoere('QUESTION', 'Test')
knopf('Hinweis')
knopf('Test')
hoere('NOTICE', 'Test')
knopf('Standard')
knopf('STOP.WAV')
knopf('Test')
hoere('STOP', 'Test')
v.keys('alt-i', 'home', *['pgdn'] * 5)  # Digital auf 50
knopf('Frage')
knopf('Test')
leise = hoere('QUESTION', 'Test, leise')
if len(voll) and len(leise):
    k = np.abs(leise).max() / np.abs(voll).max()
    # QEMU stellt nur bei AC'97 leiser, die Mischer der anderen gelten dort nicht
    ok(.1 < k < .8 or karte != 'AC97', f'halbe Lautstärke: {k:.2f}')
v.keys('alt-i', 'end')
v.keys('ret')
warte(lambda b: not b.finde('Klang', 1, TITEL), 'Klang zu')
info('STOP', 'Meldung nach der Umstellung')

# --- Systemklaenge aus: Meldungen still, das Ende klingt trotzdem
v.keys('ret')
fenster('Klang')
knopf('Systemklänge aktivieren')
v.keys('ret')
info(None, 'Systemklänge aus')
v.keys('alt-f4')
fenster('Programm-Manager')
v.keys('alt-f4')
warte(lambda b: b.finde('Oberfläche beenden', 1, TITEL), 'Beenden')
v.keys('ret')
v.wait('>', 'Ende der Oberfläche')
hoere('ATEND', 'Ende der Oberfläche')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')
win = subprocess.run(['mtype', '-i', v.hd + '@@32256', '::DOS/WIN.INI'],
                     capture_output=True).stdout.decode('cp437')
for z in ('Beep=no', 'SystemDefault=STOP.WAV,Standard', 'SystemStart=ATSTART.WAV,Oberfläche starten'):
    ok(z in win.split('\r\n'), f'WIN.INI: {z}')
if v.bad:
    print(win)
shutil.rmtree(T)
sys.exit(v.ende('Klang der Oberfläche'))
