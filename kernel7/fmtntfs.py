#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""FORMAT /FS:NTFS (fmt/mkntfs.c) auf dem Baurechner: verschiedene Groessen und Cluster auf
Platten voller Reste, defekte Sektoren, Abbruch mittendrin.

  fmtntfs.py fmthost chkhost ntfshost

Geprueft mit CHKDSK (chk/ntfs.c), tools/ntfsck.py und, wenn da, ntfsresize; danach schreibt
der Kernelcode Dateien darauf."""
import os, random, shutil, subprocess, sys, tempfile
hier = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, hier + '/../tools')
import ntfsck
fmt, chk, nt = sys.argv[1:4]
T = tempfile.mkdtemp()
P = T + '/p'
R = random.Random(1)
schlecht = 0


def lauf(*a, inp=None, **k):
    return subprocess.run(a, capture_output=True, input=inp, timeout=200, env=dict(os.environ, **k))


def leer(mb):
    with open(P, 'wb') as f:
        for _ in range(min(mb, 24)):
            f.write(R.randbytes(1 << 20))
        f.truncate((mb << 20) - 512 * R.randrange(8))
        for o in (mb << 19, (mb << 20) - (1 << 20)):    # Mitte und Ende: dort liegen Kopien
            f.seek(o)
            f.write(R.randbytes(1 << 19))


def pruefe(was, mb, defekt=0):
    global schlecht
    r = lauf(chk, P)
    aus = r.stdout.decode('cp437')
    e = ntfsck.Vol(P).check() if mb < 300 else []
    if shutil.which('ntfsresize') and not defekt:
        q = lauf('ntfsresize', '-i', '-f', '-P', P)
        t = (q.stdout + q.stderr).decode(errors='replace')
        if 'inconsisten' in t or 'orrupt' in t:
            e.append(t[-300:])
    if r.returncode or 'Keine Fehler' not in aus or r.stderr or e:
        schlecht += 1
        print('FEHLER', was, r.returncode, aus[-400:], r.stderr.decode()[-900:], e[:5])


for mb, spc in (3, 0), (4, 0), (17, 0), (60, 1), (60, 2), (120, 8), (250, 0), (600, 0), (2100, 0):
    leer(mb)
    r = lauf(fmt, P, '64', 'Probe', FMTSPC=str(spc))
    if r.returncode:
        schlecht += 1
        print('FEHLER', mb, r)
        continue
    pruefe(f'{mb} MB, {spc}', mb)
    z = ['M C:/Ordner'] + [f'W C:/Ordner/Datei Nummer {i}.txt\t0\t{i * 37}\t{i}' for i in range(30 if mb < 9 else 300)]
    r = lauf(nt, P, '-x', '0', '1', '400', inp='\n'.join(z + ['S', 'U ']).encode() + b'\n')
    if r.stderr or any(l[:1].isdigit() and not l.endswith(b' 0') for l in r.stdout.split(b'\n')):
        schlecht += 1
        print('FEHLER', mb, 'schreiben', (r.stdout + r.stderr)[-500:])
    pruefe(f'{mb} MB, {spc}, beschrieben', mb)

for n in range(12):                             # defekte Sektoren
    mb = R.choice((20, 60))
    leer(mb)
    bad = [R.randrange(40, (mb << 11) - 40) for _ in range(R.choice((1, 3, 12)))]
    if n < 4:
        bad.append((mb << 11) - R.randrange(9, 12) >> 1)        # wo sonst die Kopien liegen
    r = lauf(fmt, P, '64', 'Defekt', FMTBAD=' '.join(map(str, bad)))
    if r.returncode:
        print(mb, bad, 'abgelehnt:', r.stdout.decode('cp437').strip()[-100:])
        continue
    pruefe(f'defekt {bad}', mb, 1)
    v = ntfsck.Vol(P)
    v.check()
    lcn = [(a, a + n) for x in v.recs[8].attrs if x.type == 0x80 and x.nonres for _, a, n in x.runs if a is not None]
    if any(not any(a <= s * 512 // v.cs < b for a, b in lcn) for s in bad):
        schlecht += 1
        print('FEHLER: defekter Sektor fehlt in $BadClus', bad, lcn[:20])

for stop in 1, 2, 5, 9, 20, 40:                  # abgebrochen: kein halbes NTFS
    leer(17)
    lauf(fmt, P, '64', 'Halb', FMTSTOP=str(stop))
    if open(P, 'rb').read(8)[3:] == b'NTFS '[:5]:
        r = lauf(chk, P)
        if r.returncode or b'Keine Fehler' not in r.stdout:
            schlecht += 1
            print('FEHLER: Abbruch nach', stop, r.stdout.decode('cp437')[:300])
shutil.rmtree(T)
print(schlecht, 'Fehler')
sys.exit(bool(schlecht))
