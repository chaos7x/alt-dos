#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""ext4 schreiben und reparieren auf dem Baurechner, mit dem Code des Kernels (ntfshost.c mit
-DHOST_EXT) und dem Pruefkern (chkhost); das letzte Wort hat jedes Mal e2fsck -fn.

  ext4test.py exthost chkhost [zahl]

Laufwerke: vier Spielarten von mke2fs und eins von unserem FORMAT. Auf jedem
  zufall   Auftraege gegen ein Modell (ntfsw.py), ohne und mit Stromausfall
  baum     zerstueckelte Dateien, bis der Baum der Extents mehrere Stufen hat
  strom    ausschalten beim Schreiben, dann CHKDSK /F, auch das zweimal abgebrochen"""
import os, random, shutil, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

host, chk = sys.argv[1:3]
zahl = int(sys.argv[3]) if len(sys.argv) > 3 else random.randrange(1 << 20)
T = tempfile.mkdtemp()
hier = os.path.dirname(os.path.abspath(__file__))
# die Uhr des Pruefkerns auf dem Baurechner steht fest: nicht darueber klagen
with open(T + '/e2fsck.conf', 'w') as f:
    f.write('[options]\n\tbroken_system_clock = 1\n')
os.environ['E2FSCK_CONFIG'] = T + '/e2fsck.conf'
ARTEN = {
    '1k': '-b 1024 -O 64bit,metadata_csum',
    '4k': '-b 4096 -O 64bit,metadata_csum,metadata_csum_seed',
    'alt': '-b 1024 -O ^64bit,^metadata_csum,uninit_bg,^flex_bg',
    'ohne': '-b 4096 -O ^has_journal,metadata_csum',
}


def lauf(*a, **k):
    return subprocess.run(a, capture_output=True, text=True, errors='replace', **k)


def e2fsck(img):
    r = lauf('e2fsck', '-fn', img)
    return r.stdout[-900:] if r.returncode else ''


def auftraege(img, z, stopp=0, s=1, puffer=200):
    return lauf(host, img, '-x', str(stopp), str(s), str(puffer), input='\n'.join(z) + '\n')


def zufall(name, s, *mehr):
    r = lauf('python3', hier + '/ntfsw.py', host, f'{T}/{name}.img', '-s', str(s), *mehr)
    return (r.stdout + r.stderr)[-1200:] if r.returncode else ''


def baum(name, s):
    R, z, N = random.Random(s), [], 3000
    bs = 4096 if name in ('4k', 'ohne') else 1024
    img = f'{T}/{name}-b{s}.img'
    shutil.copy(f'{T}/{name}.img', img)

    def w(f, at, n):
        z.append(f'W C:/{f}\t{at}\t{n}\t{R.randint(1, 9)}')
    for f in 'g1', 'g2':
        teile = list(range(0, N, 2))
        if f == 'g2':
            R.shuffle(teile)
        for i in teile:
            w(f, i * bs, bs)
    z += ['S', f'T C:/g1\t{N // 2 * bs + 7}']
    w('g1', N * bs, 5)
    for i in R.sample(range(1, N, 2), N // 3):
        w('g2', i * bs + R.randint(0, bs // 2), R.randint(1, 2 * bs))
    z += ['S', 'U', f'T C:/g2\t{R.randint(0, N) * bs}']
    w('g2', N * 2 * bs, 3)
    if s & 1:
        z += ['D C:/g1', 'D C:/g2']
    r = auftraege(img, z + ['S', 'U'])
    aus = [x for x in r.stdout.split('\n') if x and not x.startswith('E') and x.split()[-1] != '0']
    err = [x for x in r.stderr.split('\n') if x]
    aus = ' '.join(aus[:3] + err[-8:]) + e2fsck(img)
    os.remove(img)
    return aus


def strom(name, s):
    R, z, F = random.Random(s), [], []
    img = f'{T}/{name}-s{s}.img'
    shutil.copy(f'{T}/{name}.img', img)
    for k in range(120):
        w = R.random()
        if w < .5 or not F:
            f = f'n{R.randint(0, 40)}'
            if f not in F:
                F.append(f)
            z.append(f'W C:/{f}\t{R.choice([0, 0, R.randint(0, 90000)])}\t{R.randint(1, 60000)}\t3')
        elif w < .7:
            z.append(f'D C:/{F.pop(R.randrange(len(F)))}')
        elif w < .85:
            z.append(f'T C:/{R.choice(F)}\t{R.randint(0, 60000)}')
        else:
            z.append(f'M C:/ord{k}' if w < .9 else 'S')
    auftraege(img, z, R.randint(1, 8000), s + 1)
    for k in range(R.randint(0, 2)):
        lauf(chk, img, '/F', env=dict(os.environ, CHKSTOP=str(R.randint(1, 400))))
    r = lauf(chk, img, '/F')
    aus = e2fsck(img)
    if r.returncode not in (0, 1):
        aus += f'CHKDSK {r.returncode}: {r.stdout[-600:]}'
    os.remove(img)
    return aus


for n, opt in ARTEN.items():
    subprocess.run(['truncate', '-s', '96M', f'{T}/{n}.img'], check=True)
    subprocess.run(['mke2fs', '-q', '-t', 'ext4', *opt.split(), f'{T}/{n}.img'], check=True)
subprocess.run(['truncate', '-s', '96M', T + '/wir.img'], check=True)
if lauf(chk, T + '/wir.img', 'ext4', 'Probe').returncode or e2fsck(T + '/wir.img'):
    print('  FEHLER FORMAT')
bad = n = 0
with ThreadPoolExecutor(4) as p:
    f = []
    for a in [*ARTEN, 'wir']:
        for i in range(2):
            f.append((f'{a} zufall {zahl + i}', p.submit(zufall, a, zahl + i, '-n', '250')))
            f.append((f'{a} baum {zahl + i}', p.submit(baum, a, zahl + i)))
            if a != 'ohne':             # ohne Journal ist nach dem Ausschalten CHKDSK dran
                f.append((f'{a} zufall, Strom weg {zahl + i}',
                          p.submit(zufall, a, zahl + i, '-k', '6', '-n', '120', '-p', '64')))
        f += [(f'{a} strom {zahl + i}', p.submit(strom, a, zahl + i)) for i in range(8)]
    for was, x in f:
        n += 1
        if x.result():
            bad += 1
            print(f'  FEHLER {was}: {x.result()}')
shutil.rmtree(T)
print(f'TEST ext4 schreiben: {n} Laeufe, {bad} Fehler' + ('' if bad else ', OK'))
sys.exit(bad != 0)
