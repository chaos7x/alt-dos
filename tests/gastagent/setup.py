#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# setup.py neu|alt|aus|ohne : Setup-CD in einer VM wie in Proxmox, je Lauf
# unter einer Minute. neu = Platte formatieren, alt = Installation ohne
# RUN=QEMUGA.EXE aktualisieren, aus = Treiber an, Agent vom Benutzer mit REM
# abgeschaltet (bleibt so), ohne = VM ohne seriellen VirtIO-Anschluss
import os, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../vmware'))
from vm import *
A = sys.argv[1]


def conf(c):
    if A == 'alt':
        return ''.join(z for z in c.splitlines(True) if 'QEMUGA' not in z and 'VIOSER' not in z)
    if A == 'aus':
        return c.replace('REM DEVICE=VIOSER.SYS', 'DEVICE=VIOSER.SYS', 1)
    return c


v = VM('gsetup', None if A == 'neu' else conf, boot='d', vga='std', args=('-cdrom', BAUM + '/build/atdos-cd.iso') +
       (() if A == 'ohne' else (
           '-device', 'virtio-serial-pci,id=qga0', '-chardev', 'null,id=c0',
           '-device', 'virtserialport,bus=qga0.0,chardev=c0,name=org.qemu.guest_agent.0')))
v.key(*['ret'] * 6)                 # von der CD starten
time.sleep(12)
for i in range(2):                  # Sprache, Begruessung
    v.key('ret')
    time.sleep(1.5)
if A == 'neu':
    v.key('down', 'ret')
    time.sleep(1.5)
    v.key('ret')
    time.sleep(6)
    v.key('j', 'ret')
    time.sleep(4)
else:
    v.key('ret')
    time.sleep(2.5)
v.bild('bereit')
v.key('ret')
time.sleep(20)
v.bild('ende')
c = v.get('CONFIG.SYS').decode('latin-1').splitlines()
for z, n in (('DEVICE=VIOSER.SYS', A != 'ohne'), ('RUN=QEMUGA.EXE', A in ('neu', 'alt')), ('RUN=VMTOOLS.EXE', 0)):
    v.soll('%s %s' % (A, z), c.count(z) == n, c.count(z))
v.soll('Dateien', len(v.get('DOS/SYSTEM/VIOSER.SYS')) > 1000 and len(v.get('DOS/SYSTEM/QEMUGA.EXE')) > 9000)
v.ende()
