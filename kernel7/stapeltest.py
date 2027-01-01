#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""CMD.EXE in QEMU: Stapelsprache gegen die Sollwerte der 6.9
(tests/durchsicht/cmd), Verlauf der Eingabezeile, DIR in Farbe.

  stapeltest.py bauverzeichnis [qemu-Schalter]"""
import difflib, os, re, shutil, subprocess, sys, time
from qemutty import Maschine, anschluss

Q = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                 '../tests/durchsicht/cmd/')
v = Maschine()
hd = v.T + '/hd.img'
shutil.copy(sys.argv[1] + '/atdos7-hd.img', hd)
P7 = f'{hd}@@{int.from_bytes(open(hd, "rb").read(512)[454:458], "little") * 512}'
os.mkdir(v.T + '/b')


def flach(s):                           # die 7.x hat kein \DOS\COMMAND
    return s.replace('\\DOS\\COMMAND\\', '\\DOS\\')


def hin(name, text):
    open(f'{v.T}/b/{name}', 'w', newline='', encoding='cp437').write(
        flach(text).replace('\n', '\r\n'))


for n in os.listdir(Q + 'bat'):
    hin(n, open(Q + 'bat/' + n, encoding='cp437').read())
hin('GROSS.CMD', '@ECHO OFF\nIF 1==2 (\n' + ('  ECHO falsch ' + 'y' * 50 + '\n') * 800
    + ') ELSE (\n  ECHO gross ok\n)\nECHO ende\n')
lauf = [z for z in open(Q + 'stapel.cmd').read().split('\n')
        if z and not re.search('LANG=|HELP|EN.CMD', z)]
hin('ALLES.CMD', '\n'.join(['@ECHO OFF', *lauf, 'ECHO alles durch', '']))
for n in 'X.EXE', 'BRIEF.TXT', 'ALT.ZIP', 'GEHEIM.TXT':
    hin('F_' + n, 'x')
subprocess.run(['mmd', '-i', P7, '::O', '::F', '::F/ORDNER'], check=True)
for n in os.listdir(v.T + '/b'):
    z = 'F/' + n[2:] if n[:2] == 'F_' else n
    subprocess.run(['mcopy', '-i', P7, f'{v.T}/b/{n}', '::' + z], check=True)
subprocess.run(['mattrib', '-i', P7, '+h', '::F/GEHEIM.TXT'], check=True)

rest = sys.argv[2:]
drive, dev = anschluss(rest)(0)
v.start('-drive', f'file={hd},{drive},format=raw', *dev, *rest)
P = r'\n?C:\\>$'
v.cmd('alles', r'alles durch' + P, sek=90)

# Eingabezeile
v.cmd('cls', r'C:\\>$')
for z in 'echo eins', 'ver', 'echo zwei':
    v.cmd(z, P)
v.type('ec')
v.keys('up', 'up', 'ret')
v.wait(r'eins' + P, 'Verlauf mit Anfang')
v.keys('pgup')
v.sieht(r'echo zwei', 'Liste des Verlaufs')
v.keys('esc', 'esc')
v.cmd('dos\\', r'(?i)C:\\DOS>$')
v.cmd('cd -', P)

# Farben
def farben(line, soll):
    v.cmd(line, r'frei')
    time.sleep(.5)
    d = v.zellen()
    for name, f in soll.items():
        i = d[::2].rfind((' ' + name + ' ').encode()) + 1
        ist = d[i * 2 + 1] if i else -1
        if ist != f or i and d[i * 2 - 1] != 7:
            v.fehler(f'{line}: {name} hat Farbe {ist:02X} statt {f:02X}')
    v.wait(P, line)


v.cmd('cls', r'C:\\>$')
bunt = {'ORDNER': 0x0B, 'X.EXE': 0x0A, 'BRIEF.TXT': 7, 'ALT.ZIP': 0x0C, 'GEHEIM.TXT': 8}
farben('dir f /a', bunt)
v.cmd('set colordir=dirs:0e;txt:1f', P)
farben('dir f /a', {'ORDNER': 0x0E, 'X.EXE': 7, 'BRIEF.TXT': 0x1F, 'GEHEIM.TXT': 0x1F})
v.cmd('set colordir=off', P)
farben('dir f /a', dict.fromkeys(bunt, 7))
v.cmd('set colordir=', P)
v.cmd('dir f > c:\\o\\dir.txt', P)
v.cmd('dir f | find "ORDNER"', r'<DIR> +ORDNER' + P)

v.keys('ctrl-alt-delete')
v.aus([hd])
for n in 'NEU', 'BLOCK', 'GROSS', 'DEEP', 'ALT', 'ERR', 'ZU':
    a = subprocess.run(['mtype', '-i', P7, f'::O/{n}.TXT'], capture_output=True).stdout
    a = a.decode('cp437').replace('\r', '').split('\n')
    b = open(Q + f'soll/{n}.TXT', encoding='cp437', newline='').read()
    b = flach(b.replace('\r', ''))
    # Groesse von MEM.EXE und die Dateien in \DEMO sind andere als in der 6.9, und
    # Texte gibt es nur deutsch
    weg = lambda l: [re.sub(r'(z\w*=)\d+', r'\1n', z) for z in l
                     if not re.match(r'C:\\DEMO\\', z)]
    b = b.replace('File or path not found.', 'Datei oder Pfad nicht gefunden.')
    d = [z for z in difflib.unified_diff(weg(b.split('\n')), weg(a), 'soll', 'ist', '', '', 0)][2:]
    if d:
        v.fehler(f'{n}.CMD:\n' + '\n'.join(d))
print(f'TEST Stapelsprache und Farben: {v.bad} Fehler,', 'FEHLER' if v.bad else 'OK')
sys.exit(v.bad != 0)
