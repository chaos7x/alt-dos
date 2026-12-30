#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Bedient CMD.EXE (apps/task_cmd.c mit fapi/) und die Werkzeuge in QEMU und
prueft die Antworten, danach die Platte mit fsck.fat und mtools.

  cmdtest.py bauverzeichnis [qemu-Schalter]"""
import re, shutil, subprocess, sys, time
from qemutty import Maschine, anschluss

v = Maschine()
cmd, keys, wait = v.cmd, v.keys, v.wait
hd = v.T + '/hd.img'
shutil.copy(sys.argv[1] + '/atdos7-hd.img', hd)
rest = sys.argv[2:]
drive, dev = anschluss(rest)(0)
v.start('-drive', f'file={hd},{drive},format=raw', *dev, *rest)
P = r'\n?C:\\>$'


def stapel(name, *zeilen):
    """Stapeldatei zeilenweise mit ECHO schreiben"""
    for i, z in enumerate(zeilen):
        cmd(f'echo {z}{">>" if i else ">"} {name}', P)


def endlos():
    v.type('ptest L')                   # rechnet, bis es jemand beendet
    keys('ret')
    time.sleep(.5)
    keys('ctrl-c')


if not re.search(r'AT-DOS 7\.0 .*32 Bit\r?\n(.*\n)*EDIT .*AUTOEXEC\.CMD\r?\n', v.text()):
    v.fehler('AUTOEXEC.CMD lief beim Start nicht')
cmd('ver', r'AT-DOS 7\.0 .*32 Bit\nBuild .*\n(.*\n)*' + P)
cmd('dir /o:-s', r'CMD\.EXE\n(.*\n)*.*HALLO\.EXE\n(.*\n)*.*<DIR> +DOS\n(.*\n)* +5 Datei')
cmd('ptest E & echo da', r'da' + P)

# Tab: der Warnton (Zeichen 7) darf keine Stelle belegen
v.type('co')
keys('tab', 'tab')
time.sleep(1)
b = v.bild().rstrip().split('\n')[:-1]  # ohne Statuszeile
if b[-1] != 'C:\\>CO' or 'CONVERT' not in b[-2]:
    v.fehler(f'Tab: {b[-3:]}')
v.type('r')
keys('tab', 'tab')
time.sleep(.5)
if v.bild().rstrip().split('\n')[-2] != 'C:\\>COr':
    v.fehler('Tab ohne Treffer')
keys('esc')
cmd('', P)

# Umlenkung und Pipes
cmd('echo zeile b> z.txt', P)
cmd('echo Zeile a>> z.txt', P)
cmd('sort < z.txt > s.txt', P)
cmd('type s.txt', r'Zeile a\nzeile b' + P)
cmd('type z.txt | find "b" | sort', r'\| sort\nzeile b' + P)
# die Zeile danach, weil MORE seine Frage loescht, wenn die Liste genau aufgeht
cmd('dir \\dos | sort /r | more & echo Das war die Liste', r'\.EXE\n(.*\n)*-- Mehr --')
for n in range(2, 9):                   # so viele Seiten, wie es Programme gibt
    keys('spc')
    m = wait(r'-- Mehr --|Liste' + P, f'MORE, Seite {n}')
    if not m or 'Mehr' not in m.group():
        break
cmd('nichts 2> nul || echo oder', r'oder' + P)
cmd('hallo > con && echo und', r'keine\nund' + P)
cmd('type nichtda > nul', P)
cmd('fc z.txt s.txt', r'\*{5} C:\\s\.txt\n')

# Verzeichnisse und Werkzeuge
cmd('md Größe', P)
cmd('md Größe\\zwei', P)
cmd('copy z.txt "Größe\\zwei\\lange Datei.txt"', r'1 Datei' )
cmd('cd größe', r'C:\\größe>$')
cmd('cd zwei', r'C:\\größe\\zwei>$')
cmd('type "lange datei.txt"', r'Zeile a\n')
cmd('cd \\', P)
cmd('tree /f', r'└───Größe\n    └───zwei\n            lange Datei\.txt\n')
cmd('xcopy größe c:\\neu\\ /s', r'1 Datei\(en\) kopiert')
cmd('attrib +r z.txt', P)
cmd('del z.txt', r'Zugriff verweigert')
cmd('attrib -r z.txt', P)
cmd('move z.txt neu', r'\[ok\]')
cmd('ren s.txt t.txt', P)
cmd('deltree /y größe', r'gelöscht')
cmd('dir größe', r'nicht gefunden')
keys('t', 'y', 'spc', 't', 'dot', 'tab')       # Dateinamen ergaenzen
wait(r'tz t\.txt |ty t\.txt ', 'Tab')
keys('esc')

# Umgebung, verschachtelt, Rueckgabewert
cmd('set wort=eins', P)
cmd('cmd', r'HILFE.*\n\n' + P)
cmd('set wort=zwei', P)
cmd('exit 3', P)
cmd('if errorlevel 3 echo drei', r'\ndrei' + P)
cmd('set', r'WORT=eins')
cmd('cmd /c dir | find "Bytes"', r'Bytes\n(.*\n)*.*Bytes frei' + P)
cmd('set /a 7*6+1', r'\n43')

# EDIT: schreiben, markieren, kopieren, suchen, speichern, Menue
v.type('edit neu.txt')
keys('ret')
v.sieht(r'(?s)Datei +Bearbeiten.* NEU\.TXT .*AT-DOS Editor .*00001:001', 'EDIT')
v.type('Grüße aus der 7.x')
keys('ret')
v.type('zweite Zeile')
keys('ret', 'up', 'shift-end', 'ctrl-insert', 'end', 'ret', 'shift-insert')
v.sieht(r'Grüße aus der 7\.x *▒?.?\n.zweite Zeile .*\n.zweite Zeile ', 'EDIT: Kopie')
keys('alt')
v.type('s')                             # Menue Suchen
v.sieht('Weitersuchen +F3', 'EDIT: Menue')
keys('ret')
v.type('grüße')
keys('ret')
v.sieht('00001:0', 'EDIT: gefunden')
keys('ctrl-s', 'end')
v.type('!')
keys('alt-d', 'b')
v.sieht('Jetzt speichern', 'EDIT: Nachfrage')
keys('n')
cmd('type neu.txt', r'Grüße aus der 7\.x\nzweite Zeile\nzweite Zeile\n')
v.sieht(r'^ AT-DOS 7\.0(.*\n)+C:\\>type neu', 'Bild nach EDIT')
cmd('del neu.txt', P)

# nach COPY (Suche noch offen) startet das naechste Programm
cmd('copy config.sys k.sys', P)
cmd('fc k.sys config.sys', r'nterschiede.*\n(.*\n)*' + P)
cmd('del k.sys', P)

# LESS und MEM
v.type('less config.sys')
keys('ret')
v.sieht(r'REM AT-DOS 7\.x(.*\n)+config\.sys', 'LESS')
v.type('/PROTSH')
keys('ret')
v.sieht('PROTSHELL=', 'LESS: suchen')
v.type('q')
wait(P, 'LESS Ende')
v.type('dir \\dos | less')
keys('ret')
v.sieht(r'EDIT\.EXE(.*\n)+\(Eingabe\)', 'LESS in der Pipe')
v.type('q')
wait(P, 'LESS Ende')
cmd('mem /c', r'Gesamt +[\d.]+K +100 %\n(.*\n)*  CMD\.EXE +1 +\d+K .*\n  MEM\.EXE .*\n(.*\n)*'
    r'.*DLLs und gemeinsame')

# Stapeldateien
stapel('t.cmd', '@echo off', 'echo Wort %wort% %1', 'if "%1"=="x" goto ende',
       'for %%i in (*.txt) do echo -%%i-', 'choice /c:abc /t:b,1 Wahl',
       'if errorlevel 2 echo zweite', 'shift', 'call t x', ':ende',
       'echo fertig %1')
cmd('t eins', r'Wort eins eins\n-t\.txt-\nWahl.*\?B\nzweite\n'
    r'Wort eins x\nfertig x\nfertig ' + P)

# Strg+C: Zeile verwerfen, Programm und Pipe abbrechen, CMD bleibt
v.type('echo weg')
keys('ctrl-c')
wait(r'\^C\n' + P, 'Strg+C in der Zeile')
endlos()
wait(P, 'Strg+C im Programm', 5)
v.type('more')
keys('ret', 'a', 'ctrl-c')
wait(P, 'Strg+C beim Lesen', 5)
v.type('type cmd.exe | more')
keys('ret')
wait('Mehr', 'MORE')
keys('ctrl-c')
wait(P, 'Strg+C in der Pipe', 5)
cmd('cmd', r'HILFE.*\n\n' + P)
endlos()
wait(P, 'Strg+C im inneren CMD', 5)
cmd('echo innen', r'innen' + P)
cmd('exit', P)
cmd('echo %1 außen', r'außen' + P)

# nichts bleibt liegen: Pipes, Umgebung, Prozesse, Handles
stapel('m.cmd', '@echo off', 'for %%i in (1 2 3 4 5 6 7 8) do call n',
       'dir | sort | find "a" > nul', 'ptest N')
stapel('n.cmd', 'dir | sort | more > nul', 'cmd /c hallo > nul')
vor = cmd('m', r'(\d+) Seiten frei')
nach = cmd('m', r'(\d+) Seiten frei')
if vor and nach and int(nach[1]) < int(vor[1]):
    v.fehler(f'Speicher fehlt: {vor[1]} -> {nach[1]} Seiten')
cmd('del ?.cmd', P)

# Datum stellen und alles sichern
cmd('date 24.12.2027', P)
cmd('date /t', r'24\.12\.2027' + P)
cmd('echo spaeter> s.txt', P)
cmd('dir s.txt', r'24\.12\.2027 ')
cmd('ipconfig', 'keine Netzwerkkarte')
wait(P, 'Prompt')
v.type('shutdown')
keys('ret', 'j')
if any('acpi=off' in o for o in sys.argv):
    wait('ausgeschaltet werden', 'SHUTDOWN')
    v.q.kill()
v.aus([hd], 'SHUTDOWN schaltet nicht aus')
r = subprocess.run(['mdir', '-b', '-/', '-i', hd + '@@32256', '::'],
                   capture_output=True, text=True, env={'MTOOLS_SKIP_CHECK': '1',
                   'PATH': '/usr/bin:/bin', 'LC_ALL': 'C.UTF-8'})
da = {z for z in r.stdout.split('\n') if z.endswith('.txt')}
if da != {'::/t.txt', '::/s.txt', '::/neu/z.txt', '::/neu/zwei/lange Datei.txt'}:
    v.fehler(f'Dateien auf der Platte: {da} {r.stderr}')
sys.exit(v.ende('CMD'))
