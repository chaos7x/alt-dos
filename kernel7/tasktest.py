#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Task-Manager, KILL, PS, PSTREE, TOP: rechnende und wartende Programme.

    tasktest.py bauverzeichnis [QEMU-Schalter]

PTEST L rechnet ohne Ende, PTEST H dazu in einem zweiten Thread mit dem
hoechsten Vorrang, den ein Programm bekommen kann: dann kommt nur noch der
Task-Manager dran, den Strg+Umschalt+Esc holt."""
import re, shutil, sys
from qemutty import Maschine

v = Maschine()
hd = v.T + '/hd.img'
shutil.copy(sys.argv[1] + '/atdos7-hd.img', hd)
cmd, keys = v.cmd, v.keys


def sieht(want, was, sek=5):
    v.sieht(want, was, sek)


def titel(nr, was, sek=5):
    sieht(rf'^ AT-DOS \S+ │ Sitzung {nr} ', was, sek)


def frei():
    m = cmd('mem', r'Verfügbar +([\d.]+)K(.|\n)*?\\>')
    return int(m.group(1).replace('.', '')) if m else 0


def waehlen(name):
    """im Task-Manager auf die letzte Zeile mit diesem Namen"""
    sieht(rf'(?m)^\*? *\d+ {re.escape(name)} ', name + ' im Task-Manager')
    z = re.findall(r'(?m)^\*? *\d+ (\S+\.EXE) ', v.bild())
    n = max((i for i, x in enumerate(z) if x == name), default=0)
    keys(*['up'] * 30, *['down'] * n)


def beenden(name):
    waehlen(name)
    keys('delete')
    sieht(rf'{re.escape(name)} beenden \(J/N\)', f'Frage zu {name}')
    keys('j')
    sieht('Beendet', f'{name} beendet')


v.start('-hda', hd, '-boot', 'c', *sys.argv[2:])
titel(1, 'Start')
cmd('mem', r'\\>')
vorher = frei()

# Befehlszeile
m = cmd('ps -ef', r'S +(\d+) +- S1 +\S+ +\S+ CMD.EXE(.|\n)*R +(\d+) +(\d+) S1 [^\n]*PS.EXE -ef\s*\n(.|\n)*>')
if m and m.group(1) != m.group(4):
    v.fehler('PPID von PS ist nicht CMD')
erste = m.group(1) if m else '0'
cmd('ps -e', r'\? [^\n]*CONHOST(.|\n)*>')
cmd(f'kill {erste}', rf'\({erste}\) darf nicht beendet werden(.|\n)*>')
cmd('kill 99999', r'kein solcher Prozess(.|\n)*>')
cmd('kill conhost', r'darf nicht beendet werden(.|\n)*>')
cmd('kill gibtsnicht', r'kein Prozess gefunden(.|\n)*>')
cmd('taskman /k cmd', r'Kein passender(.|\n)*>')
v.type('start sort /r')
keys('ret')
titel(2, 'START SORT')
keys('alt-esc')
m = cmd('ps -ef', r'S +(\d+) +- S2 [^\n]*SORT.EXE /r\s*\n(.|\n)*>')
if m:
    cmd('kill ' + m.group(1), '>')
    cmd('ps -e', r'PS.EXE(.|\n)*>')
    if 'SORT' in v.bild().split('ps -e')[-1]:
        v.fehler('SORT läuft nach KILL noch')
cmd('pstree -p', r'\? CONHOST.EXE\(\d+\)(.|\n)*>')
v.type('start cmd /c c:\\ptest L')       # KILL nimmt mit, was darunter läuft
keys('ret')
titel(2, 'START CMD /C')
keys('alt-esc')
cmd('pstree -a', r'S2 CMD.EXE /c c:.ptest L\s*\n\s*└─PTEST.EXE L\s*\n(.|\n)*>', 20)
cmd('top -b -n 1', r'(?s)% [^\n]*Speicher|%CPU.*?S2 +\d+ +(9|\d\d)\d?,\d [^\n]*PTEST.EXE L.*?>', 20)
m = cmd('ps -e', r'(\d+) S2 [^\n]*CMD.EXE(.|\n)*>', 20)
cmd('cls', '>', 20)
if m:
    cmd('kill ' + m.group(1), '>', 20)
cmd('ps -e', r'PS.EXE(.|\n)*>')
if 'PTEST' in v.bild():
    v.fehler('PTEST läuft weiter, obwohl CMD darüber beendet ist')

# Task-Manager über die Tasten, während in Sitzung 1 alles steht
cmd('cls', '>')
v.type('c:\\ptest H')
keys('ret')
keys('ctrl-shift-esc')
sieht('AT-DOS Taskmanager', 'Strg+Umschalt+Esc', 10)
sieht(r'PTEST.EXE +Programm +1 +läuft +\S+ +H', 'PTEST rechnet')
keys('alt-esc')
titel(1, 'Alt+Esc vom Task-Manager')
keys('ctrl-shift-esc')
sieht('AT-DOS Taskmanager', 'der laufende kommt wieder')
if v.bild().count('TASKMAN.EXE') != 1:
    v.fehler('zwei Task-Manager')
beenden('PTEST.EXE')
waehlen('CONHOST.EXE')
keys('delete')
sieht('kann nicht beendet werden', 'CONHOST bleibt')
keys('esc')
titel(1, 'Esc')
cmd('echo da', r'da\n[^\n]*>')
keys('ctrl-shift-esc')
sieht('AT-DOS Taskmanager', 'neuer Task-Manager')
keys('ctrl-c')                          # beendet ihn, wie jede Sitzung
titel(1, 'Strg+C im Task-Manager')

# wartende in eigener Sitzung
v.type('start edit c:\\config.sys')
keys('ret')
sieht('(?i)config.sys', 'EDIT')
keys('ctrl-shift-esc')
sieht('AT-DOS Taskmanager', 'über EDIT')
beenden('EDIT.EXE')
keys('esc')
titel(1, 'EDIT ist weg')
cmd('taskman /l', r'Nr +Programm(.|\n)*TASKMAN.EXE(.|\n)*>')
cmd('cls', '>')
cmd('ps -e', r'PS.EXE(.|\n)*>')
if len(re.findall(r'\d:\d\d ', v.bild())) != 3:
    v.fehler('es läuft noch etwas:\n' + v.bild())
nach = frei()
print(f'  verfügbar: {vorher} KB, am Ende {nach}')
if nach + 16 < vorher:
    v.fehler('Speicher bleibt liegen')
keys('ctrl-alt-delete')
v.aus([hd])
sys.exit(v.ende('TASK'))
