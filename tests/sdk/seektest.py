#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Duenn belegte Datei fuer SEEKTEST (tests/sdk/seektest.c): je 8 Byte die
eigene Stelle, am Anfang, um 4 GB und 8 GB und am Ende.
Aufruf: tests/sdk/seektest.py DATEI [GB] [MB um die 4-GB-Grenze]"""
import array, sys

name = sys.argv[1]
size = int(float(sys.argv[2]) * (1 << 30)) + 12347 if len(sys.argv) > 2 else (80 << 30) + 12347
um = (int(sys.argv[3]) if len(sys.argv) > 3 else 8) << 20
M = 1 << 20
with open(name, 'wb') as f:
    f.truncate(size)
    for a, e in ((0, M), ((4 << 30) - um, (4 << 30) + um), ((8 << 30) - M, (8 << 30) + M),
                 ((size - M) & ~7, size)):
        e = min(e, size)
        for o in range(a, e, M):
            d = array.array('Q', range(o, min(o + M, e + 7 & ~7), 8)).tobytes()
            f.seek(o)
            f.write(d[:e - o])
