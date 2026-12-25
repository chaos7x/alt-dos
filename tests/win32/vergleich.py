#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""W32KTEST.LOG mit den Sollwerten vergleichen (docs/WIN32S.md)

    vergleich.py W32KTEST.LOG       -> 0 = gleich, sonst Abweichungen

soll.txt stammt aus einem Lauf von W32KTEST.EXE unter Wine 9.0. Von Hand
gesetzt sind nur die beiden Zeilen `fenster.*`: Wine gibt nach 28 Ausnahmen
quer durch eine Fensterprozedur auf, 2000 von 2000 ist das Ziel. Zeilen mit
# haengen vom Rechner ab und zaehlen nicht.
"""
import difflib
import os
import sys


def lies(p):
    with open(p, 'rb') as f:
        return [z for z in f.read().decode('cp1252', 'replace').replace('\r', '').split('\n')
                if z and not z.startswith('#')]


a = lies(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'soll.txt'))
b = lies(sys.argv[1])
d = [z for z in difflib.unified_diff(a, b, 'soll', 'ist', lineterm='', n=0) if z[0] in '+-']
for z in d[2:]:
    print(z)
print('%d Werte, %d Zeilen anders' % (len(a), max(len(d) - 2, 0)))
sys.exit(bool(d))
