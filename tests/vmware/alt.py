#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# alt.py : der Wirt antwortet nicht auf das Ping der Fassung 4 -> VMTOOLS geht
# zur alten Art (Fassung 1, ohne Pakete) ueber; Text in beide Richtungen;
# spaetes Paket der Fassung 4 -> zurueck. Dazu VMTOOLS /S. Etwa 1 Minute
import os, time
from vm import *
def leg(n, t):
    with open(v.w + '/' + n + '.neu', 'wb') as f:
        f.write(t)
    os.rename(v.w + '/' + n + '.neu', v.w + '/' + n)
v = VM('alt', lambda c: an(c, 'DEVICE=VMSVGA.SYS'))
leg('stumm', b'x')
assert v.wart('OK ATR toolbox-dnd', 40)
v.frage('toolbox-dnd', 'Capabilities_Register')
v.frage('toolbox-dnd', 'Set_Option copypaste 1')
v.soll('faellt auf Fassung 1 zurueck', v.wart('copypaste_version 1', 40))
T = 'Gr\u00fc\u00dfe vom Mac'
leg('wirt', T.encode())
leg('maus', b'x')
time.sleep(2)
v.tipp('edit c:\\o\\a.txt')
time.sleep(1.5)
v.key('shift-insert', 'ctrl-s')
time.sleep(1.5)
v.key('home', 'shift-right', 'shift-right', 'shift-right', 'shift-right', 'shift-right', 'ctrl-insert')
time.sleep(.5)
os.unlink(v.w + '/maus')
time.sleep(1)
g = open(v.w + '/gast', 'rb').read() if os.path.exists(v.w + '/gast') else None
v.soll('Text des Gastes', g == 'Gr\u00fc\u00dfe'.encode(), g)
os.unlink(v.w + '/stumm')
ab = len(v.log())
v.ablage('wieder neu', 5)
v.soll('Paket der Fassung 4: zurueck', v.wart('copypaste_version 4', 5, ab))
v.key('alt-f4')
time.sleep(1)
v.tipp('vmtools /s')
time.sleep(2)
v.bild('stand')
time.sleep(2)
a = v.get('O/A.TXT')
v.soll('Text des Wirts', a.startswith('Gr\u00fc\u00dfe vom Mac'.encode('cp437')), a[:60])
print(v.get('DOS/SYSTEM/VMTOOLS.LOG').decode('cp437'))
v.ende()
