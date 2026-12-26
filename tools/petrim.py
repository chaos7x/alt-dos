#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""PE-Datei kuerzen (KERNEL32.DLL, CRTDLL.DLL ..., docs/WIN32S.md): petrim.py DATEI

wlink schreibt die BSS von DGROUP als Nullen in die Datei, wenn dahinter noch
Abschnitte kommen. Nullen am Ende eines Abschnitts fallen hier weg (der Lader
legt genullte Seiten an), die folgenden ruecken nach.
"""
import struct
import sys

d = bytearray(open(sys.argv[1], 'rb').read())
pe = struct.unpack_from('<I', d, 60)[0]
n, opt = struct.unpack_from('<H', d, pe + 6)[0], struct.unpack_from('<H', d, pe + 20)[0]
al = struct.unpack_from('<I', d, pe + 60)[0]
tab = [pe + 24 + opt + 40 * i for i in range(n)]
aus = d[:min(struct.unpack_from('<I', d, t + 20)[0] for t in tab)]
for t in tab:
    vs, _, gr, ab = struct.unpack_from('<IIII', d, t + 8)
    b = bytes(d[ab:ab + gr])
    if vs >= len(b.rstrip(b'\0')):
        b = b.rstrip(b'\0')
        b += bytes(-len(b) % al)
    struct.pack_into('<II', aus, t + 16, len(b), len(aus) if b else 0)
    aus += b
# Win32VersionValue (reserviert, immer 0): KERNEL32.DLL erkennt daran unsere
# DLLs, der Takt unterbricht sie nicht (win32/k32ldr.c, MF_OWN)
struct.pack_into('<I', aus, pe + 24 + 52, 0x32335441)
open(sys.argv[1], 'wb').write(aus)
print('  %s %d -> %d Byte' % (sys.argv[1].split('/')[-1].upper(), len(d), len(aus)))
