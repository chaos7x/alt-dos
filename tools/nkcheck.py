#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Prueft die native API von 6.x (include/natapi.h, docs/NATIVE-API-6X.md).

1. Jeder FAPI-Aufruf aus include/fapi_abi.h hat in natapi.h genau eine
   Klasse (N = NK_*, D = NKD_*, H/V = Zeilen "@H"/"@V").
2. Die Subsysteme (OS/2-Schicht, DOS-Box, Win16/GUI) nennen Aufrufe der
   Klassen N und D und die Fehler nur ueber die NK-Namen, nie als FAPI_*.
Mit -v: welche Aufrufe der Klassen H und V jedes Subsystem noch braucht
(direkt oder ueber die Makros aus apps/fapi.h) - die Liste fuer 7.x.
Aufruf: tools/nkcheck.py [-v] [Wurzel]
"""
import glob, os, re, sys

verbose = '-v' in sys.argv
args = [a for a in sys.argv[1:] if a != '-v']
root = args[0] if args else os.path.join(os.path.dirname(__file__), '..')

def read(p):
    with open(os.path.join(root, p), encoding='latin-1') as f:
        return f.read()

abi = read('include/fapi_abi.h')
calls = set(re.findall(r'^#define (FAPI_[A-Z0-9_]+) +0x[0-9A-Fa-f]{2}\b', abi, re.M))
calls -= {'FAPI_GATE'}
calls = {c for c in calls if not c.startswith('FAPI_ERR')}

nat = read('include/natapi.h')
cls = {}
err = []
for name, fapi in re.findall(r'^#define (NKD?_[A-Z0-9_]+) +(FAPI_[A-Z0-9_]+)\s*$', nat, re.M):
    k = 'D' if name.startswith('NKD_') else 'N'
    if fapi in cls:
        err.append('%s doppelt eingeteilt' % fapi)
    cls[fapi] = k
for k, line in re.findall(r'@([HV])((?: +FAPI_[A-Z0-9_]+)+)', nat):
    for fapi in line.split():
        if fapi in cls:
            err.append('%s doppelt eingeteilt' % fapi)
        cls[fapi] = k
for c in sorted(calls - set(cls)):
    err.append('%s hat keine Klasse in include/natapi.h (N/D/H/V)' % c)

# Makros aus apps/fapi.h -> Aufruf (fuer die Abhaengigkeitsliste)
mac = {}
for m, body in re.findall(r'^#define ([A-Z][A-Za-z0-9]+)\([^)]*\)(.*)$', read('apps/fapi.h'), re.M):
    f = re.search(r'FAPI_[A-Z0-9_]+', body)
    if f and f.group(0) in cls:
        mac[m] = f.group(0)

subs = {
    'OS/2-1.x': glob.glob(os.path.join(root, 'os2', '*.c')) + [os.path.join(root, 'os2', 'os2dll.h')],
    'DOS-Box':  [os.path.join(root, 'kernel', n) for n in ('dem.c', 'redir.c')],
    'Win16/GUI': glob.glob(os.path.join(root, 'gui', '*.c')),
}
banned_err = re.compile(r'\b(FAPI_ERR_[A-Z]+|FAPI_ERROR|FAPI_FAILED)\b')
for sub, files in subs.items():
    deps = {}
    for p in sorted(files):
        rel = os.path.relpath(p, root)
        for n, line in enumerate(open(p, encoding='latin-1'), 1):
            if 'nkcheck: ok' in line:       # Bruecke zu gemeinsamen Headern
                continue
            for t in re.findall(r'\bFAPI_[A-Z0-9_]+\b', line):
                k = cls.get(t)
                if k in ('N', 'D'):
                    err.append('%s:%d: %s -> %s' % (rel, n, t,
                               ('NK_' if k == 'N' else 'NKD_') + t[5:]))
                elif k in ('H', 'V'):
                    deps.setdefault(t, set()).add(rel)
            m = banned_err.search(line)
            if m:
                err.append('%s:%d: %s -> NK-Name aus natapi.h' % (rel, n, m.group(1)))
            if sub == 'Win16/GUI':
                for w in re.findall(r'\b([A-Z][A-Za-z0-9]+)\(', line):
                    f = mac.get(w)
                    if f and cls[f] in ('H', 'V'):
                        deps.setdefault(f, set()).add(rel)
    if verbose:
        print('%s braucht noch (H/V):' % sub)
        for f in sorted(deps):
            print('  %s %-18s %s' % (cls[f], f, ' '.join(sorted(deps[f]))))

if err:
    for e in err:
        print('nkcheck: ' + e)
    sys.exit(1)
print('nkcheck: %d Aufrufe eingeteilt, Subsysteme sauber' % len(calls))
