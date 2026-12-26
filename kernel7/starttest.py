#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Startet vier Mal in QEMU mit verschiedenen CONFIG.SYS (Notstart mit F5,
schrittweise mit F8, die Datei der 6.x, eine fehlerhafte) und prueft
Meldungen und Umgebung.

  starttest.py bauverzeichnis [qemu-Schalter]"""
import os, shutil, subprocess, sys, threading, time
from qemutty import Maschine

HIER = os.path.dirname(os.path.abspath(__file__))
P = r'C:\\>$'
bad = []


def lauf(cfg, tasten, *folge):
    """folge: Muster, [Tasten] oder (Befehl, Muster)"""
    v = Maschine()
    hd = v.T + '/hd.img'
    shutil.copy(sys.argv[1] + '/atdos7-hd.img', hd)
    if cfg is not None:
        open(v.T + '/c', 'wb').write(cfg)
        subprocess.run(['mcopy', '-o', '-i', hd + '@@32256', v.T + '/c',
                        '::CONFIG.SYS'], check=True,
                       env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))
    v.start('-drive', f'file={hd},if=ide,format=raw', *sys.argv[2:], bis='AT-DOS')
    if tasten:
        v.wait('F5: Notstart, F8: Startdateien', 'F5/F8')
        for k in tasten:
            v.keys(k)
            time.sleep(.2)
    for f in folge:
        if isinstance(f, list):
            v.keys(*f)
        elif isinstance(f, tuple):
            v.cmd(*f)
        else:
            v.wait(f, 'Meldung')
    v.q.kill()
    bad.append(v.bad)


SET = r'COMSPEC=C:\\CMD\.EXE\nPATH=C:\\DOS;C:\\\nTEMP=.*\nTMP=.*\nAUTOCHECK=-\n'
FALSCH = (b'set gr\x99\xe1e =  \x81ber\nRUN=HALLO.EXE eins\r\nrun=NIX /a\r\n'
          b'FOO=1\r\nset A=1\nSET A=\n[menu]\nBASEDEV=IDE.SYS\r\nDEVICE=x\r\n'
          b'SET L=' + b'x' * 400 + b'\r\nPROTSHELL=C:\\DOS\\NIX.EXE\r\n'
          b'\x1aMUELL=1')
FAELLE = [
    (None, ['f5'], r'Notstart ohne CONFIG\.SYS und AUTOEXEC\.CMD\n',
     r'Notstart \(F5\): .*\n.*\n\n' + P, ('set', SET + r'NOTSTART=1\n' + P)),
    (b'SET A=1\r\nSET B=2\r\nPROTSHELL=CMD.EXE /P\r\n',
     ['f8', 'n', 'ret', 'j'], r'SET A=1 \[J,N\]\? N\nSET B=2 .* J\n',
     r'AUTOEXEC\.CMD ausf.hren \[J,N\]\?', ['n'], r'N\n(.*\n)*' + P,
     ('set', SET + r'B=2\n' + P)),
    (open(HIER + '/../CONFIG.SYS', 'rb').read(), [],
     r'AUTOEXEC\.CMD\n\n' + P, ('set', SET + r'(RUN\d=.*\n)*COUNTRY=049\n' + P)),
    (FALSCH, [], r'Zeile 4: unbekannt: FOO=1 *\n.*ohne Wirkung: DEVICE BASEDEV\n'
     r'RUN=HALLO\.EXE eins\nRUN=NIX /a: startet nicht\n'
     r'PROTSHELL=C:\\DOS\\NIX\.EXE startet nicht .*\nCMD\.EXE',
     r'AUTOEXEC\.CMD\n\n' + P,
     ('set', SET + r'GRÖßE=über\nRUN1=HALLO\.EXE eins\nRUN2=NIX /a\nL=x{200,}\n' + P)),
]
alle = [threading.Thread(target=lauf, args=f) for f in FAELLE]
[t.start() for t in alle]
[t.join() for t in alle]
n = sum(bad) + len(FAELLE) - len(bad)
print(f'TEST START: {n} Fehler, {"FEHLER" if n else "OK"}')
sys.exit(n != 0)
