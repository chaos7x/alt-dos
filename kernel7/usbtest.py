#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""USB: Tastatur und Sticks, Ein- und Abstecken, Start vom Stick.

  usbtest.py verzeichnis art [-hub] [-start] [-uefi] [qemu-Schalter]

  verzeichnis: Ausgabe von build.sh; art: uhci, ohci, ehci (mit Begleitern),
  xhci, nec. -hub: beides hinter einem Hub, -start: keine Festplatte, der
  Stick ist das Startlaufwerk. Getippt wird auf der USB-Tastatur."""
import os, random, subprocess, sys, time
from qemutty import Maschine

b, art, *opt = sys.argv[1:]
hub, start = ('-hub' in opt), ('-start' in opt)
opt = [o for o in opt if o not in ('-hub', '-start')]
ICH = 'masterbus=u.0,addr=1d'
HC = {'uhci': ['piix3-usb-uhci,id=u'], 'ohci': ['pci-ohci,id=u'],
      'ehci': ['ich9-usb-ehci1,id=u,addr=1d.7,multifunction=on',
               f'ich9-usb-uhci1,{ICH}.0,multifunction=on,firstport=0',
               f'ich9-usb-uhci2,{ICH}.1,firstport=2',
               f'ich9-usb-uhci3,{ICH}.2,firstport=4'],
      'xhci': ['qemu-xhci,id=u'], 'nec': ['nec-usb-xhci,id=u']}[art]
port = '1.' if hub else ''
env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
m = Maschine()
hd, st, st2 = (m.T + '/' + n for n in ('hd', 'stick', 'stick2'))
daten = random.Random(3).randbytes(1500000)
open(m.T + '/z', 'wb').write(daten)


def run(*a):
    subprocess.run(a, check=True, env=env, stdout=subprocess.DEVNULL)


run('cp', b + '/atdos7-hd.img', hd)
for f, typ in (st, '16'), (st2, '32'):  # ohne Partitionstabelle
    run('truncate', '-s', '64M', f)
    run('mkfs.fat', '-F', typ, '-I', '-n', 'STICK' + typ, f)
    run('mcopy', '-i', f, m.T + '/z', '::Z.BIN')


def stick(p):
    return f'usb-storage,id=stick,bus=u.0,port={p},drive=u0'


q = [x for d in HC for x in ('-device', d)]
if hub:
    q += ['-device', 'usb-hub,bus=u.0,port=1']
q += ['-device', f'usb-kbd,id=tast,bus=u.0,port={port}1',
      '-drive', f'if=none,id=u0,format=raw,file={hd if start else st}',
      '-drive', f'if=none,id=u1,format=raw,file={st2}',
      '-device', stick(port + '2') + (',bootindex=0' if start else '')]
if not start:
    q += ['-drive', f'if=ide,index=0,format=raw,file={hd}']
m.start(*q, *opt, bis=r'C:\\>')




def mon(s):
    m.s.sendall((s + '\n').encode())
    time.sleep(.1)


if start:
    m.cmd('vol c:', 'AT-DOS7')
    m.cmd('copy c:\\cmd.exe c:\\neu.exe', r'C:\\>')
    m.cmd('fc /b c:\\cmd.exe c:\\neu.exe', 'keine Unterschiede|identisch|gleich')
    m.cmd('del c:\\neu.exe', r'C:\\>')
else:
    m.cmd('dir e:', r'Z\.BIN')
    t = time.time()
    m.cmd('copy e:\\z.bin c:\\', '1 Datei.en. kop', sek=60)
    print('  Lesen %.1f s' % (time.time() - t), end='')
    t = time.time()
    m.cmd('copy c:\\z.bin e:\\y.bin', '1 Datei.en. kop', sek=60)
    print(', Schreiben %.1f s' % (time.time() - t))
    time.sleep(5)                       # wieder sauber abgemeldet
    # abziehen: das Laufwerk ist weg, das andere bekommt denselben Buchstaben
    mon('device_del stick')
    time.sleep(1.5)
    m.cmd('dir e:', '(?i)ung.ltig|nicht|Fehler')
    mon('device_add ' + stick(port + '2').replace('=u0', '=u1'))
    time.sleep(1.5)
    m.cmd('dir e:', 'STICK32')
    m.cmd('md e:\\neu', r'C:\\>')
    m.cmd('copy c:\\z.bin e:\\neu\\x.bin', '1 Datei.en. kop', sek=60)
    # mitten im Kopieren abziehen (gebremst, sonst ist es zu schnell fertig);
    # danach geht alles weiter
    mon('block_set_io_throttle u1 1000000 0 0 0 0 0')
    m.type('copy e:\\z.bin e:\\weg.bin')
    m.keys('ret')
    time.sleep(.15)
    mon('device_del stick')
    m.wait('Abgezogen|Lesefehler', 'Abziehen beim Kopieren')
    m.cmd('echo weiter', '\nweiter')
# Tastatur wechseln
mon('device_del tast')
time.sleep(1)
m.cmd('echo eins', '\neins')            # die am 8042
mon(f'device_add usb-kbd,id=tast,bus=u.0,port={port}1')
time.sleep(1.5)
m.cmd('echo zwei', '\nzwei')
m.cmd('mem', 'frei')
time.sleep(4)
m.keys('ctrl-alt-delete')
m.aus([hd])
if not start:
    for f, n in (st, 'Y.BIN'), (st2, 'NEU/X.BIN'):
        r = subprocess.run(['mtype', '-i', f, '::' + n], capture_output=True, env=env)
        if r.stdout != daten:
            m.fehler(f'{n} auf {f[-6:]} stimmt nicht')
        r = subprocess.run(['fsck.fat', '-n', f], capture_output=True)
        s = r.stdout.decode('latin-1')
        if f == st and r.returncode:    # der andere wurde abgezogen
            m.fehler(s)
if m.bad:
    print(m.text()[-1500:])
sys.exit(m.ende(' '.join(['USB', *sys.argv[2:]])))
