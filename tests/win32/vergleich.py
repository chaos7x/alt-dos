#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""W32KTEST.LOG, W32UTEST.LOG mit den Sollwerten vergleichen (docs/WIN32S.md)

    vergleich.py W32KTEST.LOG       -> 0 = gleich, sonst Abweichungen
    vergleich.py W32UTEST.LOG soll-u.txt

soll.txt stammt aus einem Lauf von W32KTEST.EXE unter Wine 9.0. Von Hand
gesetzt sind nur die beiden Zeilen `fenster.*`: Wine gibt nach 28 Ausnahmen
quer durch eine Fensterprozedur auf, 2000 von 2000 ist das Ziel; und
`lang.ren.name`: Umbenennen nur in der Schreibung wirkt bei Windows, bei
Wine nicht (Wine mit LC_ALL=C.UTF-8 starten, sonst keine Umlaute). Zeilen mit
# haengen vom Rechner ab und zaehlen nicht. soll-u.txt: W32UTEST.EXE unter
Wine 9.0, ohne Aenderung von Hand. Ebenso soll-c.txt (W32CTEST.EXE, CRTDLL;
args* haengt von der Befehlszeile ab), soll-v.txt (W32VTEST.EXE, COMCTL32
und VERSION), soll-l.txt (W32LTEST.EXE, Listen und Baeume in COMCTL32),
soll-o.txt (W32OTEST.EXE, OLE32; `statisch.*` von Hand nach der
OLE-2-Dokumentation, nicht unter Wine gelaufen; `mon.anti` nach OLE2.DLL
unter Windows 3.11, R_OL2), soll-n.txt (W32NTEST.EXE, WSOCK32;
dafuer muss gegen.py laufen), soll-r.txt (W32RTEST.EXE, RICHED32;
`mfc.*` von Hand: was CRichEditView der MFC 4 vom Textfeld erwartet) und
soll-a.txt (W32ATEST.EXE, OLEAUT32;
von Hand: Jahre 1930-2029 zweistellig wie das kurze Datum von Windows 95),
soll-g.txt (W32GTEST.EXE, Menues, Regionen, Kurven, Pfade, EMF, Ordnerwahl;
von Hand: Bildzeilen `pfad.*` und `emf*.spielen`, die um eine Reihe oder
wenige Punkte von Wine abweichen, weil Ellipsen und Fuellungen wie unter
Windows 3.1 gezeichnet werden, und `emfp.grenzen` ohne den abgeschnittenen
Teil) und soll-t.txt
(W32TTEST.EXE, Threads; von Hand: PostThreadMessage an einen beendeten
Thread meldet 1444 wie bei Microsoft beschrieben, Wine 87).
"""
import difflib
import os
import sys


def lies(p):
    with open(p, 'rb') as f:
        return [z for z in f.read().decode('cp1252', 'replace').replace('\r', '').split('\n')
                if z and not z.startswith('#')]


a = lies(os.path.join(os.path.dirname(os.path.abspath(__file__)), sys.argv[2] if len(sys.argv) > 2 else 'soll.txt'))
b = lies(sys.argv[1])
d = [z for z in difflib.unified_diff(a, b, 'soll', 'ist', lineterm='', n=0) if z[0] in '+-']
for z in d[2:]:
    print(z)
print('%d Werte, %d Zeilen anders' % (len(a), max(len(d) - 2, 0)))
sys.exit(bool(d))
