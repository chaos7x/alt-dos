#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""wlink-Zeilen fuer KERNEL32.DLL (win32/, docs/WIN32S.md)

    w32exp.py TABELLE DATEI.o ... -- QUELLE ... > k32.lnk

Exporte: alle "K32 ... WINAPI Name(" der Quellen, dazu die mit
"; K32 Name" in Assembler. Den Namen mit Stapelgroesse (_Name@n) nennt die
Objektdatei. Importe: alle _Sys...@n aus W32SYS (gui/w32.c), dazu benutzte
Funktionen von KERNEL32, die in TABELLE (gui/w32api.c) stehen.

    w32exp.py --cc DATEI.o ... -- QUELLE ... > cc.lnk

COMCTL32.DLL (win32/cctl/): "CC ... WINAPI Name(", davor CC_(n) fuer eine
feste Ordinalzahl.

    w32exp.py --ol DATEI.o ... -- QUELLE ... > ol.lnk

OLE32, OLEAUT32 und OLEDLG (win32/ole/): "OL ... WINAPI Name(", davor OL_(n)
fuer eine feste Ordinalzahl, und die Listen P0(Name) bis P7(Name) und V1(n, Name bis
V5(n, Name; Importe
Ot...@n aus W32OLE (gui/w32ole.c). WSOCK32 (win32/sock/) ebenso, dort nur
OtSock aus W32SOCK (gui/w32sock.c).

    w32exp.py --crt QUELLE ... > crt.lnk

CRTDLL.DLL (win32/crt/): "CRT ... C name(", die Listen T(...), W(...),
"CRTD ... name" (Variablen), in Kommentaren "CRT name" und "CRT name symbol".
"""
import re
import sys

if sys.argv[1] == '--crt':
    e = {}
    for f in sys.argv[2:]:
        t = open(f, encoding='latin-1').read()
        for n in re.findall(r'^CRT\b[^;{(]*?\bC\s+(\w+)\s*\(', t, re.M) + re.findall(r'^[TW]\((\w+),', t, re.M) + \
                re.findall(r'^; CRT (\w+)$', t, re.M):
            e[n] = '_' + n
        for n, y in re.findall(r'CRT (\?\S+) (\w+)', t):
            e[n] = '_' + y
        for z in re.findall(r'^CRTD\s+([^;]*)', t, re.M):
            for d in re.sub(r'\{.*?(\}|$)', '', z, flags=re.S).split(','):
                e.setdefault(n := re.search(r'(\w+)\s*(\[\w*\]\s*)?(=|$)', d.strip())[1], n)
    for n in sorted(e):
        print("export '%s'='%s'" % (n, e[n]))
    print("option start='_CrtMain@12'")
    sys.exit()

i = sys.argv.index('--')
sym = {}
for f in sys.argv[2:i]:
    d = open(f, 'rb').read()
    for m in re.finditer(rb'_\w+@\d', d):      # OMF: Laenge, Name
        n = d[m.start():m.start() + d[m.start() - 1]]
        if re.fullmatch(rb'_\w+@\d+', n):
            sym[n[1:n.index(b'@')].decode()] = n.decode()
    for m in re.finditer(rb'(?:\x0a_(?=w)|\x11_)(wsprintf[AW]|OleUIPromptUserA)', d):   # WINAPIV: cdecl
        sym[m[1].decode()] = '_' + m[1].decode()
if sys.argv[1] == '--cc':
    for f in sys.argv[i + 1:]:
        t = open(f, encoding='latin-1').read()
        for o, n in re.findall(r'^(?:CC_\((\d+)\) )?CC\b[^;{(]*?\bWINAPI\s+(\w+)\s*\(', t, re.M):
            print("export %s%s='%s'" % (n, o and '.' + o, sym[n]))
    print("option start='%s'" % sym['CcMain'])
    sys.exit()
if sys.argv[1] == '--ol':
    start = None
    for f in sys.argv[i + 1:]:
        t = open(f, encoding='latin-1').read()
        for o, n in re.findall(r'^(?:OL_\((\d+)\) )?OL\b[^;{(]*?\bWINAPIV?\s+(\w+)\s*\(', t, re.M) + \
                re.findall(r'^P[0-8](\()(\w+)\)', t, re.M) + re.findall(r'^V[1-5]\((\d+), (\w+)', t, re.M):
            print("export %s%s='%s'" % (n, '.' + o if o.isdigit() else '', sym[n]))
        start = (re.findall(r'WINAPI (\w+Main)\(', t) or [start])[0]
    print("option start='%s'" % sym[start])
    for n in sorted(sym):
        if re.match(r'Ot[A-Z]', n):
            print("import '%s' %s.%s" % (sym[n], 'W32SOCK' if n == 'OtSock' else 'W32OLE', n))
    sys.exit()
tab = open(sys.argv[1], encoding='latin-1').read()
tab = set(re.findall(r'F\("(\w+)"', tab))
exp = set()
for f in sys.argv[i + 1:]:
    t = open(f, encoding='latin-1').read()
    exp |= set(re.findall(r'^K32\b[^;{(]*?\bWINAPIV?\s+(\w+)\s*\(', t, re.M))
    exp |= set(re.findall(r'^NOCON\((\w+)', t, re.M)) | set(re.findall(r'^NOWIDE\(\w+, -?\w+, (\w+)', t, re.M)) | \
        set(re.findall(r'^LAZY\d+\((\w+)', t, re.M)) | set(re.findall(r'^; K32 (\w+)', t, re.M))
fehlt = sorted(exp - set(sym))
if fehlt:
    sys.exit('w32exp.py: nicht in den Objektdateien: ' + ', '.join(fehlt))
for n in sorted(exp):
    print("export %s='%s'" % (n, sym[n]))
print("option start='%s'" % sym['KrnlStart'])
for n in sorted(sym):
    if (n.startswith('Sys') or n in tab) and n not in exp:
        print("import '%s' W32SYS.%s" % (sym[n], n))
