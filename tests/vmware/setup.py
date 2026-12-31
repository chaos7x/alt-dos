#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# setup.py neu|alt|ohne : Setup-CD im QEMU, je Lauf unter einer Minute.
# neu = Platte formatieren, alt = Installation ohne die Werkzeuge
# aktualisieren, ohne = ebenso im gewoehnlichen QEMU ohne VMware: dort darf
# SETUP nichts davon eintragen
import sys, time
from vm import *
A = sys.argv[1]
v = VM('setup', None if A == 'neu' else lambda c: ''.join(z for z in c.splitlines(True) if 'VMTOOLS' not in z),
       boot='d', args=('-cdrom', BAUM + '/build/atdos-cd.iso'),
       **(dict(vga='std', qemu='qemu-system-i386') if A == 'ohne' else {}))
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
for z in ('DEVICE=VMSVGA.SYS', 'DEVICE=VMTOOLS.SYS', 'RUN=VMTOOLS.EXE'):
    v.soll('%s %s' % (A, z), c.count(z) == (0 if A == 'ohne' else 1), c.count(z))
v.ende()
