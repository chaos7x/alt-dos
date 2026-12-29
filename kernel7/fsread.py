#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Prueft das Lesen: XCOPY holt alles von einem Laufwerk auf ein FAT-Laufwerk,
verglichen wird mit dem Original. Das Abbild kommt von fremden Werkzeugen
(mke2fs, e2fsck, mkfs.exfat, ntfs-3g); die exFAT-Dateien setzt exfat() selbst hinein,
fsck.exfat prueft sie.

  fsread.py bauverzeichnis ext4|ext4gross|exfat|ext3log|ntfs|ntfs512 [qemu-Schalter]
  ext4gross: 4-KB-Bloecke, 64 Bit; ext3log: Journal mit einer
  Aenderung, die noch nicht an ihrer Stelle steht; ntfs: siehe ntfstest.py"""
import os, random, re, struct, subprocess, sys
from qemutty import Maschine, anschluss

bau, art = sys.argv[1:3]
rest = sys.argv[3:]
v = Maschine()
T = v.T
START, N = 2048, 48 << 11
P, D = T + '/p.img', T + '/d.img'
rnd = random.Random(7)


def lauf(*a, ok=(0,), **k):
    r = subprocess.run(a, capture_output=True, text=True, **k)
    if r.returncode not in ok:
        sys.exit(f'{a}: {r.stdout}{r.stderr}')
    return r.stdout


def daten(n):
    return rnd.randbytes(n)


# Pfad -> Inhalt; None = Verzeichnis
soll = {'leer.txt': b'', 'kurz.txt': b'kurz\r\n', 'Größe und Maß.dat': daten(70001),
        'gross.bin': daten(5 << 20), 'Ordner': None, 'Ordner/viele': None,
        'Ordner/tief': None, 'Ordner/tief/x.y.z': daten(513)}
for i in range(300):
    soll[f'Ordner/viele/Datei Nummer {i} mit langem Namen.txt'] = b'%d\r\n' % i * (i % 7)
loch = bytearray(6 << 20)               # jeder zweite 4-KB-Block fehlt
for i in range(0, len(loch), 16384):
    loch[i:i + 4096] = daten(4096)
soll['loecher.bin'] = bytes(loch) + b'Ende'


def ext():
    baum = T + '/baum'
    os.mkdir(baum)
    for p, b in soll.items():
        q = f'{baum}/{p}'
        if b is None:
            os.mkdir(q)
            continue
        with open(q, 'wb') as f:
            for i in range(0, len(b), 4096):
                if any(b[i:i + 4096]):
                    f.seek(i)
                    f.write(b[i:i + 4096])
            f.truncate(len(b))
    for ziel, p in (('kurz.txt', 'link.txt'), ('Ordner/tief/../viele', 'linkdir'),
                    ('/Ordner/tief', 'Ordner/oben'), ('gibt es nicht', 'tot.txt')):
        os.symlink(ziel, f'{baum}/{p}')
    os.link(baum + '/kurz.txt', baum + '/Ordner/zweiter.txt')
    typ = 'ext3' if art == 'ext3log' else 'ext4'
    opt = ['-b', '4096', '-O', '64bit', '-I', '256'] if art == 'ext4gross' else ['-b', '1024']
    lauf('mke2fs', '-q', '-t', typ, *opt, '-L', 'Prüfung', '-d', baum, P, f'{N // 2}k')
    lauf('e2fsck', '-fyD', P, ok=(0, 1))        # -D: Verzeichnisse mit Index
    soll['link.txt'] = soll['Ordner/zweiter.txt'] = soll['kurz.txt']
    for q in 'linkdir', 'Ordner/oben':
        von = 'Ordner/viele' if q == 'linkdir' else 'Ordner/tief'
        for p in list(soll):
            if p.startswith(von) and not p.startswith(q):
                soll[q + p[len(von):]] = soll[p]
    if art == 'ext3log':                # Bloecke im Journal, an ihrer Stelle Unsinn
        os.remove(baum + '/kurz.txt')
        open(P + '.ino', 'wb').write(b'')
        bn = int(re.search(r'\d+', lauf('debugfs', '-R', 'bmap / 0', P))[0])
        d = bytearray(open(P, 'rb').read())
        a, b = d[bn * 1024:bn * 1024 + 1024], T + '/blk'
        open(b, 'wb').write(a)
        lauf('debugfs', '-w', '-f', '/dev/stdin', P,
             input=f'journal_open\njournal_write -b {bn} {b}\njournal_close\n')
        with open(P, 'r+b') as f:
            f.seek(bn * 1024 + 24)
            f.write(b'\xee' * 900)
        if 'needs_recovery' not in lauf('dumpe2fs', '-h', P):
            sys.exit('Journal ist leer')


def exfat():
    with open(P, 'wb') as f:
        f.truncate(N * 512)
    lauf('mkfs.exfat', '-c', '4K', '-L', 'Prüfung', P)
    d = bytearray(open(P, 'rb').read())
    fat, _, heap, ncl, root = struct.unpack_from('<5I', d, 80)
    at = lambda c: heap * 512 + (c - 2) * 4096
    e = [d[at(root) + i:at(root) + i + 32] for i in range(0, 4096, 32)]
    bm = at(struct.unpack_from('<I', next(x for x in e if x[0] == 0x81), 20)[0])
    kette = lambda c: struct.unpack_from('<I', d, fat * 512 + c * 4)[0]
    frei = [c for c in range(2, ncl + 2) if not d[bm + (c - 2) // 8] >> (c - 2) % 8 & 1]
    # die Bitmap fuellt sich hier von vorn; belegte Cluster aus `lage`
    def nimm(n, zerstreut):
        i = 0
        while not zerstreut and n and frei[i + n - 1] != frei[i] + n - 1:
            i += 1
        c = [frei.pop(i) for _ in range(n)]
        if zerstreut and n > 1:         # mit Luecken und rueckwaerts
            weg = [frei.pop(0) for _ in range(n)]
            c = sorted(c + weg, reverse=True)
            frei[:0] = sorted(c[1::2])
            c = c[::2]
            for a, b in zip(c, c[1:] + [0xFFFFFFFF]):
                struct.pack_into('<I', d, fat * 512 + a * 4, b)
        for x in c:
            d[bm + (x - 2) // 8] |= 1 << (x - 2) % 8
        return c

    def lege(b, zerstreut):
        c = nimm((len(b) + 4095) // 4096, zerstreut)
        for i, x in enumerate(c):
            t = b[i * 4096:i * 4096 + 4096]
            d[at(x):at(x) + len(t)] = t
        return c

    def satz(name, attr, first, size, valid, nofat):
        u = name.encode('utf-16le')
        n = len(u) // 2
        h = 0
        for x in name.upper().replace('SS', 'ß' if 'ß' in name else 'SS').encode('utf-16le'):
            h = ((h << 15 | h >> 1) + x) & 0xFFFF
        s = bytearray(struct.pack('<BBHHHIII', 0x85, 1 + (n + 14) // 15, 0, attr, 0,
                                  *[(2026 - 1980) << 25 | 12 << 21 | 29 << 16 | 12 << 11] * 3))
        s += bytes(32 - len(s))
        s += struct.pack('<BBBBHHQIIQ', 0xC0, 1 | nofat << 1, 0, n, h, 0, valid, 0, first, size)
        for i in range(0, n, 15):
            s += b'\xc1\0' + u[i * 2:i * 2 + 30].ljust(30, b'\0')
        c = 0
        for i, x in enumerate(s):
            if i not in (2, 3):
                c = ((c << 15 | c >> 1) + x) & 0xFFFF
        struct.pack_into('<H', s, 2, c)
        return s

    soll['nur halb.bin'] = daten(9000) + bytes(30000)

    def ordner(pfad):
        s = b''
        for i, (p, b) in enumerate(list(soll.items())):
            if os.path.dirname(p) != pfad:
                continue
            z = i % 2
            if b is None:
                b, attr = ordner(p), 16
                b += bytes(-len(b) % 4096)
            else:
                attr = 32
            size = len(b)
            valid = 9000 if 'halb' in p else size
            if 'halb' in p:             # dahinter steht Unsinn auf der Platte
                b = b[:9000] + daten(size - 9000)
            c = lege(b, z)
            s += satz(os.path.basename(p), attr, c[0] if c else 0, size, valid,
                      0 if not c or (z and len(c) > 1) else 1)
            if c and len(c) == 1:
                struct.pack_into('<I', d, fat * 512 + c[0] * 4, 0xFFFFFFFF)
        return s
    n = next(i for i, x in enumerate(e) if not x[0])
    s = ordner('')
    assert n * 32 + len(s) <= 4096
    d[at(root) + n * 32:at(root) + n * 32 + len(s)] = s
    open(P, 'wb').write(d)
    r = subprocess.run(['fsck.exfat', '-n', P], capture_output=True, text=True)
    if r.returncode or 'clean' not in r.stdout:
        sys.exit('fsck.exfat: ' + r.stdout[-1500:] + r.stderr[-1500:])


def ntfs():
    import ntfstest
    soll.clear()
    for q, b in ntfstest.baue(P, T + '/m', N >> 11, ['-c', '512' if art == 'ntfs512' else '4096'],
                              300, mft=200).items():
        # was CMD beim Namen nennen kann
        if b is not False and 'versteckt' not in q and len(q) < 200 \
                and q.encode('cp437', 'ignore').decode('cp437') == q:
            soll[q] = b


{'exfat': exfat, 'ntfs': ntfs, 'ntfs512': ntfs}.get(art, ext)()
m = bytearray(512)
struct.pack_into('<B3sB3sII', m, 446, 0, b'\xfe\xff\xff', 7 if art[0] == 'n' or art == 'exfat' else 0x83,
                 b'\xfe\xff\xff', START, N)
m[510:] = b'\x55\xaa'
with open(D, 'wb') as f:
    f.write(m)
    f.seek(START * 512)
    f.write(open(P, 'rb').read())
Z = T + '/z.img'
with open(Z, 'wb') as f:
    f.truncate(64 << 20)
struct.pack_into('<B3sB3sII', m, 446, 0, b'\xfe\xff\xff', 6, b'\xfe\xff\xff', 2048, (62 << 11))
with open(Z, 'r+b') as f:
    f.write(m)
lauf('mkfs.fat', '-F', '16', '--offset', '2048', Z, str(62 << 10))
ort = anschluss(rest)
a = []
for i, f in enumerate((bau + '/atdos7-hd.img', D, Z)):
    dr, dev = ort(i)
    a += ['-drive', f'file={f},{dr},format=raw' + (',snapshot=on' if not i else ''), *dev]
v.start(*a, *rest)
Q = r'\n?C:\\>$'
v.cmd('vol d:', r'(?i)pr\w?fung(.*\n)*' + Q if art != 'exfat' else r'(.*\n)*' + Q)
v.cmd('echo x> d:\\neu.txt', r'(.*\n)*' + Q)
if art == 'ext3log':                    # in ein Verzeichnis mit Index, bis Bloecke voll sind
    v.cmd('for %a in (a b c d e f g h i j k l m n o p) do for %b in (1 2 3 4) do '
          'echo %a> "d:\\ordner\\viele\\%a%b eine neue Datei mit langem Namen"', r'(.*\n)*' + Q, 40)
v.cmd('xcopy d:\\ e:\\kopie\\ /s /e', r'\d+ Datei.*(.*\n)*' + Q, 60)
v.cmd('dir d:\\', r'(.*\n)*' + Q)
if os.environ.get('ZEIGEN'):
    print(v.text()[-3500:])
v.cmd('shutdown', r'\(J/N\)')
v.keys('j')
v.aus([Z], 'SHUTDOWN')
env = dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C.UTF-8')
os.mkdir(T + '/ist')
lauf('mcopy', '-sn', '-i', Z + '@@1M', '::kopie/*', T + '/ist', env=env)
gut = 0
ist = {os.path.relpath(os.path.join(w, x), T + '/ist') for w, ds, fs in os.walk(T + '/ist') for x in ds + fs}
for p, b in soll.items():
    q = f'{T}/ist/{p}'
    if not os.path.exists(q):
        v.fehler(f'{p} fehlt')
    elif b is not None and open(q, 'rb').read() != b:
        v.fehler(f'{p} ist anders')
    else:
        gut += 1
print(f'  {gut} von {len(soll)} gut, zu viel: {sorted(ist - set(soll))[:5]}')
if art == 'ext3log' or art.startswith('ext4'):
    with open(D, 'rb') as f, open(P, 'wb') as g:
        f.seek(START * 512)
        g.write(f.read(N * 512))
    r = subprocess.run(['e2fsck', '-fn', P], capture_output=True, text=True)
    if r.returncode:
        v.fehler('e2fsck: ' + r.stdout[:800])
sys.exit(v.ende('lesen ' + art))
