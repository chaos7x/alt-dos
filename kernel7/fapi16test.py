#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""16-Bit-Programme der 6.x in der 7.x (docs/FAPI16-7X.md), in QEMU:

  fapi16test.py bauverzeichnis verzeichnis-mit-6.x-programmen text|fenster [QEMU-Schalter]

Das zweite Verzeichnis braucht die Programme unveraendert aus einem Bau der 6.x
(\\DOS und \\DEMO von atdos-hd.img in einem Ordner)."""
import hashlib, os, subprocess, sys, time
from guitty import TITEL, Bild, Oberflaeche

build, alt, teil, *opt = sys.argv[1:]
opt = opt or ['-m', '8']
TEXT = ('MD5SUM SORT FC MEM SEQ CAT SEMTEST SHRTEST NPTEST GZIP').split()
FENSTER = ('CALC NOTEPAD CLOCK SOL PROGMAN WRITE CALENDAR CHARMAP WINHELP DEVMGR '
           'SYSINFO TASKMGR').split()
P = r'\n?C:\\>$'


def dazu(hd):
    env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    da = [f'{alt}/{n}.EXE' for n in (TEXT if teil == 'text' else FENSTER)
          if os.path.exists(f'{alt}/{n}.EXE')]
    subprocess.run(['mmd', '-i', hd + '@@32256', '::D6'], check=True, env=env)
    subprocess.run(['mcopy', '-i', hd + '@@32256', *da, '::D6/'], check=True, env=env)


v = Oberflaeche(build, opt, fuellen=dazu)
if teil == 'text':
    cmd = v.cmd
    inhalt = b'eins\nzwei\ndrei\n'      # so schreibt CMD, auch in der 6.x
    cmd('(echo eins& echo zwei& echo drei) > a.txt', P)
    cmd('\\d6\\md5sum a.txt', hashlib.md5(inhalt).hexdigest())
    cmd('type a.txt | \\d6\\sort | \\d6\\cat', r'drei\n+eins\n+zwei')
    cmd('\\d6\\fc a.txt a.txt && echo gleich', r'gleich' + P)
    cmd('\\d6\\mem', r'Gesamt +[\d.]+K(.|\n)*' + P)
    cmd('\\d6\\gzip -k a.txt', P)
    cmd('\\d6\\gzip -l a.txt.gz', r'(?i)a\.txt(.|\n)*' + P)
    for n in ('semtest', 'shrtest', 'nptest'):
        cmd('\\d6\\' + n, r'alles in Ordnung\n+' + P)
    v.type('\\d6\\seq 1 1000000')
    v.keys('ret')
    time.sleep(1)
    v.keys('ctrl-c')
    v.wait(P, 'Strg+C')
    cmd('echo da', r'da' + P)
else:
    v.cmd('echo offen > c:\\brief.txt', P)
    v.type('gui')
    v.keys('ret')
    time.sleep(1)

    def bild(titel, was=None):
        for _ in range(80):
            b = Bild(v)
            if b.fenster(titel) and (not was or b.finde(was)):
                return b
            time.sleep(.1)
        v.ok(0, f'"{titel}" {was or ""} fehlt')
        return b

    def starte(befehl, titel, was=None):
        v.keys('alt-d', 'a')
        time.sleep(.3)
        v.type('c:\\d6\\' + befehl)
        v.keys('ret')
        return bild(titel, was)

    def zu(titel, *dann):
        v.keys('alt-f4', *dann)
        for _ in range(50):
            if not Bild(v).fenster(titel):
                return
            time.sleep(.1)
        v.ok(0, f'"{titel}" geht nicht zu')

    v.da(bild('Programm-Manager'))
    v.beiseite()
    starte('calc.exe', 'Rechner')
    v.type('12')
    v.keys('kp_add')
    v.type('3')
    v.keys('ret')
    bild('Rechner', '15')
    zu('Rechner')
    starte('notepad.exe c:\\brief.txt', 'Notizen - brief.txt', 'ffen')
    v.type('neu ')
    v.keys('alt-d', 's')
    time.sleep(.5)
    zu('Notizen - brief.txt')
    for n, t, w in (('clock.exe', 'Uhr', None), ('sol.exe', 'Solitär', None),
                    ('calendar.exe', 'Kalender - Unbenannt', '8:00'),
                    ('charmap.exe', 'Zeichentabelle', 'Schließen'),
                    ('winhelp.exe c:\\dos\\atdosde.hlp', 'Hilfe zu AT-DOS', 'einfache Texte'),
                    ('devmgr.exe', 'Geräte-Manager', 'Computer'),
                    ('sysinfo.exe', 'AT-DOS-Diagnose', 'Betriebssystem'),
                    ('taskmgr.exe', 'Task-Manager', None)):
        starte(n, t, w)
        zu(t)
    starte('progman.exe', 'Programme', 'Druck-Manager')
    v.ok(Bild(v).finde('Zubehör', 1), 'Umlaute aus ATPROG.INI')
    v.keys('alt-f4')                    # beendet die ganze Oberflaeche
    bild('Programme', 'Abbrechen')
    v.keys('ret')
    v.wait(P, 'Ende der Oberflaeche')
    v.cmd('type c:\\brief.txt', r'neu offen')
v.cmd('shutdown', r'.')
sys.exit(v.ende('FAPI16 ' + teil))
