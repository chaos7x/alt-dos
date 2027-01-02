#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Seiten Netzwerk, Dienste, Konsole und MIDI-Mapper der Systemsteuerung in QEMU:
pagetest.py BUILD [-maus=ps2|usb|tablett] [-uefi] [weitere QEMU-Schalter]

Jede Seite stellt etwas um; danach zeigt es das System (Adresse, Dienst, Farben im
Fenster der Befehlszeile, Tonhoehe) und am Ende die Datei auf der Platte. Nach dem
Neustart gelten feste Adresse und Rechnername."""
import atexit, os, re, subprocess, sys, tempfile, time
import numpy as np
from guitty import TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]
T = tempfile.mkdtemp()
FM = T + '/fm.wav'
MAPPE = ''.join(['[Setup:Oktave]\r\nText=eine Oktave hoch\r\n', *(f'{k}=2,{k},Alle\r\n' for k in range(1, 17)),
                 '[Patch:Alle]\r\n', *(f'{k}={k},100,Hoch\r\n' for k in range(128)),
                 '[Keys:Hoch]\r\n', *(f'{k}={k + 12}\r\n' for k in range(116))])


def fuellen(hd):
    open(T + '/x', 'w', newline='').write(MAPPE)
    subprocess.run(['mcopy', '-i', hd + '@@32256', T + '/x', '::DOS/MIDIMAP.INI'], check=True)


def datei(name):
    return subprocess.run(['mtype', '-i', v.hd + '@@32256', '::' + name],
                          capture_output=True).stdout.decode('cp437')


netz = ['-netdev', 'user,id=n', '-device', 'rtl8139,netdev=n',
        *(x for x in opt if x[:6] != '-maus=')]
v = Oberflaeche(build, ['-netdev', 'user,id=n', '-device', 'rtl8139,netdev=n',
                        '-audiodev', f'wav,id=b,path={FM}', '-device', 'adlib,audiodev=b', *opt], fuellen)
ok = v.ok


def warte(frage, was, sek=10):
    if v.bad > 3:
        sys.exit(v.ende('Seiten der Systemsteuerung'))
    ende = time.time() + sek
    while True:
        b = Bild(v)
        r = frage(b)
        if r or time.time() > ende:
            return r if ok(r, was) else None
        time.sleep(.1)


def fenster(befehl, titel):
    v.type('display ' + befehl)
    v.keys('ret')
    v.da(warte(lambda b: b.finde(titel, 1, TITEL) and b, f'Fenster "{titel}" fehlt', 15))
    v.beiseite()
    time.sleep(.3)


def text(*zeilen):
    for z in zeilen:
        warte(lambda b: b.finde(z), f'"{z}" fehlt')


def neu(s):
    v.keys('home', 'shift-end')
    v.type(s)


# --- Netzwerk: feste Adresse und Rechnername
fenster('"ctlsys netzwerk"', 'Netzwerk')
text('Karte 0: RTL8139', 'Adresse: 10.0.2.15, Maske 255.255.255.0 (DHCP)', 'Gateway: 10.0.2.2',
     'DNS: 10.0.2.3')
v.keys('alt-f', 'tab')
neu('10.0.2.300')
v.keys('ret')
text('Die IP-Adresse ist ungültig.')
v.keys('ret')
text('Subnetzmaske:')
v.keys('alt-i')
neu('10.0.2.77')
v.keys('alt-r')
neu('pruefer')
v.keys('ret')
text('Jetzt neu starten?')
v.keys('alt-n')
v.wait(r'10\.0\.2\.77', 'die feste Adresse gilt nicht sofort')
v.cmd('ping 10.0.2.2', r'10\.0\.2\.2.*\n.*10\.0\.2\.2')

# --- Dienste: NetBIOS beenden, starten, beim Start weglassen
fenster('"ctlsys dienste"', 'Dienste')
v.keys('home', 'down')
text('Befehl: NETBIOS.EXE', 'Zustand: gestartet')
v.keys('alt-b')
text('Zustand: beendet')
v.keys('alt-s')
text('Zustand: gestartet')
v.keys('alt-z', 'ret')               # Y der deutschen Tastatur
v.cmd('ps', r'(?i)netbios')

# --- Konsole: Weiss auf Blau mit Block, ohne Rueckfrage; dann das Fenster ansehen
fenster('"ctlsys konsole"', 'Konsole')
v.keys('alt-t', 'end', 'alt-g', 'home', 'down', 'alt-b', 'alt-n', 'ret')
time.sleep(1)
v.type('display term')
v.keys('ret')
BLAU, WEISS = v.farbe((0, 0, 170)), v.farbe((255,) * 3)


def weiss_auf_blau(b):
    """im blauen Rechteck steht nur weisse Schrift"""
    d = np.frombuffer(bytes(b.d), np.uint8)[:b.w * b.h * 3].reshape(b.h, b.w, 3)
    y, x = np.nonzero((d == BLAU).all(2))
    if len(y) < b.w * b.h // 5:
        return False
    d = d[y.min():y.max() + 1, x.min():x.max() + 1]
    n = (d == WEISS).all(2).sum()
    return n > 60 and n + len(y) > d.shape[0] * d.shape[1] * .995      # Mauszeiger


b = warte(lambda b: weiss_auf_blau(b) and b, 'Fenster der Befehlszeile: Weiß auf Blau', 15)
v.da(b)
v.type('exit')
v.keys('ret')
time.sleep(1.5)
v.keys('ret')
time.sleep(1)

# --- MIDI-Mapper: Einstellung waehlen, ansehen, abspielen
fenster('ctlmidi', 'MIDI-Mapper')
text('Alles an das erste vorhandene Gerät, unverändert')
v.keys('alt-n', 'end')
text('eine Oktave hoch')
v.keys('alt-b')
warte(lambda b: b.finde('Einstellung - Oktave', 1, TITEL), 'Bearbeiten')
text('FM-Synthese', 'Klangtabelle')
v.keys('esc')
text('eine Oktave hoch')
v.keys('esc')
time.sleep(1)


def werte():
    d = open(FM, 'rb').read()[44:]
    return np.frombuffer(d[:len(d) // 4 * 4], '<i2')[::2].astype(float)


fenster('"player c:\\demo\\ode.mid"', 'ode.mid - Medienplayer')
time.sleep(4.5)
d = werte()[-3 * 44100:]
f = np.abs(np.fft.rfft(d))
hz = np.fft.rfftfreq(len(d), 1 / 44100)
tief, hoch = (sum(f[abs(hz - h * k) < 3].max() for h in (261.6, 293.7, 329.6, 349.2, 392.0))
              for k in (1, 2))
ok(np.abs(d).max() > 500 and hoch > 3 * tief, f'Mapper wirkt nicht: {tief:.0f} {hoch:.0f}')
v.keys('alt-f4')
time.sleep(1)

# --- Codecs: MP3 ausschalten, PLAY kann es nicht mehr; einschalten, es geht wieder
v.cmd('codecs', r'MP3\.COD')
fenster('ctlcodec', 'Codecs')
text('APEMPC.RDR', 'Dateileser', 'mitgeliefert', 'in den Programmen enthalten')
for taste, wort, soll in ('alt-a', '&Einschalten', True), ('alt-e', '&Ausschalten', False):
    for _ in range(40):                 # bis MP3.COD gewaehlt ist
        if Bild(v).finde('C:\\DOS\\SYSTEM\\MP3.COD'):
            break
        v.keys('down')
        time.sleep(.15)
    else:
        ok(False, 'MP3.COD fehlt in der Liste')
    v.keys(taste)
    text(wort.replace('&', ''))
    for _ in range(20):                 # geschrieben wird verzögert
        da = re.search(r'(?im)^DECODER MP3\.COD\s*$', datei('DOS/SYSTEM/CODECS.INI')) is not None
        if da == soll:
            break
        time.sleep(.5)
    ok(da == soll, f'CODECS.INI nach {wort}')
v.keys('esc')
time.sleep(1)

# --- Neustart: jetzt gilt alles von Anfang an
v.keys('ctrl-alt-delete')
v.aus([v.hd])
for x in 'log', 'mon':
    if os.path.exists(f'{v.T}/{x}'):
        os.remove(f'{v.T}/{x}')
v.at = 0
atexit.register(lambda: v.q.kill())
v.start('-hda', v.hd, *netz)
time.sleep(2)
v.cmd('echo %hostname%', r'(?i)\npruefer')
ok('10.0.2.77' in v.text(), 'feste Adresse nach dem Neustart')
v.type('ps')
v.keys('ret')
time.sleep(1.5)
ok('NETBIOS' not in v.rest().upper(), 'NETBIOS startet trotzdem')
v.keys('ctrl-alt-delete')
v.aus([v.hd])
s = datei('CONFIG.SYS')
for z in ('RUN=DHCP.EXE /IP:10.0.2.77/24 /GW:10.0.2.2 /DNS:10.0.2.3', 'REM RUN=NETBIOS.EXE'):
    ok('\n' + z + '\r' in s, f'CONFIG.SYS: {z} fehlt')
s = datei('DOS/WIN.INI')
for z in ('TextColor=15', 'BackColor=1', 'BlockCursor=1', 'AskClose=0'):
    ok(z + '\r' in s, f'WIN.INI: {z} fehlt')
ok('Setup=Oktave' in datei('DOS/MIDIMAP.INI'), 'MIDIMAP.INI')
sys.exit(v.ende('Seiten der Systemsteuerung'))
