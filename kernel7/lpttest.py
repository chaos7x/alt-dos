#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Drucker an USB und im Netz in QEMU.

  lpttest.py verzeichnis usb uhci|ohci|ehci|xhci|nec [-par] [qemu-Schalter]
  lpttest.py verzeichnis netz [qemu-Schalter]

usb: tools/usbprn.py ist der Drucker (braucht QEMU mit usb-redir); er stockt, wird
abgezogen und wieder gesteckt, und jedes Byte muss genau einmal ankommen. -par: dazu
ein Parallelanschluss, der LPT1 behaelt. netz: Gegenstellen fuer Port 9100, LPR und IPP
laufen hier, gedruckt wird mit LPR und ueber NET USE LPT2:."""
import os, random, socket, subprocess, sys, threading, time
from qemutty import Maschine

HIER = os.path.dirname(os.path.abspath(__file__))

b, was, *opt = sys.argv[1:]
m = Maschine()
hd = m.T + '/hd'
daten = random.Random(5).randbytes(300000)
open(m.T + '/z', 'wb').write(daten)
env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
subprocess.run(['cp', b + '/atdos7-hd.img', hd], check=True)
subprocess.run(['mcopy', '-i', hd + '@@32256', m.T + '/z', '::Z.BIN'], check=True, env=env)
q = ['-drive', f'if=ide,index=0,format=raw,file={hd}']


def gleich(name, ist, soll):
    if ist != soll:
        k = next((i for i, (x, y) in enumerate(zip(ist, soll)) if x != y), min(len(ist), len(soll)))
        m.fehler(f'{name}: {len(ist)} Bytes statt {len(soll)}, ab {k} anders')


def frei():
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


def bis(f, sek=20):
    ende = time.time() + sek
    while not f() and time.time() < ende:
        time.sleep(.1)
    return f()


if was == 'usb':
    art = opt.pop(0)
    par = '-par' in opt
    if par:
        opt.remove('-par')
    q += ['-parallel', 'file:' + m.T + '/par' if par else 'none']
    HC = {'uhci': 'piix3-usb-uhci', 'ohci': 'pci-ohci', 'ehci': 'usb-ehci', 'xhci': 'qemu-xhci',
          'nec': 'nec-usb-xhci'}[art]
    while True:                         # zwei Anschluesse hintereinander
        port = frei()
        try:
            socket.create_server(('127.0.0.1', port + 1)).close()
            break
        except OSError:
            pass
    aus = m.T + '/usb'
    p = subprocess.Popen([sys.executable, HIER + '/../tools/usbprn.py', str(port), aus] +
                         {'ehci': ['hs'], 'xhci': ['hs', 'xhci'], 'nec': ['hs', 'xhci']}.get(art, []), stdout=subprocess.DEVNULL)
    time.sleep(.5)

    def sag(wort):
        with socket.create_connection(('127.0.0.1', port + 1)) as s:
            s.sendall(wort.encode())
            return int(s.recv(100))

    def druck():
        return open(aus, 'rb').read()

    at = 0

    def kam(name, soll):
        global at
        bis(lambda: len(druck()) >= at + len(soll))
        time.sleep(.3)
        d = druck()
        gleich(name, d[at:], soll)
        at = len(d)

    try:
        lpt = 'lpt2' if par else 'lpt1'
        m.start('-device', HC + ',id=u', '-chardev', f'socket,id=c,host=127.0.0.1,port={port}',
                '-device', 'usb-redir,chardev=c,bus=u.0', *q, *opt, bis=r'C:\\>')
        t = time.time()
        m.cmd(f'copy /b z.bin {lpt}', '1 Datei.en. kop', sek=60)
        print('  300 KB in %.1f s' % (time.time() - t))
        kam('COPY', daten)
        m.cmd(f'echo Hallo> {lpt}', r'C:\\>')
        kam('ECHO', b'Hallo\n')
        if par:
            m.cmd('echo Welt> lpt1', r'C:\\>')
            time.sleep(1)
            gleich('Parallelanschluss', open(m.T + '/par', 'rb').read(), b'Welt\n')
        m.cmd('echo x> lpt3', '(?i)nicht|ung.ltig|Fehler')
        # langsam, dann nimmt er eine Weile nichts
        sag('slow')
        m.type(f'copy /b z.bin {lpt}')
        m.keys('ret')
        time.sleep(1)
        sag('stall')
        time.sleep(4)
        sag('go')
        m.wait('kop', 'COPY mit Pause', sek=60)
        kam('Pause', daten)
        # im Hintergrund, mittendrin abgezogen: PRINT wartet und macht weiter
        sag('slow')
        m.cmd(f'print /d:{lpt} z.bin', r'C:\\>')
        bis(lambda: len(druck()) > at + 30000)
        sag('unplug')
        time.sleep(3)
        m.cmd(f'echo x> {lpt}', '(?i)nicht|ung.ltig|Fehler')
        sag('go')
        sag('plug')
        kam('PRINT, abgezogen', daten)
        time.sleep(1)
        m.cmd('print', '(?i)leer')
    finally:
        p.kill()
else:
    class Dienst(threading.Thread):
        """nimmt Verbindungen an; daten = was gedruckt wurde, je Auftrag"""

        def __init__(self, f):
            super().__init__(daemon=True)
            self.s = socket.create_server(('127.0.0.1', 0))
            self.port = self.s.getsockname()[1]
            self.f, self.jobs, self.namen = f, [], []
            self.start()

        def run(self):
            while True:
                c, _ = self.s.accept()
                with c, c.makefile('rb') as r:
                    try:
                        self.f(self, c, r)
                    except (OSError, ValueError) as e:
                        self.jobs.append(repr(e).encode())

    def roh(d, c, r):
        d.jobs.append(r.read())

    def lpd(d, c, r):                   # RFC 1179
        z = r.readline()
        if z[:1] == b'\4':
            c.sendall(b'1 Auftrag\n')
            return
        d.namen.append(z[1:-1])
        c.sendall(b'\0')
        while True:
            z = r.readline()
            if not z:
                return
            n, _ = z[1:].split()
            c.sendall(b'\0')
            t = r.read(int(n))
            assert r.read(1) == b'\0'
            c.sendall(b'\0')
            if z[:1] == b'\3':
                d.jobs.append(t)

    def ipp(d, c, r):                   # Print-Job in HTTP-Stuecken
        z = r.readline().split()
        d.namen.append(z[1])
        while r.readline().strip():
            pass
        t = b''
        while True:
            n = int(r.readline(), 16)
            t += r.read(n)
            r.readline()
            if not n:
                break
        k = 8                           # Kopf, dann Attribute bis 03
        while t[k] != 3:
            if t[k] < 16:
                k += 1
                continue
            n = t[k + 1] << 8 | t[k + 2]
            v = t[k + 3 + n] << 8 | t[k + 4 + n]
            k += 5 + n + v
        d.jobs.append(t[k + 1:])
        a = b'\1\1\0\0\0\0\0\1\3'
        c.sendall(b'HTTP/1.1 200 OK\r\nContent-Type: application/ipp\r\nContent-Length: %d\r\n\r\n' % len(a) + a)

    def kam(d, name, soll, n=1):
        bis(lambda: len(d.jobs) >= n, 30)
        if len(d.jobs) != n:
            m.fehler(f'{name}: {len(d.jobs)} Auftraege statt {n}')
        gleich(name, b''.join(d.jobs), soll)
        d.jobs.clear()

    R, L, I = Dienst(roh), Dienst(lpd), Dienst(ipp)
    m.start('-netdev', 'user,id=n', '-device', 'virtio-net-pci,netdev=n', *q, *opt, bis=r'C:\\>')
    m.cmd('ipconfig', r'10\.0\.2\.15')
    ziel = {R: f'tcp://10.0.2.2:{R.port}', L: f'lpr://10.0.2.2:{L.port}/laser', I: f'ipp://10.0.2.2:{I.port}/ipp/print'}
    for d, name in (R, 'tcp'), (L, 'lpr'), (I, 'ipp'):
        m.cmd(f'lpr {ziel[d]} z.bin', '-> ' + name, sek=60)
        kam(d, 'LPR ' + name, daten)
    m.cmd('lpr -q ' + ziel[L], '1 Auftrag')
    for d, name in (R, 'tcp'), (L, 'lpr'), (I, 'ipp'):
        m.cmd(f'net use lpt2: {ziel[d]}', r'C:\\>.*C:\\>|verbunden|umgeleitet|C:\\>', sek=30)
        m.cmd('net use', name + '://')
        t = time.time()
        m.cmd('copy /b z.bin lpt2', '1 Datei.en. kop', sek=60)
        print('  %s: 300 KB in %.1f s' % (name, time.time() - t))
        kam(d, 'COPY ' + name, daten)
        # zwei Programme nacheinander sind zwei Auftraege
        m.cmd('echo eins> lpt2', r'C:\\>')
        m.cmd('echo zwei> lpt2', r'C:\\>')
        kam(d, 'ECHO ' + name, b'eins\nzwei\n', 2)
        m.cmd('print /d:lpt2 z.bin', r'C:\\>')
        kam(d, 'PRINT ' + name, daten)
        m.cmd('net use lpt2: /delete', 'getrennt')
        m.cmd('echo x> lpt2', '(?i)nicht|ung.ltig|Fehler')
    if {*L.namen} != {b'laser'} or {*I.namen} != {b'/ipp/print'}:
        m.fehler(f'Namen: {L.namen} {I.namen}')
time.sleep(1)
m.keys('ctrl-alt-delete')
m.aus([hd])
if m.bad:
    print(m.text()[-1800:])
sys.exit(m.ende(' '.join(['Drucker', *sys.argv[2:]])))
