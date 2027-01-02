#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Auswerfen in QEMU: ejecttest.py BUILD [weitere QEMU-Schalter]

USB-Stick mit zwei Partitionen und CD: EJECT in der Befehlszeile und
Datentraeger/Auswerfen im Datei-Manager, auch waehrend eine Datei offen ist.
Danach stimmen Inhalt und Zustand des Sticks (fsck.fat)."""
import os, random, struct, subprocess, sys, time
from guitty import ARTEN, TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]
os.environ['MTOOLS_SKIP_CHECK'] = '1'
daten = random.Random(5).randbytes(700000)
MB = 1 << 20
st = None


def fuellen(name):
    global st
    T = os.path.dirname(name)
    st = T + '/stick'
    with open(st, 'wb') as f:
        f.truncate(41 * MB)
        f.seek(446)
        for k in 1, 21:
            f.write(struct.pack('<8BII', 0, 254, 255, 255, 6, 254, 255, 255, k * 2048, 40960))
        f.seek(510)
        f.write(b'\x55\xaa')
    for k, n in (1, 'EINS'), (21, 'ZWEI'):
        subprocess.run(['mformat', '-i', f'{st}@@{k}M', '-T', '40960', '-h', '64', '-s', '32',
                        '-H', str(k * 2048), '-v', n, '::'], check=True)
    os.makedirs(T + '/cd')
    open(T + '/cd/CD.TXT', 'w').write('von der CD\r\n')
    open(T + '/z', 'wb').write(daten)
    subprocess.run(['mcopy', '-i', name + '@@32256', T + '/z', '::Z.BIN'], check=True)
    subprocess.run(['xorriso', '-as', 'mkisofs', '-quiet', '-J', '-o', T + '/c.iso', T + '/cd'],
                   check=True, stderr=subprocess.DEVNULL)
    opt.extend(['-device', 'piix3-usb-uhci,id=u', '-drive', f'if=none,id=u0,format=raw,file={st}',
                '-device', 'usb-storage,id=stick,bus=u.0,port=2,drive=u0',
                '-drive', f'if=ide,index=2,media=cdrom,id=cd,format=raw,readonly=on,file={T}/c.iso'])


v = Oberflaeche(build, opt, fuellen)
ok = v.ok


def mon(s, warten=2):
    v.s.sendall((s + '\n').encode())
    time.sleep(warten)


def stecken():
    mon('drive_add 0 if=none,id=u0,format=raw,file=' + st, .5)
    mon('device_add usb-storage,id=stick,bus=u.0,port=2,drive=u0', 3)


def bild(was, fett=None, sek=8):
    for _ in range(sek * 5):
        b = Bild(v)
        if b.finde(was, 1, TITEL) if fett else b.finde(was):
            return b
        time.sleep(.2)
    ok(0, f'"{was}" fehlt im Bild')
    sys.exit(v.ende('AUSWERFEN'))


def leiste(b, c):
    """Buchstabe c in der Laufwerksleiste"""
    return any(70 < y < 84 for x, y in b.suche(c, arten=ARTEN[2:3]))


# C: Platte, D: CD, E: und F: Stick
v.cmd('copy c:\\z.bin f:\\eins.bin', '1 Datei')
v.cmd('eject c:', 'Kein Wechseldatentr')
v.cmd('eject e:', 'kann jetzt entfernt werden')
v.cmd('dir f:', '(?i)ung.ltig|nicht|Fehler')        # beide Buchstaben sind frei
time.sleep(5)
v.cmd('dir e:', '(?i)ung.ltig|nicht|Fehler')        # und er kommt nicht von selbst wieder
mon('device_del stick')
stecken()
v.cmd('dir f:', r'(?i)EINS\.BIN')
v.cmd('copy c:\\z.bin e:\\zwei.bin', '1 Datei')

# im Datei-Manager. In der zweiten Sitzung haelt SLEEP die Datei offen
v.cmd('start cmd', '>')
time.sleep(2)
v.type('sleep 30 < f:\\eins.bin')
v.keys('ret')
offen = time.time()
time.sleep(1)
v.keys('alt-esc')
time.sleep(1)
v.type('display winfile')
v.keys('ret')
time.sleep(1)
v.da(bild('CONFIG.SYS'))
v.keys('ctrl-e')
b = bild('zwei.bin')
ok(leiste(b, 'e') and leiste(b, 'f'), 'Laufwerksleiste')
v.keys('alt-t', 'a')
bild('ist noch eine Datei')
v.keys('ret')
time.sleep(.5)
bild('zwei.bin')
time.sleep(max(0, offen + 33 - time.time()))
v.keys('alt-t', 'a')
b = bild('ist abgemeldet')
v.keys('ret')
time.sleep(1)
b = bild('CONFIG.SYS')                  # das Fenster zeigt jetzt C:
ok(not b.finde('zwei.bin'), 'Fenster des Sticks ist noch da')
ok(not leiste(b, 'e') and not leiste(b, 'f') and leiste(b, 'd'), 'Laufwerksleiste: E: und F: noch da')
v.keys('alt-t')                         # eine Festplatte laesst sich nicht auswerfen
time.sleep(.3)
v.keys('a')
time.sleep(1)
ok(not Bild(v).finde('Datenträger auswerfen', 1, TITEL), 'C: ausgeworfen?')
v.keys('esc', 'esc')
v.keys('ctrl-d')
bild('CD.TXT')
v.keys('alt-t', 'a')
time.sleep(1)
b = bild('CONFIG.SYS')
ok(not b.finde('CD.TXT'), 'Fenster der CD ist noch da')
v.keys('alt-f4')
v.wait('>', 'Ende der Oberflaeche')
v.cmd('dir d:', 'keine CD eingelegt')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')

for k, n in (1, 'ZWEI.BIN'), (21, 'EINS.BIN'):
    p = f'{v.T}/p{k}'
    with open(st, 'rb') as f, open(p, 'wb') as g:
        f.seek(k * MB)
        g.write(f.read(20 * MB))
    r = subprocess.run(['mtype', '-i', p, '::' + n], capture_output=True)
    ok(r.stdout == daten, n + ' auf dem Stick stimmt nicht')
    r = subprocess.run(['fsck.fat', '-n', p], capture_output=True, text=True)
    ok(not r.returncode and 'dirty' not in r.stdout.lower(), 'fsck.fat: ' + r.stdout)
sys.exit(v.ende('AUSWERFEN'))
