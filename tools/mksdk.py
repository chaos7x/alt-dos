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
  - Texte bekommen Zeilenenden CR LF und Codepage 437.
Die Objektdateien und Bibliotheken (286-Code) hat build.sh vorher nach
BAU/sdk gebaut; mkfx-Programme fuer DOS, Windows und Linux ebenso.

Aufruf: mksdk.py BAU AUSGABE.ZIP
"""
import os
import re
import shutil
import sys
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
            'fapi_abi fapi_err fapiver fx guiproto nbw nbwcli'.split()))
dazu('h', *('apps/%s.h' % n for n in 'fapi fapios2 util atgui nbapi'.split()))
dazu('lib', *(B + '/sdk/' + n for n in
              'crt0.obj stub.bin fapi.lib util.lib atgui.lib netbios.lib'.split()))
dazu('bin', B + '/sdk/mkfx.exe', B + '/sdk/mkfxnt.exe', B + '/sdk/mkfx')
dazu('src', *('apps/' + n for n in 'crt0.asm util.c atgui.c atguiint.h guiclip.c nbapi.c'.split()))
dazu('src', *('sdk/' + n for n in 'puts.c sig.c os2.c lmath.asm'.split()))
dazu('src', 'tools/stub.asm', 'tools/mkfx.c', B + '/guinat.h', 'sdk/paket/src/makefile')
DATEIEN['src/nbkern.h'] = 'include/nbapi.h'
dazu('ddk/h', *('include/%s.h' % n for n in 'drv net pdi ifsmod vdd usbddi comddi'.split()))
dazu('ddk/h', *('drivers/%s.h' % n for n in
                'drvlib drvinfo netlib gfxddi usblib cdaudio'.split()))
dazu('ddk/h', 'pdr/pdrlib.h', 'ifs/modutil.h')
dazu('ddk/lib', B + '/sdk/dcrt0.obj', B + '/sdk/dcrt0fx2.obj')
dazu('ddk/src', 'drivers/dcrt0.asm')
DATEIEN['sdk.mif'] = 'sdk/paket/sdk.mif'
DATEIEN['ddk/ddk.mif'] = 'sdk/paket/ddk.mif'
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


def text(ziel, roh):
    t = roh.decode('utf-8').replace('\r\n', '\n')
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
