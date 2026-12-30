#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Nachrichten im Netz (NETBIOS.EXE, NET SEND, NET NAME, POPUP) in QEMU.

  msgtest.py verzeichnis [qemu-Schalter]

Zwei Maschinen und dieser Rechner (tests/netbios/nachr.py) an einer Bruecke in einem
eigenen Netz-Namensraum (braucht root). Links Text, rechts die Oberflaeche: an einen
Namen, an die Arbeitsgruppe, zurueck, lange Texte, und POPUP kommt von selbst."""
import fcntl, os, signal, socket, struct, subprocess, sys, time
from guitty import Bild, Oberflaeche, TITEL
from qemutty import Maschine

HIER = os.path.dirname(os.path.abspath(__file__))
b, *opt = sys.argv[1:]
signal.signal(signal.SIGTERM, lambda *a: sys.exit('abgebrochen'))

os.unshare(os.CLONE_NEWNET)
with socket.socket() as so:
    an = lambda n: fcntl.ioctl(so, 0x8914, struct.pack('16sH14x', n, 0x1043))
    an(b'lo')
    fcntl.ioctl(so, 0x89A0, b'br9')
    for n in b'tapa', b'tapb':
        t = os.open('/dev/net/tun', os.O_RDWR)
        fcntl.ioctl(t, 0x400454CA, struct.pack('16sH22x', n, 0x1002))
        fcntl.ioctl(t, 0x400454CB, 1)           # bleibt, bis der Namensraum endet
        os.close(t)
        fcntl.ioctl(so, 0x89A2, struct.pack('16si20x', b'br9', socket.if_nametoindex(n.decode())))
        an(n)
    ip = lambda x: struct.pack('16sHH4s16x', b'br9', 2, 0, socket.inet_aton(x))
    fcntl.ioctl(so, 0x8916, ip('10.9.0.1'))
    fcntl.ioctl(so, 0x891C, ip('255.255.255.0'))
    an(b'br9')

LANG = 'Zeile eins\nzwei mit Umlauten äöüß ' + 'x' * 300 + ' ENDE'


def nachr(*a):
    r = subprocess.run([sys.executable, HIER + '/../tests/netbios/nachr.py', *a],
                       capture_output=True, text=True, timeout=30)
    if r.returncode:
        links.fehler('nachr.py ' + a[0] + ': ' + r.stdout + r.stderr[-300:])


def weg():
    time.sleep(1)                       # so lange nimmt POPUP keine Taste
    links.keys('ret')
    links.sieht('Sitzung 1 CMD', 'zurueck nach POPUP')


def konf(hd, name, ip):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    s = subprocess.run(['mtype', '-i', hd + '@@32256', '::CONFIG.SYS'], capture_output=True, env=env).stdout
    s = s.replace(b'\r\nRUN=DHCP.EXE\r\n', f'\r\nSET HOSTNAME={name}\r\nRUN=DHCP.EXE /IP:{ip}/24\r\n'.encode())
    if b'\r\nRUN=NETBIOS' not in s:
        s += b'RUN=NETBIOS.EXE\r\n'
    subprocess.run(['mcopy', '-o', '-i', hd + '@@32256', '-', '::CONFIG.SYS'], input=s, check=True, env=env)


def netz(tap, mac):
    return ['-netdev', f'tap,id=n,ifname={tap},script=no,downscript=no', '-device',
            f'rtl8139,netdev=n,mac=52:54:00:00:09:{mac:02}']


links = Maschine()
hd = links.T + '/hd'
subprocess.run(['cp', b + '/atdos7-hd.img', hd], check=True)
konf(hd, 'LINKS', '10.9.0.11')
links.start('-drive', f'if=ide,index=0,format=raw,file={hd}', *netz('tapa', 11), *opt, bis=r'C:\\>')
time.sleep(3)                           # der Dienst meldet erst seine Namen an
links.cmd('net name', '(?s)LINKS.*WORKGROUP')

# --- vom Linux-Rechner: kein GUI, also eine Textsitzung
nachr('send', '10.9.0.11', 'LINKS', 'Hallo links', 'MARTHA')
links.sieht('(?s)Nachricht von MARTHA an LINKS.*Hallo links', 'POPUP im Textmodus')
weg()
nachr('gruppe', '10.9.0.255', 'WORKGROUP', 'An alle', 'MARTHA')
links.sieht('(?s)von MARTHA an WORKGROUP.*An alle', 'Nachricht an die Arbeitsgruppe')
weg()
nachr('send', '10.9.0.11', 'LINKS', LANG, 'MARTHA')
links.sieht('(?s)Zeile eins.*zwei mit Umlauten äöüß.*xxx.*ENDE', 'lange Nachricht')
weg()

# --- hin: Linux horcht
p = subprocess.Popen([sys.executable, '-u', HIER + '/../tests/netbios/nachr.py', 'hoeren', 'PINGU', 'WORKGROUP', '40'],
                     stdout=subprocess.PIPE, text=True)
time.sleep(.5)
links.cmd('net send pingu Gruss vom PC', 'zugestellt an PINGU')
links.cmd('net send niemand Hallo', '(?i)2273|nicht (gefunden|erreich)')
links.cmd('net send * Rundruf', 'ging an die Arbeitsgruppe')
links.cmd('net name hugo /add', 'HUGO bekommt', sek=30)
nachr('send', '10.9.0.11', 'HUGO', 'an Hugo')
links.sieht('(?s) an HUGO.*an Hugo', 'zweiter Name')
weg()
links.cmd('net name hugo /delete', 'HUGO wurde abgemeldet')
p.terminate()
aus = p.communicate()[0]
for t in 'Gruss vom PC', 'Rundruf':
    if t not in aus:
        links.fehler(f'Linux hat "{t}" nicht bekommen: {aus[-600:]}')
links.cmd('net send links Selbst', 'zugestellt an')      # an sich selbst
links.sieht('(?s)von LINKS an LINKS.*Selbst', 'Nachricht an sich selbst')
weg()

# --- zweite Maschine mit Oberflaeche
rechts = Oberflaeche(b, [*netz('tapb', 12), *opt], lambda hd: konf(hd, 'RECHTS', '10.9.0.12'))


def warte(f, was, sek=15):
    ende = time.time() + sek
    while time.time() < ende:
        r = f(Bild(rechts))
        if r:
            return r
        time.sleep(.2)
    if 'BILD' in os.environ:             # zum Ansehen
        rechts.s.sendall(f'screendump {os.environ["BILD"]}\n'.encode())
        time.sleep(1)
    rechts.fehler(was)


time.sleep(3)
rechts.type('gui')
rechts.keys('ret')
warte(lambda x: x.finde('Programm-Manager', 1, TITEL), 'GUI startet')
links.cmd('net send rechts Hallo rechts', 'zugestellt an', sek=30)
q = warte(lambda x: x.finde('Hallo rechts'), 'POPUP kommt nicht')
warte(lambda x: x.finde('Nachrichten - RECHTS (1)', 1, TITEL), 'Titel')
rechts.keys('ctrl-r')
warte(lambda x: x.finde('Nachricht senden', 1, TITEL), 'Dialog zum Antworten')
rechts.type('Danke zurück')
rechts.keys('alt-s')
links.sieht('(?s)von RECHTS an LINKS.*Danke zurück', 'Antwort')
weg()
warte(lambda x: not x.finde('Nachricht senden', 1, TITEL), 'Dialog bleibt offen')
rechts.keys('delete')
warte(lambda x: not x.finde('Nachrichten', 1, TITEL) and not x.finde('Hallo rechts'),
      'POPUP geht nach der letzten Nachricht')
links.bad += rechts.bad
rechts.q.kill()
time.sleep(1)
links.keys('ctrl-alt-delete')
links.aus([hd])
if links.bad:
    print(links.text()[-1500:])
sys.exit(links.ende(' '.join(['Nachrichten', *opt])))
