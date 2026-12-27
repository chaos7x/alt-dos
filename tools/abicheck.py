#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Festgeschriebene Schnittstellen zu Konsole und Oberflaeche pruefen
(docs/DDI.md "Konsole und Oberflaeche").

    abicheck.py            vergleicht die Kopfdateien mit
                           tests/sdk/schnittstellen.txt, Abbruch, wenn etwas
                           Festgeschriebenes fehlt oder anders ist oder
                           Neues noch nicht eingetragen ist
    abicheck.py --neu      haengt Neues hinten an (aendert nie eine Zeile)

Zeilen: "zahl NAME WERT", "feld STRUKTUR NR TYP NAME", "aufruf NR NAME"
(gui/native.txt). Strukturen haben feste Groesse: ein neues Feld ist dort
ebenso ein Fehler wie ein geaendertes.
"""
import os, re, sys

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
LISTE = os.path.join(root, 'tests', 'sdk', 'schnittstellen.txt')
QUELLEN = [     # Datei, Konstanten, Strukturen
    ('include/fapi_abi.h', r'VW_\w+|FAPI_VIOWIN', ['fapi_viowin', 'fapi_viosnap']),
    ('include/guiproto.h', r'(?:GN|GQ|GT|EW)_\w+', ['gnhdr', 'gnfr', 'gtask', 'gnexec']),
]

def lies(p):
    with open(os.path.join(root, p), encoding='latin-1') as f:
        return f.read()

ist = []
for datei, muster, structs in QUELLEN:
    t = re.sub(r'/\*.*?\*/', ' ', lies(datei), flags=re.S)
    for n, w in re.findall(r'^[ \t]*#define[ \t]+(%s)[ \t]+(.+?)[ \t]*$' % muster, t, re.M):
        ist.append('zahl %s %s' % (n, w))
    for s in structs:
        m = re.search(r'struct %s \{(.*?)\};' % s, t, re.S)
        if not m:
            sys.exit('abicheck: struct %s fehlt in %s' % (s, datei))
        nr = 0
        for decl in m[1].split(';'):
            decl = ' '.join(decl.split())
            if not decl:
                continue
            typ, namen = re.match(r'((?:(?:unsigned|signed|short|long|int|char) )+)(.*)', decl).groups()
            for name in namen.split(','):
                nr += 1
                ist.append('feld %s %d %s %s' % (s, nr, typ.strip(), name.strip()))
nr = 0
for l in lies('gui/native.txt').splitlines():
    l = l.split('#')[0].strip()
    if l:
        nr += 1
        ist.append('aufruf %d %s' % (nr, l))

fest = [l.rstrip('\n') for l in open(LISTE, encoding='latin-1')] if os.path.exists(LISTE) else []
fest = [l for l in fest if l and l[0] != '#']

def platz(l):               # was die Zeile festlegt, ohne den Wert
    w = l.split()
    return ' '.join(w[:3] if w[0] == 'feld' else w[:2])

jetzt = {platz(l): l for l in ist}
err = []
for l in fest:
    n = jetzt.get(platz(l))
    if n != l:
        err.append('festgeschrieben "%s", jetzt %s' % (l, '"%s"' % n if n else 'weg'))
bekannt = {platz(l) for l in fest}
voll = {l.split()[1] for l in fest if l.startswith('feld ')}
neu = []
for l in ist:
    if platz(l) in bekannt:
        continue
    if l.startswith('feld ') and l.split()[1] in voll:
        err.append('neues Feld in Struktur fester Groesse: "%s"' % l)
    else:
        neu.append(l)
if '--neu' in sys.argv and not err:
    kopf = not os.path.exists(LISTE)
    with open(LISTE, 'a', encoding='latin-1') as f:
        if kopf:
            f.write('# Festgeschriebene Schnittstellen (tools/abicheck.py, docs/DDI.md\n'
                    '# "Konsole und Oberflaeche"). Nur hinten anhaengen (--neu), nie aendern.\n')
        f.write(''.join(l + '\n' for l in neu))
    print('abicheck: %d Zeilen angehaengt' % len(neu))
    neu = []
for l in neu:
    err.append('neu, noch nicht festgeschrieben: "%s" (tools/abicheck.py --neu)' % l)
for e in err:
    print('abicheck: ' + e)
sys.exit(1 if err else 0)
