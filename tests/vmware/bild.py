#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# bild.py : Aufloesung der Oberflaeche folgt dem Fenster des Wirts, dazu die
# Zwischenablage in der Oberflaeche (etwa 1 Minute)
import sys, time
from vm import *
v = VM('bild', an, mem=64)
assert v.wart('OK ATR toolbox-dnd', 40)
v.frage('toolbox-dnd', 'Capabilities_Register')
v.wart('copypaste_version 4', 5)
v.soll('Wunsch vor der Oberflaeche', v.frage('toolbox-dnd', 'Resolution_Set 1237 777') and
       v.wart('TCLO toolbox-dnd OK \n', 3))
v.tipp('gui notepad')
for i in range(25):
    time.sleep(1)
    s = v.bild('gui')
    if s == (1232, 777):
        break
v.soll('Oberflaeche uebernimmt ihn', s == (1232, 777), s)
time.sleep(1)
v.bild('gui1')


def stell(w, h, soll, topo=0):
    v.frage('toolbox-dnd', ('DisplayTopology_Set 1 , 0 0 %d %d' if topo else 'Resolution_Set %d %d') % (w, h))
    for i in range(8):
        time.sleep(1)
        s = v.bild('g%dx%d' % (w, h))
        if s == soll:
            break
    v.soll('%d x %d' % (w, h), s == soll, s)


stell(900, 650, (896, 650))
stell(2880, 1800, (1920, 1200), 1)
stell(1024, 768, (1024, 768))
stell(300, 200, (640, 480))
stell(1500, 844, (1496, 844))
v.key('alt-esc')
time.sleep(1.5)
v.bild('text')
v.frage('toolbox-dnd', 'Resolution_Set 1100 700')
time.sleep(4)
v.bild('text2')
v.key('alt-esc')
time.sleep(4)
s = v.bild('zurueck')
v.soll('hinten gewuenscht, vorn eingestellt', s == (1096, 700), s)
v.ablage('Gr\u00fc\u00dfe\nvom Mac', 21)
time.sleep(1)
v.key('shift-insert')
time.sleep(1)
v.bild('notiz')
v.key('home', 'shift-end', 'ctrl-insert')
time.sleep(.5)
r = v.will(22)
v.soll('Text aus NOTEPAD', r == b'vom Mac\0', r)
v.key('up', 'home', 'shift-end', 'ctrl-insert')
time.sleep(.5)
r = v.will(23)
v.soll('mit Umlauten', r == 'Gr\u00fc\u00dfe\0'.encode(), r)
v.soll('Kanal lebt', v.frage('toolbox-dnd', 'ping'))
v.ende()
