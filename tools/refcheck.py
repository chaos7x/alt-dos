#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Haelt docs/FAPI-REFERENZ.md und die Header zusammen (docs/SDK-DDK.md).

1. Jeder oeffentliche C-Name aus apps/fapi.h und apps/fapios2.h steht genau
   einmal als Aufruf ("- `r = Name(...)`: ...") in der Referenz, mit der
   Parameterzahl des Headers, unter einer Ueberschrift, die ihn nennt oder
   deren Eintrag die Nummer des Aufrufs traegt; Internes steht nicht dort.
2. Genannte FAPI_ERR_*, Strukturen und Konstanten gibt es in den Headern.
3. Die Beispiele (```c) werden einzeln uebersetzt, wenn ein Ordner fuer die
   Zwischendateien angegeben ist (wcc muss im PATH sein).
Aufruf: tools/refcheck.py [BAU]
"""
import os, re, subprocess, sys

root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
bau = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else None
err = []


def read(p):
    with open(os.path.join(root, p), encoding='utf-8', errors='replace') as f:
        return f.read()


abi = read('include/fapi_abi.h')
num = {n: int(v, 16) for n, v in
       re.findall(r'^#define (FAPI_[A-Z0-9_]+) +0x([0-9A-Fa-f]{2})\b', abi, re.M)}
intern = set()
for line in re.findall(r'@INTERN((?: +FAPI_[A-Z0-9_]+)+)', abi):
    intern |= set(line.split())

# Name -> (Aufruf, Parameterzahl)
names = {}
later = []
fapi = read('apps/fapi.h').replace('\\\n', ' ')
os2 = read('apps/fapios2.h')


def zahl(par):
    return len([x for x in par.split(',') if x.strip() and x.strip() != 'void'])


for m, par, body in re.findall(r'^#define ([A-Z][a-z][A-Za-z0-9]+)\(([^)]*)\)(.*)$',
                               fapi + os2, re.M):
    f = [x for x in re.findall(r'FAPI_[A-Z0-9_]+', body) if x in num]
    if f:
        names[m] = (f[0], zahl(par))
    else:
        later.append((m, par, body))
for m, par, body in later:
    f = [names[x][0] for x in re.findall(r'\b[A-Z][A-Za-z0-9]+(?=\()', body) if x in names]
    if f:
        names[m] = (f[0], zahl(par))
for m, par, body in re.findall(r'^FIO_API unsigned (Dos\w+)\(([^)]*)\)\n\{(.*?)\n\}', os2,
                               re.M | re.S):
    f = [x for x in re.findall(r'FAPI_[A-Z0-9_]+', body) if x in num]
    if f:
        names[m] = (f[0], zahl(par))

doc = read('docs/FAPI-REFERENZ.md')
beispiele = [(doc.count('\n', 0, m.start()) + 2, m.group(1))
             for m in re.finditer(r'^```c\n(.*?)^```$', doc, re.M | re.S)]
text = re.sub(r'^```c\n.*?^```$', '', doc, flags=re.M | re.S)

seen = {}
for ein in re.split(r'^### ', text, flags=re.M)[1:]:
    ein = ein.split('\n## ')[0]
    kopf, rest = ein.split('\n', 1)
    calls = re.findall(r'^- `(?:\w+ = )?([A-Z][A-Za-z0-9]+)\(([^)`]*)\)`', rest, re.M)
    if not calls:
        continue
    m = re.search(r'^`([0-9A-F]{2})h` \u00b7 ab \d', rest, re.M)
    if not m:
        err.append('%s: Zeile mit Nummer und Version fehlt' % kopf)
        continue
    nrn = {int(x, 16) for x in re.findall(r'`([0-9A-F]{2})h`', rest)}
    for n, par in calls:
        if n not in names:
            err.append('%s: %s gibt es in den Headern nicht' % (kopf, n))
            continue
        f, k = names[n]
        if f in intern:
            err.append('%s: %s ist intern' % (kopf, n))
        if num[f] not in nrn:
            err.append('%s: %s hat die Nummer %02Xh' % (kopf, n, num[f]))
        if zahl(par) != k:
            err.append('%s: %s hat im Header %d Parameter' % (kopf, n, k))
        if seen.get(n, kopf) != kopf:
            err.append('%s steht unter "%s" und "%s"' % (n, seen[n], kopf))
        seen[n] = kopf
    for n in re.findall(r'\b[A-Z][a-z]+[A-Z]\w+', kopf):
        if n not in seen:
            err.append('%s: kein Aufruf fuer %s' % (kopf, n))
for n in sorted(names):
    if names[n][0] not in intern and n not in seen:
        err.append('%s fehlt' % n)

# Konstanten und Strukturen, auch in den Beispielen
kopfzeilen = abi + fapi + os2 + read('include/fapiver.h')
for w in sorted(set(re.findall(r'\b[A-Z][A-Z0-9]*_[A-Z0-9_]+\b(?!\*)', doc)) - {'MK_FP'}):
    if not re.search(r'\b%s\b' % w, kopfzeilen):
        err.append('Konstante %s gibt es nicht' % w)
for w in sorted(set(re.findall(r'\b([A-Z][A-Z0-9]*_)\*', text))):
    if not re.search(r'\b%s[A-Z0-9]' % w, kopfzeilen):
        err.append('Konstanten %s* gibt es nicht' % w)
for w in sorted(set(re.findall(r'\bfapi_[a-z0-9_]+\b', text)) - {'fapi_call', 'fapi_abi', 'fapi_err'}):
    if not re.search(r'\bstruct %s \{' % w, abi):
        err.append('struct %s gibt es nicht' % w)
for n in sorted(set(re.findall(r'\b((?:Dos|Vio|Kbd|Mou|Aud|Fm|Midi|Awe)[A-Z]\w+)', doc))):
    if n not in names and n != 'DosSetSigHandler':
        err.append('%s gibt es nicht' % n)

if bau and not err:
    c = os.path.join(bau, 'refcheck.c')
    o = os.path.join(bau, 'refcheck.o')
    for zeile, b in beispiele:
        with open(c, 'w', encoding='latin-1') as f:
            f.write('#include "fapi.h"\n#line %d "FAPI-REFERENZ.md"\n%s' % (zeile, b))
        r = subprocess.run(['wcc', '-q', '-ms', '-2', '-s', '-zl', '-zls', '-d0', '-ox', '-wx',
                            '-we', '-dFAPI_LIB', '-i=' + os.path.join(root, 'apps'),
                            '-i=' + os.path.join(root, 'include'), '-fo=' + o, c],
                           cwd=bau, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if r.returncode:
            err.append('Beispiel in Zeile %d:\n%s' % (zeile, r.stdout))
    for x in (c, o):
        if os.path.exists(x):
            os.unlink(x)

if err:
    for e in err:
        print('refcheck: ' + e)
    sys.exit(1)
print('refcheck: %d Namen in der FAPI-Referenz, %d Beispiele%s' %
      (len(seen), len(beispiele), ' uebersetzt' if bau else ''))
