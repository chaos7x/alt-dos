#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""syscheck.py ABBILD : nimmt SYS /A alle eigenen Dateien mit?

SYS laesst in \\DOS und \\DOS\\SYSTEM liegen, was nach Win16-Programmen
aussieht (Endungen fr_ext, NE-/PE-Kopf), ausser den Namen in own_ne
(apps/task_sys.c). Im frisch gebauten Abbild ist alles eigen: was SYS dort
fuer fremd haelt, fehlt in own_ne (28.12.2026: Hilfe der Oberflaeche und vier
DLLs fehlten auf dem Ziel)."""
import os, re, subprocess, sys, tempfile

src = open(os.path.join(os.path.dirname(__file__), '../apps/task_sys.c'),
           encoding='latin1').read()


def text(name):
    s = re.search(name + r'\[\] =(.*?);', src, re.S).group(1)
    return ''.join(re.findall(r'"([^"]*)"', s))


ext = text('fr_ext')
ext = {ext[i:i + 3] for i in range(0, len(ext), 3)}
own = set(text('own_ne').split('\\0'))
bad = []
env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
for d in ('DOS', 'DOS/SYSTEM'):
    with tempfile.TemporaryDirectory() as t:
        subprocess.run(['mcopy', '-n', '-i', sys.argv[1] + '@@32256',
                        '::' + d + '/*.*', t], env=env,
                       stderr=subprocess.DEVNULL)
        names = os.listdir(t)
        if not names:
            sys.exit('syscheck: %s ist leer' % d)
        for n in names:
            u = n.upper()
            if u in own:
                continue
            f = u[-3:] in ext and u[-4:-3] == '.'
            if not f and u.endswith('.EXE'):
                b = open(os.path.join(t, n), 'rb').read()
                p = int.from_bytes(b[60:64], 'little') if b[:2] == b'MZ' else 0
                f = p >= 64 and b[p:p + 2] in (b'NE', b'PE')
            if f:
                bad.append(d + '/' + u)
if bad:
    sys.exit('syscheck: SYS /A laesst eigene Dateien liegen, in own_ne '
             '(apps/task_sys.c) eintragen: ' + ' '.join(sorted(bad)))
