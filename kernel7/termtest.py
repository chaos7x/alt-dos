#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""TERMINAL.EXE und der serielle Treiber in QEMU: termtest.py BUILD
[-maus=ps2|usb|tablett] [-uefi] [weitere QEMU-Schalter]

Gegenstelle ist dieses Programm: an COM1 eine Mailbox mit XMODEM, im Netz ein
kleiner Telnet-Server. -ssh=PORT: dazu ein SSH-Server auf dem Baurechner, der
den Benutzer probe mit dem Kennwort aus der Datei -kennwort=DATEI hineinlaesst."""
import os, random, socket, subprocess, sys, threading, time
from guitty import TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]
ssh, kennwort = None, None
for x in opt[:]:
    if x.startswith('-ssh='):
        ssh = x[5:]
        opt.remove(x)
    if x.startswith('-kennwort='):
        kennwort = open(x[10:]).read().strip()
        opt.remove(x)

# --- Leitung ---
lauscher = socket.socket()
lauscher.bind(('127.0.0.1', 0))
lauscher.listen()
opt += ['-chardev', 'socket,id=c1,host=127.0.0.1,port=%d,nodelay=on' % lauscher.getsockname()[1],
        '-serial', 'chardev:c1', '-nic', 'user,model=rtl8139']
v = Oberflaeche(build, opt)
ok = v.ok
com, _ = lauscher.accept()


def lies(n, sek=5):
    """genau n Byte oder was bis zur Frist kam"""
    d, ende = b'', time.time() + sek
    while len(d) < n:
        com.settimeout(max(.01, ende - time.time()))
        try:
            d += com.recv(n - len(d))
        except TimeoutError:
            break
    return d


def bis(was, sek=5):
    d, ende = b'', time.time() + sek
    while was not in d and time.time() < ende:
        d += lies(1, .5)
    ok(was in d, f'von der Leitung: {d[-60:]!r} statt {was!r}')
    return d


def leer():
    while lies(4096, .3):
        pass


def crc(d):
    c = 0
    for b in d:
        c ^= b << 8
        for _ in range(8):
            c = (c << 1 ^ 0x1021 if c & 0x8000 else c << 1) & 0xFFFF
    return c.to_bytes(2, 'big')


def xsenden(d, stoeren=()):
    """an das Terminal, mit 1-KB- und 128-Byte-Bloecken"""
    if not ok(bis(b'C', 10), 'XMODEM: kein Start'):
        return
    at, nr = 0, 1
    while at < len(d):
        n = 1024 if nr % 3 == 1 and len(d) - at >= 1024 else 128
        b = d[at:at + n].ljust(n, b'\x1a')
        p = bytes([2 if n == 1024 else 1, nr & 255, 255 - (nr & 255)]) + b + crc(b)
        if nr in stoeren:
            stoeren = [s for s in stoeren if s != nr]
            com.sendall(p[:40] + b'\xff' + p[41:])      # verfaelscht: NAK
            if not ok(lies(1, 20) == b'\x15', f'XMODEM: Block {nr} trotz Fehler genommen'):
                return
            continue
        com.sendall(p)
        a = lies(1, 20)
        if not ok(a == b'\x06', f'XMODEM: Block {nr}: {a!r}'):
            return
        at += n
        nr += 1
    com.sendall(b'\x04')
    ok(lies(1) == b'\x06', 'XMODEM: Ende nicht bestaetigt')


def xempfangen():
    d, nr = b'', 1
    com.sendall(b'C')
    while True:
        k = lies(1, 20)
        if k == b'\x04':
            com.sendall(b'\x06')
            return d
        p = lies(132, 20)
        if not ok(k == b'\x01' and len(p) == 132 and p[0] == nr & 255 and p[1] == 255 - p[0]
                  and crc(p[2:130]) == p[130:], f'XMODEM: Block {nr} vom Terminal'):
            return d
        if nr == 5 and not d.startswith(b'!'):          # einmal wiederholen lassen
            d = b'!' + d
            com.sendall(b'\x15')
            continue
        d += p[2:130]
        nr += 1
        com.sendall(b'\x06')


# --- Bild ---
def bild(was=None, fett=None, sek=5):
    if v.bad > 4:
        sys.exit(v.ende('Terminal'))
    for _ in range(sek * 5):
        b = Bild(v)
        if was is None or (b.finde(was, 1, TITEL) if fett else b.finde(was)):
            return b
        time.sleep(.1)
    ok(0, f'"{was}" fehlt im Bild')
    return b


def knopf(was):
    v.beiseite()
    v.klick(*(bild(was).finde(was) or (1, 1)))


def zeilen(titel, n=24):
    b = Bild(v)
    e = b.fenster(titel)
    if not e:                           # noch nicht da
        return [''] * n
    # unter Titel und Menue; die erste Zeile findet sich an der Schrift
    for dy in range(16, 24):
        z = [b.text(e[0], e[1] + dy + i * 16, 80) for i in range(n)]
        if sum(q.count('?') for q in z) < 8:
            return z
    return z


def steht(titel, was, sek=6):
    for _ in range(sek * 3):
        z = zeilen(titel)
        if any(was in q for q in z):
            return z
        time.sleep(.2)
    ok(0, f'im Terminal fehlt {was!r}: ' + ' | '.join(q for q in z if q)[-300:])
    return z


def datei(name):
    for z in ('ctrl-a', 'delete'):
        v.keys(z)
    v.type(name)
    v.keys('ret')


T = 'Terminal - Unbenannt'
v.cmd('start cmd', '>')
time.sleep(.5)
v.keys('alt-esc')
time.sleep(.3)
v.type('display terminal')
v.keys('ret')
v.da(bild('Verbindung', 1, 10))
v.beiseite()
bild('Verbinden')
v.keys('ret')
bild('COM1 9600 8N1')
time.sleep(.5)
leer()

# tippen, Farben, Rahmen, Rueckfrage nach der Lage der Marke
v.type('hallo')
v.keys('ret')
ok(lies(6) == b'hallo\r', 'Getipptes kommt nicht an')
com.sendall(b'\x1b[2J\x1b[H\x1b[1;33mMailbox\x1b[0m \xc9\xcd\xbb \x84\x94\x81\r\n\x1b[5;10HMitte\x1b[6n')
ok(lies(7) == b'\x1b[5;15R', 'Lage der Schreibmarke')
z = steht(T, 'Mitte')
ok(z[0] == 'Mailbox \u2554\u2550\u2557 \xe4\xf6\xfc', f'erste Zeile {z[0]!r}')
ok(z[4] == ' ' * 9 + 'Mitte', f'fuenfte Zeile {z[4]!r}')
# mehr, als auf den Schirm passt, in einem Stueck
com.sendall(b'\x1b[2J\x1b[H' + b''.join(b'Zeile %3d %s\r\n' % (i, b'0123456789' * 5) for i in range(60)) + b'ENDE')
z = steht(T, 'ENDE')
ok(z[-2] == 'Zeile  59 ' + '0123456789' * 5, f'vorletzte Zeile {z[-2]!r}')
v.keys('shift-pgup')
time.sleep(.3)
ok(any('Zeile  20' in q for q in zeilen(T)), 'Rueckblick')
v.keys('shift-pgdn')

# schneller stellen, XMODEM in beide Richtungen, ein Block gestoert
knopf('Einstellungen')
v.keys('d')
bild('Datenübertragung', 1)
v.keys('tab', 'end', 'ret')
bild('COM1 115200 8N1')
leer()
daten = random.Random(7).randbytes(40000)
knopf('Übertragung')
v.keys('m')
bild('Datei empfangen (XMODEM)', 1)
datei('c:\\e.bin')
xsenden(daten, [2, 9])
bild('Die Datei ist empfangen.')
v.keys('ret')
knopf('Übertragung')
v.keys('d')
bild('Datei senden (XMODEM)', 1)
datei('c:\\e.bin')
bild('Senden: ')
r = xempfangen()
ok(r[:1] == b'!' and r[1:1 + len(daten)] == daten, 'XMODEM: Datei kam anders zurueck')
bild('Die Datei ist gesendet.')
v.keys('ret')

# Text senden, die Gegenstelle haelt an (XOFF)
knopf('Übertragung')
v.keys('s')
bild('Text senden', 1)
datei('c:\\dos\\fonts\\ofl.txt')
r = lies(500)
com.sendall(b'\x13')
time.sleep(.3)
leer()
ok(not lies(1, 1), 'sendet trotz XOFF')
bild('angehalten (XOFF)')
com.sendall(b'\x11')
ok(len(lies(500)) == 500, 'sendet nach XON nicht weiter')
while lies(4096, 1):
    pass

# trennen, Anschluss, den es nicht gibt
knopf('Datei')
v.keys('t')
bild('getrennt')
knopf('Einstellungen')
v.keys('d')
bild('Datenübertragung', 1)
v.keys('end', 'ret')                    # COM9
bild('nicht vorhanden')

# Telnet
def telnet():
    c, _ = t.accept()
    c.sendall(b'\xff\xfd\x18\xff\xfb\x01\xff\xfb\x03Willkommen\r\nName: ')
    d = b''
    while b'\r' not in d:
        d += c.recv(100)
    c.sendall(b'\r\n\x1b[32mGru\xc3\x9f \xe2\x94\x80 zur\xc3\xbcck\x1b[0m\r\n')
    time.sleep(2)
    got.append(d)
    c.close()


def verbinden(art, rechner, port, name=''):
    knopf('Datei')
    v.keys('v')
    bild('Verbindung', 1)
    knopf(art)
    v.keys('tab')
    v.type(rechner)
    v.keys('tab', 'ctrl-a', 'delete')
    v.type(str(port))
    if name:
        v.keys('tab')
        v.type(name)
    v.keys('ret')


got = []
t = socket.socket()
t.bind(('127.0.0.1', 0))
t.listen()
threading.Thread(target=telnet, daemon=True).start()
verbinden('Telnet', '10.0.2.2', t.getsockname()[1])
T = 'Terminal - 10.0.2.2'
steht(T, 'Name:', 15)
v.type('xyz')
v.keys('ret')
steht(T, 'Gru\xdf \u2500 zur\xfcck')
steht(T, 'Getrennt - Eingabetaste')
ok(got and b'\xff\xfb\x18' in got[0] and b'xyz\r' in got[0], f'Telnet: {got}')

if ssh:
    verbinden('SSH', '10.0.2.2', ssh, 'probe')
    steht(T, '(J/N)', 40)
    v.type('j')
    steht(T, 'ennwort', 40)
    v.type(kennwort)
    v.keys('ret')
    steht(T, '$', 40)
    v.type('printenv TERM')
    v.keys('ret')
    steht(T, 'xterm', 10)
    v.type('exit')
    v.keys('ret')
    steht(T, 'Getrennt - Eingabetaste', 10)
v.keys('alt-f4')
v.wait('>', 'Ende der Oberflaeche')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')
os.environ['MTOOLS_SKIP_CHECK'] = '1'
d = subprocess.run(['mtype', '-i', v.hd + '@@32256', '::E.BIN'], capture_output=True).stdout
ok(d[:len(daten)] == daten, 'E.BIN auf der Platte')
sys.exit(v.ende('Terminal'))
