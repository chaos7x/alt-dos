#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""keepcheck.py : kennt apps/keepcfg.h die heutigen Fassungen?

SETUP und SYS ersetzen Dateien, die der Nutzer aendern darf, nur, wenn sie
unveraendert von uns sind (CRC-32 jeder ausgelieferten Fassung). Fehlt dort
die heutige, hielte die naechste Version sie fuer geaendert."""
import os, re, sys, zlib

top = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
SRC = {'FIREWALL.INI': 'FIREWALL.INI', 'HOSTS': 'HOSTS',
       'MDOS\\CONFIG.SYS': 'atdoscm/CONFIG.SYS',
       'MDOS\\CONFIG.WIN': 'atdoscm/CONFIG.WIN',
       'MDOS\\DOSBOX.INI': 'freedos/DOSBOX.INI', 'LINUX.MAC': 'LINUX.MAC'}
h = open(os.path.join(top, 'apps/keepcfg.h'), encoding='latin1').read()
tab = h[h.index('keep_crc[]'):h.index('};')]
sec = re.findall(r'/\* (\S+) \*/(.*?), 0\b', tab, re.S)
nam = re.findall(r'\{ "(?:DOS\\\\)(?:SYSTEM\\\\)?(\S+)", [01] \}', h)
nam = [n.replace('\\\\', '\\') for n in nam]
if [s[0] for s in sec] != nam or set(nam) != set(SRC):
    sys.exit('keepcheck: keep_crc, keep_nam und SRC passen nicht zusammen')
for name, body in sec:
    c = zlib.crc32(open(os.path.join(top, SRC[name]), 'rb').read())
    if c not in [int(x, 16) for x in re.findall(r'0x([0-9A-F]{8})UL', body)]:
        sys.exit('keepcheck: %s geaendert, in apps/keepcfg.h bei %s ergaenzen: '
                 '0x%08XUL' % (SRC[name], name, c))
