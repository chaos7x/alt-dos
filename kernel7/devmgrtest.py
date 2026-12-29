#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Geraete-Manager (DEVMGR) in QEMU: devmgrtest.py BUILD -teile=alt|neu -maus=usb|tablett
[-uefi] [weitere QEMU-Schalter]

Die drei Ansichten, Eigenschaften mit allen Seiten, ein USB-Stick kommt und geht."""
import os, shutil, subprocess, sys, tempfile, time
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


def zeig(n):
    if os.environ.get('ZEIGEN'):
        Bild(v)
        shutil.copy(v.T + '/s.ppm', f'/tmp/devmgr{int(neu)}{n}.ppm')


def tu(was, mal=1):
    v.klick(*(da(was).finde(was) or (1, 1)), mal)
    v.beiseite()


v.type('display devmgr')
v.keys('ret')
b = warte(lambda b: b.finde('Geräte-Manager', 1, TITEL), 'kein Fenster', 15)
v.da(b)
v.beiseite()

# nach Typ: Gruppe auf, Eigenschaften mit drei Seiten
da('Systemgeräte')
ok(not Bild(v).finde('ohne Treiber') or not neu, 'Geraete ohne Treiber')
tu('Netzwerkadapter', 2)
KARTE = 'Red Hat VirtIO' if neu else 'Realtek'
b = da(KARTE)
tu(KARTE, 2)
da('Gerätestatus')
da('betriebsbereit')
b = da('PCI-Bus 0, Gerät')
zeig('a')
v.keys('tab', 'right')
da('ATDOS.SYS (Kernel)')
da('VIONET' if neu else 'RTL8139')
v.keys('right')
da('Ressourcentyp')
da('IRQ')
v.keys('esc')
weg('Ressourcentyp')

# Laufwerke
x, y = da('IDE-ATA').finde('IDE-ATA') or (1, 1)
v.klick(x, y + 16, 2)              # 'Laufwerke'
v.beiseite()
da('SATA-PLATTE' if neu else 'SCSI-PLATTE')
da('QEMU HARDDISK')
tu('QEMU HARDDISK', 2)
da('C: FAT')
v.keys('esc')
weg('Gerätestatus')

# ein Stick kommt und geht, der Baum bleibt auf
v.s.sendall(f'device_add usb-storage,id=st,drive=stick0,bus={BUS}\n'.encode())
b = warte(lambda b: b.finde('QEMU QEMU HARDDISK'), 'Stick fehlt', 15)
ok(b.finde('QEMU HARDDISK'), 'der Baum ist zugegangen')
v.s.sendall(b'device_del st\n')
warte(lambda b: not (b.finde('QEMU QEMU HARDDISK')), 'Stick ist noch da', 15)

# nach Verbindung, nach Ressourcen
tu('Ansicht')
tu('Geräte nach Verbindung')
da('PCI-Bus')
tu('PCI-Bus', 2)
da('ISA')
zeig('b')
tu('Ansicht')
tu('Ressourcen nach Typ')
tu('Interruptanforderung (IRQ)', 2)
da('00  Systemzeitgeber')
tu('Interruptanforderung (IRQ)', 2)
weg('00  Systemzeitgeber')
v.klick(*(da('Speicher').finde('Speicher') or (1, 1)), 2)
v.beiseite()
time.sleep(.5)
zeig('c')
v.keys('f1')
da('Doppelklick', 15)
v.keys('alt-f4')
weg('Doppelklick')
v.keys('alt-f4')
v.wait('>', 'Ende der Oberflaeche')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')
sys.exit(v.ende('Geraete-Manager'))
