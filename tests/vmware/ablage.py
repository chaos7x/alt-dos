#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# ablage.py : Zwischenablage in beide Richtungen, Textsitzung (EDIT) und
# Oberflaeche (Editor NOTEPAD), etwa 1 Minute
import sys, time
from vm import *
v = VM('ablage', lambda c: an(c, 'DEVICE=VMSVGA.SYS'))
assert v.wart('OK ATR toolbox-dnd', 40)
v.frage('toolbox-dnd', 'Capabilities_Register')
v.soll('ohne VMSVGA.SYS keine Aufloesung', v.wart('copypaste_version', 5) and 'resolution_set' not in v.log())
v.soll('leere Ablage', v.will(1) is None)
T = 'Gr\u00fc\u00dfe \u201eaus\u201c macOS \u2013 100 \u20ac\nZeile 2: \u00e4\u00f6\u00fc'
v.ablage(T, 2, b'{\\rtf1 egal}' * 3)
time.sleep(1)
v.soll('eigener Text kommt nicht zurueck', v.will(3) is None)
v.tipp('edit c:\\o\\a.txt')
time.sleep(1.5)
v.key('shift-insert')
time.sleep(.5)
v.bild('edit')
v.key('ctrl-s')
time.sleep(1)
v.key('home', 'home', 'home', 'shift-end', 'ctrl-insert')
time.sleep(.5)
for i in range(8):                  # EDIT speichert noch, wenn der Rechner viel tut
    r = v.will(4)
    if r is not None:
        break
    time.sleep(.5)
v.soll('Text aus EDIT', isinstance(r, bytes) and r.endswith(b'\0') and
       (r[:-1].decode() in ('Gr\u00fc\u00dfe "aus" macOS - 100 EUR', 'Zeile 2: \u00e4\u00f6\u00fc')), r)
v.soll('gleich noch einmal gefragt', v.will(5) == r)     # so fragt Fusion
time.sleep(10)
v.soll('danach unveraendert', v.will(55) is None)
G = ''.join('Zeile %04d \u00e4\n' % i for i in range(5000))      # 80 KB: Anfang zaehlt
v.ablage(G[:60000], 6)
time.sleep(1)
v.key('end')
v.key('shift-insert')
time.sleep(1)
v.bild('gross')
v.soll('Kanal lebt', v.frage('toolbox-dnd', 'Set_Option copypaste 0'))
v.ablage('verboten', 7)
time.sleep(.5)
ab = len(v.log())
v.frage('toolbox-dnd', 'Set_Option copypaste 2')
v.soll('nach dem Einschalten neu angeboten', v.wart('copypaste_version 4', 5, ab))
v.ablage('erlaubt \u2588', 8)
v.key('ctrl-s')
time.sleep(4)
a = v.get('O/A.TXT')
v.soll('EDIT hat den Text', a.startswith('Gr\u00fc\u00dfe "aus" macOS - 100 EUR\r\nZeile 2: \u00e4\u00f6\u00fc'.encode('cp437')), a[:80])
i = a.find(b'Zeile 0000')
v.soll('grosser Text, 16 KB', i > 0 and b'Zeile 1000 \x84\r\n' in a[i:] and 16000 < len(a) - i <= 16500, (i, len(a)))
v.ende()
