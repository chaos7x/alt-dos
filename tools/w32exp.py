#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""wlink-Zeilen fuer KERNEL32.DLL (win32/, docs/WIN32S.md)

    w32exp.py TABELLE DATEI.o ... -- QUELLE ... > k32.lnk

Exporte: alle "K32 ... WINAPI Name(" der Quellen, dazu die mit
"; K32 Name" in Assembler. Den Namen mit Stapelgroesse (_Name@n) nennt die
Objektdatei. Importe: alle _Sys...@n aus W32SYS (gui/w32.c), dazu benutzte
Funktionen von KERNEL32, die in TABELLE (gui/w32api.c) stehen.
"""
import re
import sys

i = sys.argv.index('--')
sym = {}
for f in sys.argv[2:i]:
    d = open(f, 'rb').read()
    for m in re.finditer(rb'_\w+@\d', d):      # OMF: Laenge, Name
        n = d[m.start():m.start() + d[m.start() - 1]]
        if re.fullmatch(rb'_\w+@\d+', n):
            sym[n[1:n.index(b'@')].decode()] = n.decode()
    for m in re.finditer(rb'\x0a_(wsprintfA)', d):      # WINAPIV: cdecl
        sym['wsprintfA'] = '_wsprintfA'
tab = open(sys.argv[1], encoding='latin-1').read()
tab = set(re.findall(r'F\("(\w+)"', tab))
exp = set()
for f in sys.argv[i + 1:]:
    t = open(f, encoding='latin-1').read()
    exp |= set(re.findall(r'^K32\b[^;{(]*?\bWINAPIV?\s+(\w+)\s*\(', t, re.M))
    exp |= set(re.findall(r'^NOCON\((\w+)', t, re.M)) | set(re.findall(r'^; K32 (\w+)', t, re.M))
fehlt = sorted(exp - set(sym))
if fehlt:
    sys.exit('w32exp.py: nicht in den Objektdateien: ' + ', '.join(fehlt))
for n in sorted(exp):
    print("export %s='%s'" % (n, sym[n]))
print("option start='%s'" % sym['KrnlStart'])
for n in sorted(sym):
    if (n.startswith('Sys') or n in tab) and n not in exp:
        print("import '%s' W32SYS.%s" % (sym[n], n))
