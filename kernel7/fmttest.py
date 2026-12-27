#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Prueft fmt/mkfat.c auf dem Baurechner:

  fmttest.py fmthost chkhost

legt FAT in vielen Groessen an, auch genau an den Grenzen zwischen FAT12, FAT16
und FAT32, und laesst fsck.fat, mtools und den eigenen Pruefkern urteilen."""
import os, random, re, subprocess, sys, tempfile

fmt, chk = sys.argv[1:3]
T = tempfile.mkdtemp()
P = T + '/p'
env = dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C')
bad = n = 0


def run(*a, **k):
    return subprocess.run(a, capture_output=True, env=dict(env, **k), timeout=100)


def fehler(*was):
    global bad
    bad += 1
    print('  FEHLER', *was)


def lege(sekt, bits, label='', muster=True, **k):
    with open(P, 'wb') as f:
        if muster:                      # alter Inhalt darf nicht durchscheinen
            f.write(random.randbytes(min(sekt * 512, 3 << 20)))
        f.truncate(sekt * 512)
    r = run(fmt, P, str(bits), *([label] if label else []), **k)
    if r.stderr or r.returncode not in (0, 1, 99):
        fehler(sekt, bits, r)
    return r.returncode, r.stdout.decode('cp437').split(None, 4)


def pruefe(sekt, bits, label='', **k):
    global n
    n += 1
    rc, a = lege(sekt, bits, label, **k)
    was = f'{sekt} Sektoren, FAT{bits}:'
    if rc:
        return fehler(was, a)
    r = run('fsck.fat', '-n', '-v', P)
    t = r.stdout.decode()
    if r.returncode:
        fehler(was, t)
    m = re.search(r'(\d+) bytes per cluster', t)
    if f'FAT{a[0]}' not in open(P, 'rb').read(90).decode('latin-1') or \
            not m or int(m.group(1)) != int(a[1]) * 512 or f'/{a[2]} clusters' not in t:
        fehler(was, a, t)
    if sekt < 3 << 20:
        r = run(chk, P)
        if r.returncode:
            fehler(was, r.stdout.decode('cp437'))
        if label and label not in run('mlabel', '-s', '-i', P, '::').stdout.decode():
            fehler(was, 'Bezeichnung fehlt')
        if sekt > 100:
            open(T + '/x', 'wb').write(b'x' * 5000)
            if run('mcopy', '-i', P, T + '/x', '::').returncode or \
                    run('fsck.fat', '-n', P).returncode:
                fehler(was, 'Datei anlegen')
    return a


def grenze(bits, gross, lo, hi):
    """kleinste Groesse, die geht (gross = 0), bzw. groesste"""
    while hi - lo > 1:
        m = (lo + hi) // 2
        rc = lege(m, bits, muster=False)[0]
        if bool(rc) == bool(gross):
            hi = m
        else:
            lo = m
    return lo if gross else hi


random.seed(7)
for s in (200, 1000, 2880, 8000, 32000):
    pruefe(s, 12, 'KLEIN')
for s, m in (720, 0xFD), (1440, 0xF9), (2400, 0xF9), (2880, 0xF0), (5760, 0xF0):
    pruefe(s, 0, 'DISKETTE', FMTFLOPPY='1')
    b = open(P, 'rb').read(515)
    if b[21] != m or b[512] != m or b[36]:
        fehler('Diskette', s, b[:40])
if lege(2880, 16, FMTFLOPPY='1')[0] != 1:
    fehler('FAT16 auf Diskette')
for s in (8500, 20000, 65535, 65536, 131000, 262144, 262145, 1000000, 4194304):
    pruefe(s, 16, 'SECHZEHN')
for s in (70000, 140000, 532479, 532480, 4194304, 17000000):
    pruefe(s, 32, 'ZWEIUNDDREI')
for lo, hi, b, g in ((1000, 20000, 16, 0), (20000, 100000, 32, 0), (3000000, 5000000, 16, 1),
                     (20000, 600000, 12, 1)):
    s = grenze(b, g, lo, hi)
    print(f'  FAT{b} {"bis" if g else "ab"} {s} Sektoren')
    for d in range(12):
        pruefe(s - d if g else s + d, b)
for _ in range(40):
    s = int(10 ** random.uniform(2.3, 6.3))
    a = pruefe(s, 0, 'AUTO')
    if a and int(a[0]) != (12 if int(a[2]) < 4085 else 16):
        fehler(s, a)
if (a := pruefe(5000000, 0)) and a[0] != '32':
    fehler('ueber 2 GB nicht FAT32', a)

# defekte Sektoren: gesperrt, der Rest stimmt
for s, b in (8000, 12), (80000, 16), (140000, 32):
    e = sorted(random.sample(range(3000, s - 100), 9))
    e += [e[0] + 1, s - 40]
    a = pruefe(s, b, FMTBAD=' '.join(map(str, e)))
    if a:
        t = run('fsck.fat', '-n', '-v', P).stdout.decode()
        frei = run('mdir', '-i', P, '::').stdout.decode()
        if not 5 <= int(a[3]) <= len(e):
            fehler('defekte Cluster', a)
        r = run(chk, P).stdout.decode('cp437')
        m = re.search(r'([\d.]+) Byte in fehlerhaften', r)
        if not m or int(m.group(1).replace('.', '')) != int(a[3]) * int(a[1]) * 512:
            fehler('CHKDSK zaehlt anders', a, r)
lege(140000, 32)
b = open(P, 'rb').read(64)
s = int.from_bytes(b[14:16], 'little') + 2 * int.from_bytes(b[36:40], 'little')
if lege(140000, 32, FMTBAD=str(s))[0] != 1:
    fehler('FAT32 mit defektem Stammverzeichnis')

# abgebrochen: nie ein halbes Laufwerk, das wie ein ganzes aussieht
run(fmt, P, '16')
for k in range(1, 30):
    lege(80000, 16)
    run(fmt, P, '32', FMTSTOP=str(k))
    b = open(P, 'rb').read(512)
    if b[510:] == b'\x55\xaa' and run('fsck.fat', '-n', P).returncode:
        fehler('Abbruch nach', k)

os.remove(P)
print(f'TEST FMT: {n} Laufwerke, {bad} Fehler, ' + ('FEHLER' if bad else 'OK'))
sys.exit(bad != 0)
