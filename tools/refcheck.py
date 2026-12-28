#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Haelt docs/FAPI-REFERENZ.md, docs/GUI-REFERENZ.md und die Header zusammen
(docs/SDK-DDK.md).

1. Jeder oeffentliche C-Name aus apps/fapi.h und apps/fapios2.h steht genau
   einmal als Aufruf ("- `r = Name(...)`: ...") in der Referenz, mit der
   Parameterzahl des Headers, unter einer Ueberschrift, die ihn nennt oder
   deren Eintrag die Nummer des Aufrufs traegt; Internes steht nicht dort.
2. Genannte FAPI_ERR_*, Strukturen und Konstanten gibt es in den Headern.
3. Die Beispiele (```c) werden einzeln uebersetzt, wenn ein Ordner fuer die
   Zwischendateien angegeben ist (wcc muss im PATH sein).
4. Dasselbe fuer die Oberflaeche: Prototypen aus apps/atgui.h (ausser
   @INTERN) gegen docs/GUI-REFERENZ.md, dort ohne Nummern.
5. docs/TREIBER-HANDBUCH.md gegen die Header des DDK: jedes DH_* und jeder
   Befehl DRV_* hat einen Abschnitt mit seiner Nummer, jedes DH_* einen
   Aufruf, jeder Auftrag der Klassen (AR_*, IFSM_* ...) ist genannt,
   Nummern in Klammern, Konstanten, Strukturen und Hilfsfunktionen stimmen.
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


def zerlege(datei, d, kopf):
    """Beispiele (Datei, Zeile, Einbindungen, Text) und Text ohne sie"""
    return ([(datei, d.count('\n', 0, m.start()) + 2, kopf, m.group(1))
             for m in re.finditer(r'^```c\n(.*?)^```$', d, re.M | re.S)],
            re.sub(r'^```c\n.*?^```$', '', d, flags=re.M | re.S))


beispiele, text = zerlege('FAPI-REFERENZ.md', doc, '#include "fapi.h"\n')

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

# ---- Oberflaeche ----
atgui = read('apps/atgui.h')
gnames = {}
for m, par, rest in re.findall(r'^[A-Za-z][\w ]*?[ *]+((?:Gui|Dlg)\w+)\(([^;{]*?)\);(.*)$',
                               atgui, re.M):
    if '@INTERN' not in rest:
        gnames[m] = zahl(par)
gdoc = read('docs/GUI-REFERENZ.md')
gbeisp, gtext = zerlege('GUI-REFERENZ.md', gdoc, '#include "fapi.h"\n#include "atgui.h"\n')
beispiele += gbeisp
gseen = {}
for ein in re.split(r'^### ', gtext, flags=re.M)[1:]:
    kopf, rest = ein.split('\n## ')[0].split('\n', 1)
    for n, par in re.findall(r'^- `(?:\w+ = )?((?:Gui|Dlg)\w+)\(([^)`]*)\)`', rest, re.M):
        if n not in gnames:
            err.append('%s: %s gibt es in atgui.h nicht' % (kopf, n))
        elif zahl(par) != gnames[n]:
            err.append('%s: %s hat im Header %d Parameter' % (kopf, n, gnames[n]))
        if n in gseen:
            err.append('%s steht zweimal' % n)
        gseen[n] = kopf
        if n not in kopf.split(', '):
            err.append('%s: Ueberschrift nennt %s nicht' % (kopf, n))
    for n in re.findall(r'\b(?:Gui|Dlg)\w+', kopf):
        if gseen.get(n) != kopf:
            err.append('%s: kein Aufruf fuer %s' % (kopf, n))
for n in sorted(set(gnames) - set(gseen)):
    err.append('%s fehlt in der GUI-Referenz' % n)
for n in sorted(set(re.findall(r'\b(?:Gui|Dlg)[A-Z]\w+', gdoc)) - set(gnames)):
    err.append('%s gibt es nicht (GUI-Referenz)' % n)
gkopf = kopfzeilen + atgui + read('include/guiproto.h')
for w in sorted(set(re.findall(r'\b[A-Z][A-Z0-9]*_[A-Z0-9_]+\b(?!\*)', gdoc)) - {'HKEY_LOCAL_MACHINE'}):
    if not re.search(r'#define %s\b' % w, gkopf):
        err.append('Konstante %s gibt es nicht (GUI-Referenz)' % w)
for w in sorted(set(re.findall(r'\b([A-Z][A-Z0-9]*_[A-Z]*)\*', gtext))):
    if not re.search(r'#define %s[A-Z0-9]' % w, gkopf):
        err.append('Konstanten %s* gibt es nicht (GUI-Referenz)' % w)

# ---- Treiber ----
dh = ''.join(read(p) for p in
             ['include/%s.h' % n for n in 'drv net vdd comddi lptddi usbddi ifsmod pdi gdr fx'.split()] +
             ['drivers/%s.h' % n for n in
              'drvlib drvinfo netlib gfxddi usblib cdaudio'.split()] +
             ['pdr/pdrlib.h', 'ifs/modutil.h']) + abi
dn = {n: int(v, 0) for n, v in
      re.findall(r'^#define (\w+)[ \t]+(0x[0-9A-Fa-f]+|\d+)\b', dh, re.M)}
ddoc = read('docs/TREIBER-HANDBUCH.md')
dbeisp, dtext = zerlege('TREIBER-HANDBUCH.md', ddoc, '#include "drvlib.h"\n')
befehle = {n for n in dn if n.startswith('DH_') or n in re.findall(
    r'\bDRV_[A-Z]+\b', re.search(r'#define DRV_INIT.*?#define DRV_MAXUNITS', dh, re.S).group(0))}
befehle -= {'DRV_OK', 'DRV_MAXUNITS'}
dseen = set()
for ein in re.split(r'^### ', dtext, flags=re.M)[1:]:
    kopf, rest = ein.split('\n## ')[0].split('\n', 1)
    n = kopf.split(', ')
    if not set(n) <= befehle:
        err.append('%s: kein Befehl aus den Treiber-Headern' % kopf)
        continue
    m = re.match(r'\s*Nummern? ([0-9, und]+)', rest)
    if not m or [int(x) for x in re.findall(r'\d+', m.group(1))] != [dn[x] for x in n]:
        err.append('%s: Nummern sind %s' % (kopf, [dn[x] for x in n]))
    for x in n:
        if x in dseen:
            err.append('%s steht zweimal' % x)
        dseen.add(x)
        if x.startswith('DH_') and not re.search(r'^- `devhlp\(%s(, [^,`]+){3}\)`' % x, rest, re.M):
            err.append('%s: Zeile mit dem Aufruf fehlt' % x)
for x in sorted(befehle - dseen):
    err.append('%s fehlt im Treiberhandbuch' % x)
for n, v in re.findall(r'`(\w+)` \((\d+|[0-9A-F]+h)\)', dtext):
    if n in dn and dn[n] != (int(v[:-1], 16) if v.endswith('h') else int(v)):
        err.append('%s ist %d (Treiberhandbuch: %s)' % (n, dn[n], v))
auftraege = [n for n in dn if re.match(r'(AR|NC|CM|IFSM|VS|UD|CL|HC)_', n) or
             re.match(r'DDI_(?!VER)', n) or re.match(r'PDI_(?!OK|ERR|VER|OUT|BPR)', n)]
for n in sorted(auftraege):
    if not re.search(r'`%s`' % n, dtext):
        err.append('%s fehlt im Treiberhandbuch' % n)
for w in sorted(set(re.findall(r'\b[A-Z][A-Z0-9]*_[A-Z0-9_]+\b(?!\*)', dtext)) - {'MK_FP'}):
    if not re.search(r'#define %s\b' % w, dh):
        err.append('Konstante %s gibt es nicht (Treiberhandbuch)' % w)
for w in sorted(set(re.findall(r'\b([A-Z][A-Z0-9]*_[A-Z]*)\*', dtext))):
    if not re.search(r'#define %s[A-Z0-9]' % w, dh):
        err.append('Konstanten %s* gibt es nicht (Treiberhandbuch)' % w)
for w in sorted(set(re.findall(r'struct\s+([a-z]+_[a-z0-9_]+)', dtext))):
    if not re.search(r'struct %s \{' % w, dh):
        err.append('struct %s gibt es nicht (Treiberhandbuch)' % w)
for w in sorted(set(re.findall(r'`([a-z][a-z_0-9]+)\(', dtext)) - {'strategy', 'init'}):
    if not re.search(r'\b%s\(' % w, dh):
        err.append('Hilfe %s() gibt es nicht (Treiberhandbuch)' % w)

if bau and not err:
    c = os.path.join(bau, 'refcheck.c')
    o = os.path.join(bau, 'refcheck.o')
    for datei, zeile, kopf, b in beispiele + dbeisp:
        extra = (['-zu', '-i=' + os.path.join(root, 'drivers')]
                 if datei == 'TREIBER-HANDBUCH.md' else [])
        with open(c, 'w', encoding='latin-1') as f:
            f.write('%s#line %d "%s"\n%s' % (kopf, zeile, datei, b))
        r = subprocess.run(['wcc', '-q', '-ms', '-2', '-s', '-zl', '-zls', '-d0', '-ox', '-wx',
                            '-we', '-dFAPI_LIB', *extra, '-i=' + os.path.join(root, 'apps'),
                            '-i=' + os.path.join(root, 'include'), '-fo=' + o, c],
                           cwd=bau, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if r.returncode:
            err.append('Beispiel in %s, Zeile %d:\n%s' % (datei, zeile, r.stdout))
    for x in (c, o):
        if os.path.exists(x):
            os.unlink(x)

if err:
    for e in err:
        print('refcheck: ' + e)
    sys.exit(1)
print('refcheck: %d Namen in der FAPI-Referenz, %d in der GUI-Referenz, %d im Treiberhandbuch, '
      '%d Beispiele%s' % (len(seen), len(gseen), len(dseen) + len(auftraege),
                          len(beispiele + dbeisp), ' uebersetzt' if bau else ''))
