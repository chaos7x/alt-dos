#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""comdir.py QUELLE ZIEL ... : was gehoert nach \\DOS\\COMMAND?

Gibt die Zielnamen der Textprogramme aus (6.10, docs/SYSTEM-DATEN.md
"Textprogramme"): FX-Programme ohne FX_FLAG_GUI und Stapeldateien (.CMD).
Alles andere - Programme der Oberflaeche, NE-Programme, Klaenge, Hilfe,
Vorlagen - bleibt in \\DOS. So sortiert sich ein neues Programm selbst ein."""
import sys

FX_FLAG_GUI = 0x10                      # include/fx.h
out = []
for quelle, ziel in zip(sys.argv[1::2], sys.argv[2::2]):
    if ziel.endswith('.CMD'):
        out.append(ziel)
        continue
    b = open(quelle, 'rb').read()
    p = int.from_bytes(b[60:64], 'little') if b[:2] == b'MZ' else 0
    if p and b[p:p + 2] == b'CH' and not b[p + 14] & FX_FLAG_GUI:
        out.append(ziel)
if 'SETUP.EXE' not in out:
    sys.exit('comdir: SETUP.EXE nicht erkannt')
print(' ' + ' '.join(out) + ' ')
