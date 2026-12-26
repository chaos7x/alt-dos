#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Sitzungen: START, Alt+Esc, Strg+Esc, Strg+C, Titel und Vollbild je Sitzung.

    sesstest.py bauverzeichnis [QEMU-Schalter]

Welche Sitzung vorn ist, zeigt nur das Bild der Karte: am Debugport kommen
alle zusammen an."""
import re, shutil, subprocess, sys
from qemutty import Maschine

v = Maschine()
hd = v.T + '/hd.img'
shutil.copy(sys.argv[1] + '/atdos7-hd.img', hd)
opt = ['-hda', hd, '-boot', 'c', *sys.argv[2:]]
cmd, keys = v.cmd, v.keys


def sieht(want, was):
    v.sieht(want, was, 5)


def titel(nr, name, was):
    sieht(rf'^ AT-DOS \S+ │ Sitzung {nr} {re.escape(name)}\s*\n', was)


def frei():
    m = cmd('mem', r'Verfügbar +([\d.]+)K(.|\n)*?\\>')
    return int(m.group(1).replace('.', '')) if m else 0


def start(was, nr, name):
    v.type('start ' + was)
    keys('ret')
    titel(nr, name, 'START ' + was)


v.start(*opt)
titel(1, 'CMD', 'Titel der ersten')
sieht(r'Alt\+Esc: Sitzung wechseln .* Min\s*$', 'Statuszeile')
cmd('cls', '>')
cmd('echo eins', r'eins\n[^\n]*>')
vorher = frei()

# zweite Sitzung: eigenes Bild, eigene Tasten
start('cmd', 2, 'CMD.EXE')
cmd('', '>')
cmd('echo zwei', r'zwei\n[^\n]*>')
if 'eins' in v.bild():
    v.fehler('das Bild der ersten steht in der zweiten')
v.type('dir')
keys('alt-esc')
titel(1, 'CMD', 'Alt+Esc')
sieht('eins', 'Bild der ersten')
if 'zwei' in v.bild():
    v.fehler('das Bild der zweiten steht in der ersten')
cmd('ps /a', r'(?s)\? [^\n]*CONHOST.* S1 [^\n]*CMD\.EXE.* S2 [^\n]*CMD\.EXE.*>')
mit = frei()
keys('alt-esc')
titel(2, 'CMD.EXE', 'Alt+Esc zurück')
sieht(r'>dir\s*\n', 'angefangene Zeile')
keys('esc')
cmd('title Zweite', '>')
titel(2, 'Zweite', 'TITLE')

# Vollbild bleibt in seiner Sitzung
v.type('start edit c:\\autoexec.cmd')
keys('ret')
sieht('(?i)autoexec.cmd', 'EDIT in Sitzung 3')
if 'Sitzung' in v.bild():
    v.fehler('Titelzeile im Vollbild')
keys('alt-esc')
titel(1, 'CMD', 'von EDIT zur ersten')
keys('shift-alt-esc')
sieht('(?i)autoexec.cmd', 'Umschalt+Alt+Esc zu EDIT')

# Liste
keys('ctrl-esc')
sieht(r'Sitzungen(.|\n)* 1  CMD\s*\n +2  Zweite\s*\n +3  EDIT.EXE', 'Liste')
keys('esc')
sieht('(?i)autoexec.cmd', 'Liste verlassen')
keys('ctrl-esc')
sieht('Eingabe: nach vorn', 'Liste')
keys('up', 'ret')
titel(2, 'Zweite', 'Auswahl')
keys('ctrl-esc')
sieht('Eingabe: nach vorn', 'Liste')
keys('down', 'delete')
sieht(r' 2  Zweite\s*\n\s*\n', 'EDIT aus der Liste beendet')
keys('alt-esc')
titel(2, 'Zweite', 'Alt+Esc schließt die Liste')

# Strg+C nur an die Sitzung vorn; ohne CMD darin endet sie
start('sort', 3, 'SORT.EXE')
keys('alt-esc')
titel(1, 'CMD', 'von SORT zur ersten')
v.type('muell')
keys('ctrl-c')
cmd('', '>')
keys('ctrl-esc')
sieht(' 3  SORT.EXE', 'SORT läuft trotz Strg+C in der ersten')
keys('esc', 'shift-alt-esc')
titel(3, 'SORT.EXE', 'zu SORT')
keys('ctrl-c')
titel(1, 'CMD', 'Strg+C beendet SORT, davor war die erste vorn')
keys('alt-esc')
titel(2, 'Zweite', 'Alt+Esc danach')
v.type('exit')
keys('ret')
titel(1, 'CMD', 'EXIT')
cmd('detach sort', r'>')
cmd('cls', '>')
nach = frei()
print(f'  verfügbar: {vorher} KB, mit zweitem CMD {mit}, am Ende {nach}')
if nach + 16 < vorher:
    v.fehler('Speicher bleibt liegen')
keys('ctrl-alt-delete')
v.aus([hd])

# ohne Konsolendienst: kein Titel, sonst wie immer
subprocess.run(['mdel', '-i', hd + '@@32256', '::DOS/SYSTEM/CONHOST.EXE'],
               check=True)
v.at = 0
v.start(*opt, bis=r'CONHOST.EXE startet nicht(.|\n)*\\>')
v.type('start cmd')
keys('ret')
v.wait('HILFE(.|\n)*>', 'START ohne CONHOST')
keys('alt-esc')
sieht(r'>start cmd\s*\n', 'Alt+Esc ohne CONHOST')
keys('ctrl-alt-delete')
v.aus([hd])
sys.exit(v.ende('SESS'))
