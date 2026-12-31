#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
mksdk.py - SDK- und DDK-Archiv packen (docs/SDK-DDK.md "Aufbau des Pakets")

Legt Header, Bibliotheken, Quellen, Beispiele und Vorlagen aus dem
Quellbaum nach BAU/atsdk und packt daraus ein ZIP. Aenderungen auf dem Weg:
  - Includes mit Pfad ("../include/x.h") werden zu "x.h",
  - fapiver.h bekommt die feste Nummer aus VERSION und schaltet FAPI_LIB
    ein (puts und Signalweiche kommen aus FAPI.LIB),
  - include/nbapi.h (Kern, Quelltext) heisst nbkern.h, weil es auch
    apps/nbapi.h gibt,
  - Texte bekommen Zeilenenden CR LF und Codepage 437,
  - Dokumente (.md) werden zu einfachem Text fuer dok/ (mdtext).
Die Objektdateien und Bibliotheken (286-Code) hat build.sh vorher nach
BAU/sdk gebaut; mkfx-Programme fuer DOS, Windows und Linux ebenso.

Aufruf: mksdk.py BAU AUSGABE.ZIP
"""
import os
import re
import shutil
import sys
import textwrap
import zipfile

B, OUT = sys.argv[1], sys.argv[2]
Z = B + '/atsdk'

# Ziel -> Quelle; Ordner der Programme (SDK, eCos-Ausnahme) und Treiber (GPL)
DATEIEN = {}


def dazu(ziel, *quellen):
    for q in quellen:
        n = os.path.basename(q)
        DATEIEN[ziel + '/' + n] = q


dazu('h', *('include/%s.h' % n for n in
            'fapi_abi fapi_err fapiver fx guiproto nbw nbwcli nbmail'.split()))
dazu('h', *('apps/%s.h' % n for n in 'fapi fapios2 util atgui nbapi'.split()))
dazu('lib', *(B + '/sdk/' + n for n in
              'crt0.obj stub.bin fapi.lib util.lib atgui.lib netbios.lib'.split()))
dazu('bin', B + '/sdk/mkfx.exe', B + '/sdk/mkfxnt.exe', B + '/sdk/mkfx')
dazu('src', *('apps/' + n for n in 'crt0.asm util.c atgui.c atguiint.h guiclip.c guivid.c guifont.c guijrn.c guihelp.c nbapi.c'.split()))
dazu('src', *('sdk/' + n for n in 'puts.c sig.c os2.c lmath.asm'.split()))
dazu('src', 'tools/stub.asm', 'tools/mkfx.c', B + '/guinat.h', 'sdk/paket/src/makefile')
DATEIEN['src/nbkern.h'] = 'include/nbapi.h'
dazu('ddk/h', *('include/%s.h' % n for n in 'drv net pdi gdr ifsmod vdd usbddi comddi lptddi'.split()))
dazu('ddk/h', *('drivers/%s.h' % n for n in
                'drvlib drvinfo netlib gfxddi usblib cdaudio'.split()))
dazu('ddk/h', 'pdr/pdrlib.h', 'ifs/modutil.h')
dazu('ddk/lib', B + '/sdk/dcrt0.obj', B + '/sdk/dcrt0fx2.obj')
dazu('ddk/src', 'drivers/dcrt0.asm')
DATEIEN['sdk.mif'] = 'sdk/paket/sdk.mif'
DATEIEN['ddk/ddk.mif'] = 'sdk/paket/ddk.mif'
DATEIEN['dok/fapi.txt'] = 'docs/FAPI-REFERENZ.md'
DATEIEN['dok/gui.txt'] = 'docs/GUI-REFERENZ.md'
DATEIEN['ddk/treiber.txt'] = 'docs/TREIBER-HANDBUCH.md'     # GPL ohne Ausnahme
DATEIEN['liesmich.txt'] = 'sdk/paket/liesmich.txt'
DATEIEN['lizenz/gpl2.txt'] = 'LICENSE'
DATEIEN['lizenz/ecosausn.txt'] = 'LICENSES/eCos-exception-2.0.txt'
for wo, ziel in (('beispiel', 'beispiel'), ('vorlage', 'ddk/vorlage')):
    for d, _, fs in os.walk('sdk/paket/' + wo):
        for f in fs:
            r = os.path.relpath(os.path.join(d, f), 'sdk/paket/' + wo)
            DATEIEN[ziel + '/' + r] = os.path.join(d, f)

TEXT = ('.c', '.h', '.asm', '.txt', '.mif', '.mak')
VERS = open('VERSION').read().strip()


def fapiver(t):
    m = re.search(r'#define\s+ATDOS_FAPI\s+(\w+)', open(B + '/atver.h').read())
    kopf = t[:t.index('/*\n')]
    return kopf + '''/*
 * FAPI-Version, fuer die uebersetzt wird (Haupt << 8 | Neben * 10): dieses
 * SDK gehoert zu AT-DOS %s. Fuer eine aeltere Version vorgeben:
 * wcc -dFAPI_VERSION=0x063C (6.6) - gedacht fuer eigene Weichen, die
 * Header zeigen immer alle Aufrufe.
 */
#ifndef FAPIVER_H
#define FAPIVER_H

#ifndef FAPI_VERSION
#define FAPI_VERSION        %s
#endif

/* puts und die Signalweiche liegen in FAPI.LIB (fapi.h) */
#ifndef FAPI_LIB
#define FAPI_LIB
#endif

#endif
''' % (VERS, m.group(1))


def mdtext(t, breite=78):
    """Markdown -> Text: Ueberschriften unterstrichen, Tabellen in Spalten,
    Beispiele eingerueckt, vorn ein Inhaltsverzeichnis"""
    def glatt(s):
        return re.sub(r'\*\*(.+?)\*\*', r'\1', s).replace('`', '')

    def tabelle(z):
        z = [[glatt(c.strip()) for c in x.strip('|').split('|')] for x in z]
        del z[1]                                # Trennzeile
        w = [max(len(x[i]) for x in z) for i in range(len(z[0]))]
        w[-1] = max(20, breite - sum(w[:-1]) - 2 * (len(w) - 1))
        z.insert(1, ['-' * min(b, max(len(x[i]) for x in z)) for i, b in enumerate(w)])
        for x in z:
            zellen = [textwrap.wrap(c, b) or [''] for c, b in zip(x, w)]
            for k in range(max(map(len, zellen))):
                yield '  '.join((c[k] if k < len(c) else '').ljust(b)
                                for c, b in zip(zellen, w)).rstrip()

    aus, tab, inhalt, code = [], [], [], False
    for z in re.sub(r'<!--.*?-->\n', '', t, flags=re.S).split('\n') + ['']:
        if tab and not z.startswith('|'):
            aus += tabelle(tab)
            tab = []
        if z.startswith('```'):
            code = not code
        elif code:
            aus.append(('    ' + z).rstrip())
        elif z.startswith('|'):
            tab.append(z)
        elif re.match('#+ ', z):
            n, s = z.split(' ', 1)
            if len(n) > 1:
                inhalt += textwrap.wrap(s, breite, initial_indent='  ' * (len(n) - 2),
                                        subsequent_indent='      ')
            aus += [s, ('=' if len(n) < 3 else '-') * len(s)]
        else:
            aus.append(glatt(z))
    aus[3:3] = ['Inhalt', '------', ''] + inhalt + ['']
    t = '\n'.join(aus).rstrip() + '\n'
    for a, b in (('\u201e', '"'), ('\u201c', '"'), ('\u2013', '-'), ('\u2192', '->'),
                 ('\u2026', '...'), ('\u00d7', 'x')):
        t = t.replace(a, b)
    return t


def text(ziel, roh):
    t = roh.decode('utf-8').replace('\r\n', '\n')
    if DATEIEN[ziel].endswith('.md'):
        t = mdtext(t)
        t.encode('cp437')                       # jedes Zeichen muss es geben
    if ziel == 'h/fapiver.h':
        t = fapiver(t)
    t = t.replace('@VERSION@', VERS)
    if ziel == 'src/nbapi.c':
        t = t.replace('"../include/nbapi.h"', '"nbkern.h"')
    t = re.sub(r'(#include ")(?:\.\./\w+/)', r'\1', t)
    m = re.search(r'#include "[^"]*/', t)
    if m:
        sys.exit('mksdk: %s bindet noch einen Pfad ein (%s)' % (ziel, m.group(0)))
    return t.replace('\n', '\r\n').encode('cp437', 'replace')


def main():
    shutil.rmtree(Z, ignore_errors=True)
    for ziel, q in sorted(DATEIEN.items()):
        n = os.path.basename(ziel)
        if not re.match(r'^[a-z0-9_\-]{1,8}(\.[a-z0-9]{1,3})?$', n):
            sys.exit('mksdk: %s ist kein 8.3-Name' % ziel)
        roh = open(q, 'rb').read()
        if n.endswith(TEXT) or n == 'makefile':
            roh = text(ziel, roh)
        p = Z + '/' + ziel
        os.makedirs(os.path.dirname(p), exist_ok=True)
        open(p, 'wb').write(roh)
        if ziel == 'bin/mkfx':
            os.chmod(p, 0o755)
    # nur Gleiches einbinden, was auch da ist
    koepfe = {os.path.basename(z) for z in DATEIEN if z.endswith('.h')}
    for ziel in DATEIEN:
        if ziel.endswith(('.c', '.h')):
            for i in re.findall(r'^\s*#include "([^"]+)"', open(Z + '/' + ziel, encoding='cp437').read(), re.M):
                if i not in koepfe:
                    sys.exit('mksdk: %s braucht %s, das fehlt im Paket' % (ziel, i))
    if os.path.exists(OUT):
        os.unlink(OUT)
    with zipfile.ZipFile(OUT, 'w', zipfile.ZIP_DEFLATED) as z:
        for ziel in sorted(DATEIEN):
            z.write(Z + '/' + ziel, 'atsdk/' + ziel)
    print('  %s: %d Dateien, %d KB' % (os.path.basename(OUT), len(DATEIEN),
                                       (os.path.getsize(OUT) + 1023) // 1024))


main()
