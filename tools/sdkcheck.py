#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Haelt die Schnittstellen fuer SDK und DDK zusammen (docs/SDK-DDK.md).

1. Jeder oeffentliche FAPI-Aufruf (nicht als @INTERN in include/fapi_abi.h
   genannt) hat einen C-Namen in apps/fapi.h oder apps/fapios2.h.
2. Die FAPI-Tabelle in docs/FUNKTIONEN.md nennt jeden Aufruf genau einmal
   unter seiner Nummer; interne tragen dort "(intern)". Die Namen in der
   Spalte "Funktion" gibt es in den Headern, und sie fuehren zu derselben
   Nummer. Umgekehrt steht jeder Name der Header in der richtigen Zeile.
3. DevHlp-Nummern (DH_*) sind eindeutig und in docs/ beschrieben.
4. Makros der Programm-Header rufen nur, was es dort gibt: der Compiler
   sieht ein Makro erst, wenn es jemand benutzt (AudMidiRead rief bis
   29.12.2026 ein F3, das nirgends stand).
Aufruf: tools/sdkcheck.py [-v] [Wurzel]
"""
import glob, os, re, sys

verbose = '-v' in sys.argv
args = [a for a in sys.argv[1:] if a != '-v']
root = args[0] if args else os.path.join(os.path.dirname(__file__), '..')
err = []

def read(p):
    with open(os.path.join(root, p), encoding='utf-8', errors='replace') as f:
        return f.read()

abi = read('include/fapi_abi.h')
num = {n: int(v, 16) for n, v in
       re.findall(r'^#define (FAPI_[A-Z0-9_]+) +0x([0-9A-Fa-f]{2})\b', abi, re.M)
       if n != 'FAPI_GATE'}
call = {v: n for n, v in num.items()}
if len(call) != len(num):
    err.append('fapi_abi.h: Nummer doppelt vergeben')
intern = set()
for line in re.findall(r'@INTERN((?: +FAPI_[A-Z0-9_]+)+)', abi):
    intern |= set(line.split())
for n in sorted(intern - set(num)):
    err.append('fapi_abi.h: @INTERN %s gibt es nicht' % n)

# C-Namen -> Aufruf: Makros (auch ueber ein anderes Makro) und die
# Funktionen aus fapios2.h
names = {}
fapi = read('apps/fapi.h').replace('\\\n', ' ')
later = []
for m, body in re.findall(r'^#define ([A-Z][a-z][A-Za-z0-9]+)\([^)]*\)(.*)$', fapi, re.M):
    f = [x for x in re.findall(r'FAPI_[A-Z0-9_]+', body) if x in num]
    if f:
        names[m] = f[0]
    else:
        later.append((m, body))
for m, body in later:
    f = [names[x] for x in re.findall(r'\b[A-Z][A-Za-z0-9]+(?=\()', body) if x in names]
    if f:
        names[m] = f[0]
os2 = read('apps/fapios2.h')
for m, body in re.findall(r'^FIO_API unsigned (Dos\w+)\(.*?\n\{(.*?)\n\}', os2, re.M | re.S):
    f = [x for x in re.findall(r'FAPI_[A-Z0-9_]+', body) if x in num]
    if f:
        names[m] = f[0]
for n in sorted(set(num) - intern - set(names.values())):
    err.append('%s ist oeffentlich, hat aber keinen Namen in apps/fapi.h' % n)

# Tabelle
doc = read('docs/FUNKTIONEN.md')
tab = doc[doc.index('\n## FAPI'):]
tab = tab[:tab.index('\n\nHandles 0, 1, 2')]
seen = {}
for nr, col, rest in re.findall(r'^\| *(\d+) *\| *(.*?) *\|(.*)$', tab, re.M):
    nr = int(nr)
    if nr in seen:
        err.append('Tabelle: Nummer %d doppelt' % nr)
    seen[nr] = col + ' ' + rest
    n = call.get(nr)
    if not n:
        if col != '\u2013':
            err.append('Tabelle: %d %s hat keine Nummer in fapi_abi.h' % (nr, col))
        continue
    if ('(intern)' in col) != (n in intern):
        err.append('Tabelle: %d %s - Kennzeichen (intern) passt nicht zu @INTERN' % (nr, col))
    if n in intern:
        continue
    for w in re.findall(r'\b(?:Dos|Vio|Kbd|Mou)[A-Z]\w*', col):
        if names.get(w) != n:
            err.append('Tabelle: %d %s - Header kennt %s' %
                       (nr, w, names.get(w, 'den Namen nicht')))
for v, n in sorted(call.items()):
    if v not in seen:
        err.append('Tabelle: %s (%d) fehlt' % (n, v))
for m, n in sorted(names.items()):
    row = seen.get(num[n], '')
    if n not in intern and not re.search(r'\b%s\b' % m, row):
        err.append('Tabelle: %d nennt %s nicht' % (num[n], m))

# DevHlp
docs = ''.join(read(os.path.relpath(p, root))
               for p in glob.glob(os.path.join(root, 'docs', '*.md')))
dh = {}
for h in ('drv', 'net', 'vdd', 'comddi', 'lptddi'):
    for n, v in re.findall(r'^#define (DH_[A-Z0-9]+) +(\d+)\b', read('include/%s.h' % h), re.M):
        if v in dh:
            err.append('DevHlp %s: %s und %s' % (v, dh[v], n))
        dh[v] = n
        if not re.search(r'\b%s\b' % n, docs):
            err.append('%s steht in keinem Dokument' % n)

# Makros: jeder Name vor einer Klammer ist Parameter, Makro oder Funktion
prog = ['include/%s.h' % h for h in ('fapiver', 'fapi_abi', 'fapi_err', 'fx',
        'guiproto', 'regproto')] + ['apps/%s.h' % h for h in ('fapi', 'fapios2', 'atgui', 'util')]
text = {p: re.sub(r'/\*.*?\*/', ' ', read(p), flags=re.S).replace('\\\n', ' ') for p in prog}
known = {'sizeof', 'if', 'while', 'for', 'switch', 'return', '__based', '__segname'}
macros = []
for p, t in text.items():
    for n, par, body in re.findall(r'^[ \t]*#[ \t]*define[ \t]+(\w+)(\([^)]*\))?(.*)$', t, re.M):
        known.add(n)
        macros.append((p, n, re.findall(r'\w+', par), body))
    known |= set(re.findall(r'\b(\w+)[ \t]*\(', re.sub(r'^[ \t]*#.*$', '', t, flags=re.M)))
for p, n, par, body in macros:
    for w in re.findall(r'\b([A-Za-z_]\w*)[ \t]*\(', re.sub(r'"[^"]*"', '', body)):
        if w not in known and w not in par:
            err.append('%s: Makro %s ruft %s, das gibt es nicht' % (p, n, w))

if verbose:
    for v, n in sorted(call.items()):
        print('%3d %-20s %s %s' % (v, n, 'intern    ' if n in intern else 'oeffentl. ',
              ' '.join(sorted(m for m, f in names.items() if f == n))))
if err:
    for e in err:
        print('sdkcheck: ' + e)
    sys.exit(1)
print('sdkcheck: %d Aufrufe oeffentlich, %d intern, %d DevHlp - Header und Doku stimmig'
      % (len(num) - len(intern), len(intern), len(dh)))
