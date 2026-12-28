#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Diagnose (SYSINFO) in QEMU: devtest.py BUILD -teile=alt|neu -maus=usb|tablett
[-uefi] [weitere QEMU-Schalter]

Alle Seiten aufschlagen, Geraete mit ihren Treibern vergleichen, einen USB-Stick
ein- und abstecken, die Eigenschaften ansehen, den Bericht speichern und dessen
Inhalt sowie den von LSPCI an der Platte pruefen."""
import os, subprocess, sys, tempfile, time
from guitty import TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]
neu = '-teile=neu' in opt
opt = [x for x in opt if not x.startswith('-teile=')]
T = tempfile.mkdtemp()


def platte(name, mb=16):
    """leere Platte mit einer FAT-Partition ueber alles"""
    with open(f'{T}/{name}', 'wb') as f:
        f.truncate(mb << 20)
    subprocess.run(['mformat', '-i', f'{T}/{name}', '-v', name[:8].upper(), '::'], check=True)
    return f'if=none,id={name},format=raw,file={T}/{name}'


# (Geraet, Art, Treiber) auf der Seite "Geraete" und im Bericht
WAS = [('IDE-Controller', 'IDE'), ('Tastatur', 'KBD'), ('Diskettencontroller', 'FLOPPY')]
for i in range(4):                      # abziehen nimmt QEMU die Platte gleich mit weg
    opt += ['-drive', platte(f'stick{i}')]
if neu:
    opt += ['-device', 'ich9-ahci,id=ah', '-drive', platte('sata'), '-device',
            'ide-hd,drive=sata,bus=ah.0,model=SATA-PLATTE', '-device', 'qemu-xhci,id=x',
            '-drive', platte('nvm'), '-device', 'nvme,drive=nvm,serial=1',
            '-nic', 'user,model=virtio-net-pci', '-device', 'AC97']
    WAS += [('SATA-Controller', 'AHCI'), ('USB-Controller', 'XHCI'), ('NVMe-Laufwerk', 'NVME'),
            ('Netzwerkkarte', 'VIONET'), ('Soundkarte', 'AC97')]
    BUS, SEITE = 'x.0', 'Red Hat QEMU xHCI'
else:
    opt += ['-device', 'sb16', '-device', 'lsi53c895a,id=n', '-drive', platte('scsi'),
            '-device', 'scsi-hd,drive=scsi,bus=n.0,product=SCSI-PLATTE',
            '-cdrom', build + '/atdos7-cd.iso', '-boot', 'c', '-nic', 'user,model=rtl8139']
    WAS += [('SCSI-Controller', 'NCR8XX'), ('USB-Controller', 'UHCI'),
            ('Netzwerkkarte', 'RTL8139'), ('Soundkarte', 'SB')]
    BUS, SEITE = 'usb-bus.0', 'Intel 82371SB USB'
v = Oberflaeche(build, opt)
ok = v.ok


def warte(f, was, sek=8):
    if v.bad > 4:                       # der Rest waeren nur Folgen
        sys.exit(v.ende('Diagnose'))
    bis = time.time() + sek
    while True:
        b = Bild(v)
        r = f(b)
        if r or time.time() > bis:
            ok(r, was)
            return b
        time.sleep(.1)


def da(was, sek=8):
    return warte(lambda b: b.finde(was), f'"{was}" fehlt', sek)


def weg(was, sek=8):
    return warte(lambda b: not b.finde(was), f'"{was}" ist noch da', sek)


def mon(s):
    v.s.sendall(s.encode() + b'\n')
    time.sleep(.3)


def seite(name, kopf):
    v.klick(*(da(name).finde(name) or (1, 1)))
    v.beiseite()
    return da(kopf)


v.cmd('start cmd', '>')
time.sleep(.5)
v.keys('alt-esc')
time.sleep(.3)
v.cmd('lspci -k > pci.txt', '>')
v.type('display sysinfo')
v.keys('ret')
b = warte(lambda b: b.finde('AT-DOS-Diagnose', 1, TITEL), 'kein Fenster', 15)
v.da(b)
v.beiseite()

b = seite('Laufwerke', 'Physische Platten')
ok(b.finde('SATA-PLATTE' if neu else 'SCSI-PLATTE'), 'Laufwerke: Platte')
seite('System', 'Koprozessor')
seite('Umgebung', 'COMSPEC')
seite('Netzwerk', 'Physische Adresse (MAC)')
seite('Dienste', 'Druckwarteschlange')
seite('Ressourcen', 'Interrupts (IRQ)')
b = seite('Treiber', 'Diskettenlaufwerke')
for _, t in WAS:
    ok(b.finde(t), f'Treiber: {t} fehlt')
b = seite('Geräte', 'Anschluss')
ok(b.finde(SEITE), 'Geraete: USB-Controller fehlt')

# USB-Stick: kommt von selbst unter seinen Controller, geht von selbst
mon('device_add usb-storage,id=st,drive=stick0,bus=' + BUS)
b = da('USBSTOR', 15)
p, q = b.finde(SEITE), b.finde('USBSTOR')
ok(p and q and 0 < q[1] - p[1] < 60, f'Stick steht nicht beim Controller: {p}, {q}')
v.klick(*(q or (1, 1)), 2)
b = da('Treiber:')
ok(b.finde('USBSTOR'), 'Eigenschaften')
v.keys('esc')
weg('Treiber:')
v.beiseite()
mon('device_del st')
weg('USBSTOR', 15)

# Dreimal hintereinander stecken: es darf nichts liegen bleiben
for i in range(1, 4):
    mon(f'device_add usb-storage,id=st{i},drive=stick{i},bus=' + BUS)
    da('USBSTOR', 15)
    mon(f'device_del st{i}')
    weg('USBSTOR', 15)

# Bericht
v.klick(*(da('Bericht...').finde('Bericht...') or (1, 1)))
da('SYSINFO.TXT')
v.keys('ret')
da('Jetzt ansehen?', 20)
v.klick(*(da('Nein').finde('Nein') or (1, 1)))
weg('Jetzt ansehen?')
v.keys('alt-f4')
v.wait('>', 'Ende der Oberflaeche')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')

os.environ['MTOOLS_SKIP_CHECK'] = '1'


def lies(n):
    return subprocess.run(['mtype', '-i', v.hd + '@@32256', '::' + n],
                          capture_output=True).stdout.decode('cp437')


r, pci = lies('SYSINFO.TXT'), lies('PCI.TXT')
if os.environ.get('ZEIGEN'):
    print(r, pci)
for art, t in WAS:
    ok(any(art in z and t in z for z in r.split('\n')), f'Bericht: {art} mit {t} fehlt')
ok(neu or 'CD-Laufwerk' in r.split('[Geräte]')[1].split('[Anzeige]')[0], 'Bericht: CD-Laufwerk')
ok('USBSTOR' not in r, 'Bericht: der Stick ist noch da')
ok('Treiber geladen: ' + ('AHCI' if neu else 'NCR8XX') in pci, 'LSPCI: Treiber')
sys.exit(v.ende('Diagnose'))
