#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""OS/2-1.x-Schicht (docs/OS2-1X.md): Exportliste und Stummel einer DLL.

    os2stubs.py MODUL os2/ordinals.txt quelle.c[,quelle2.c] stummel.asm exporte.lnk

Liest aus os2/ordinals.txt alle Funktionen von MODUL. Was quelle.c als
`USHORT API NAME(` (in .asm `global NAME ; API`) selbst bietet, wird nur exportiert; fuer den Rest
entsteht ein Stummel (NASM), der os2_missing(Ordinalzahl) ruft (Zeile auf
der Fehlerausgabe), ERROR_INVALID_FUNCTION liefert und die Argumente vom
Stapel nimmt (PASCAL). Funktionen ohne bekannte Argumentgroesse ("-")
bekommen keinen Stummel - ein Programm, das sie importiert, laedt nicht
(der Lader nennt die Funktion im DMESG).
"""
import re
import sys


def main():
    mod, ordf, src, asm, lnk = sys.argv[1:6]
    have = set()
    for f in src.split(','):
        have |= set(re.findall(r'^global\s+(\w+)\s*; API' if f.endswith('.asm') else
                               r'USHORT\s+API\s+(\w+)\s*\(',
                               open(f, encoding='latin-1').read(), re.M))
    rows = []
    for line in open(ordf, encoding='latin-1'):
        line = line.split('#', 1)[0].split()
        if len(line) == 4 and line[0] == mod:
            rows.append((int(line[1]), line[2], line[3]))
    known = {n for _, n, _ in rows}
    extra = have - known
    if extra:
        sys.exit('os2stubs: %s nicht in %s: %s' % (src, ordf, ' '.join(sorted(extra))))
    a = ['; Erzeugt von tools/os2stubs.py - nicht von Hand aendern',
         'cpu 286',
         'segment _TEXT class=CODE public align=1 use16',
         'extern os2_missing_']
    e = []
    for o, n, b in sorted(rows):
        if n in have:
            e.append('export %s.%d' % (n, o))
        elif b[0] == '=':               # Konstante: Platzhalter, neconst.py
            a += ['global %s' % n, '%s:' % n]
            e.append('export %s.%d' % (n, o))
        elif b != '-':
            a += ['global %s' % n,
                  '%s:' % n,
                  '    mov ax, %d' % o,
                  '    push cs',
                  '    call os2_missing_',
                  '    mov ax, 1',
                  '    retf %s' % b if b != '0' else '    retf']
            e.append('export %s.%d' % (n, o))
    open(asm, 'w').write('\n'.join(a) + '\n')
    open(lnk, 'w').write('\n'.join(e) + '\n')


if __name__ == '__main__':
    main()
