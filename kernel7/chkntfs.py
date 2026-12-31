#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""CHKDSK fuer NTFS auf dem Baurechner, wie chkfstest.py: zufaellige Schaeden an der
Verwaltung, auch solche mit richtigen Pruefnummern.

  chkntfs.py chkhost fmthost ntfshost [N [S]]        N Schaeden, Startwert S
  chkntfs.py chkhost fmthost ntfshost -strom [N [S]] dazu faellt bei /F der Strom aus
  -halten: jedes Abbild mit einem Fehler nach /tmp/chkntfs-N.img

Ohne /F darf sich kein Byte aendern. Meldet /F Erfolg, dann muessen ein zweiter Lauf und
tools/ntfsck.py nichts mehr finden, und heil gebliebene Dateien muessen es noch sein."""
import os, random, shutil, struct, subprocess, sys, tempfile, collections
hier = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, hier + '/../tools')
import ntfsck

arg = [x for x in sys.argv[1:] if x[0] != '-']
chk, fmt, nt = arg[:3]
N = int(arg[3]) if len(arg) > 3 else 100
S = int(arg[4]) if len(arg) > 4 else 1
strom, halten = '-strom' in sys.argv, '-halten' in sys.argv
T = tempfile.mkdtemp()
R = random.Random(S)
schlecht = 0


def lauf(*a, inp=None, **k):
    return subprocess.run(a, capture_output=True, timeout=120, input=inp, env=dict(os.environ, **k))


def kern(img, *a, **k):
    r = lauf(chk, img, *a, **k)
    aus = (r.stdout + r.stderr).decode('cp437')
    if 'Sanitizer' in aus or 'runtime error' in aus or r.returncode not in (0, 1, 3, 99):
        raise RuntimeError(aus[-2500:])
    return r.returncode, aus


def sauber(img):
    try:
        return ntfsck.Vol(img).check()
    except (ntfsck.Bad, struct.error, IndexError, AttributeError, KeyError, UnicodeError) as x:
        return [repr(x)]


def inhalt(img):
    """Pfad -> (Groesse, Pruefsumme) laut Kernel"""
    d = {}
    for z in lauf(nt, img).stdout.decode(errors='replace').split('\n'):
        w = z.split(' ', 5)
        if w[0] == 'F':
            d[w[5]] = (w[1], w[2])
    return d


def vorlage(spc, mb):
    p = f'{T}/v{spc}'
    with open(p, 'wb') as f:
        f.truncate(mb << 20)
    r = lauf(fmt, p, '64', 'Probe', FMTSPC=str(spc))
    assert not r.returncode, r
    z = ['M Ordner', 'M Ordner/unten', 'M Ordner/unten/ganz unten', 'M viele']
    for i in range(260):
        z.append(f'W viele/Eine Datei mit langem Namen {i:03}.txt 0 {i * 13 % 900} {i}')
    for i in range(40):
        z.append(f'W Ordner/unten/d{i}.dat 0 {i * 700} {i}')
        z.append(f'W Ordner/unten/ganz unten/x{i}.dat 0 {i * 90} {i}')
    for i in range(150):                        # zerstueckelt: Liste mit weiteren Saetzen
        for n in 'ab':
            z.append(f'W stueck{n} {i * 4096} 4096 9')
        z.append('S')
    z.append('U ')
    aus = []
    for l in z:
        w = l.split(' ', 1)
        if w[0] == 'W':
            q, *zahl = l[2:].rsplit(' ', 3)
            aus.append('\t'.join(['W C:/' + q, *zahl]))
        else:
            aus.append(l if w[0] in 'SU' else 'M C:/' + w[1])
    r = lauf(nt, p, '-x', '0', '1', '400', inp='\n'.join(aus).encode())
    assert not r.returncode and not r.stderr, (r.stdout + r.stderr)[-900:]
    assert not [l for l in r.stdout.split(b'\n') if l[:1].isdigit() and not l.endswith(b' 0')], r.stdout
    e = sauber(p)
    assert not e, e[:5]
    rc, t = kern(p)
    assert rc == 0, t
    return p


class Platte:
    def __init__(self, p):
        self.v = ntfsck.Vol(p)
        self.b = bytearray(open(p, 'rb').read())
        v = self.v
        v.check()
        self.belegt = [n for n, r in v.recs.items() if r and r.flags & 1]
        self.bloecke = [l * v.cs + i for n, r in v.recs.items() if r and r.flags & 1 for a in r.attrs
                        if a.type == 0xA0 for _, l, k in a.runs for i in range(0, k * v.cs, v.isz)
                        if self.b[l * v.cs + i:l * v.cs + i + 4] == b'INDX']

    def lage(self, no):
        o = no * self.v.rs
        for a, l, n in self.v.pieces:
            if a * self.v.cs <= o < (a + n) * self.v.cs:
                return l * self.v.cs + o - a * self.v.cs

    def aendern(self, o, n, tu):
        """tu bekommt den Satz ohne Pruefnummern"""
        r = self.b[o:o + n]
        u, k = struct.unpack_from('<HH', r, 4)
        for i in range(1, k):
            r[i * 512 - 2:i * 512] = r[u + 2 * i:u + 2 * i + 2]
        tu(r)
        for i in range(1, k):
            r[u + 2 * i:u + 2 * i + 2] = r[i * 512 - 2:i * 512]
            r[i * 512 - 2:i * 512] = r[u:u + 2]
        self.b[o:o + n] = r

    def wuerfeln(self, r, bis):
        for _ in range(R.choice((1, 1, 2, 4))):
            i = R.randrange(16, max(17, min(bis, len(r))))   # die Laenge kann schon kaputt sein
            if R.random() < .5:
                r[i] ^= 1 << R.randrange(8)
            else:
                r[i] = R.choice((0, 1, 255, R.randrange(256)))

    def schaden(self, art):
        v, b = self.v, self.b
        no = R.choice([n for n in self.belegt if n >= 24] if R.random() < .85 else self.belegt)
        o = self.lage(no)
        used = struct.unpack_from('<I', b, o + 24)[0]
        if art == 'satz':
            self.aendern(o, v.rs, lambda r: self.wuerfeln(r, used))
        elif art == 'satz weg':
            i = R.randrange(v.rs // 512) * 512
            b[o + i:o + i + 512] = bytes(512)
        elif art == 'satz roh':
            b[o + R.randrange(v.rs)] ^= 1 << R.randrange(8)
        elif art == 'block':
            q = R.choice(self.bloecke)
            self.aendern(q, v.isz, lambda r: self.wuerfeln(r, 24 + struct.unpack_from('<I', r, 28)[0]))
        elif art == 'block weg':
            q = R.choice(self.bloecke) + R.randrange(v.isz // 512) * 512
            b[q:q + 512] = R.choice((bytes(512), R.randbytes(512)))
        elif art in ('bitmap', 'mftbitmap'):
            a = [a for a in v.recs[6 if art == 'bitmap' else 0].attrs if a.type == (0x80 if art == 'bitmap' else 0xB0)][0]
            for _ in range(R.choice((1, 3, 30))):
                b[a.runs[0][1] * v.cs + R.randrange(a.size)] = R.choice((0, 255, R.randrange(256)))
        elif art == 'boot':
            b[:512] = R.choice((bytes(512), R.randbytes(512)))
        elif art == 'anfang':
            i = R.randrange(4 * v.rs // 512) * 512 + R.choice((v.mft, v.mft, v.mirr)) * v.cs
            b[i:i + 512] = bytes(512)
        elif art == 'liste':
            l = [a for n in self.belegt for a in v.recs[n].attrs if a.type == 0x20 and a.nonres]
            if l:
                a = R.choice(l)
                self.wuerfeln_roh(a.runs[0][1] * v.cs, a.size)
        elif art == 'doppelt':
            # zwei Dateien mit denselben Clustern: die Stuecke der einen in die andere
            d = [(n, a) for n in self.belegt if n >= 24 for a in v.recs[n].attrs
                 if a.type == 0x80 and a.nonres and not a.low and len(a.runs) == 1]
            (x, ax), (y, ay) = R.sample(d, 2)
            q = self.finde(y, ay)
            n = min(ax.runs[0][2], ay.runs[0][2])
            neu = bytes((0x44,)) + struct.pack('<Ii', ay.runs[0][2], ax.runs[0][1])
            if ax.runs[0][1] + ay.runs[0][2] <= v.nclus:
                self.aendern(self.lage(y), v.rs, lambda r: self.ein(r, q, neu))
        elif art == 'kreis':
            # ein Verzeichnis liegt in seinem eigenen Unterverzeichnis
            def setze(r):
                for a in range(56, used - 8):
                    pass
            d = {self.name(n): n for n in self.belegt if v.recs[n].flags & 2}
            a, c = d['Ordner'], d['ganz unten']
            self.aendern(self.lage(a), v.rs, lambda r: self.eltern(r, c))

    def wuerfeln_roh(self, o, n):
        for _ in range(3):
            self.b[o + R.randrange(n)] = R.randrange(256)

    def attribute(self, r):
        o = struct.unpack_from('<H', r, 20)[0]
        while struct.unpack_from('<I', r, o)[0] != 0xFFFFFFFF:
            yield o, struct.unpack_from('<I', r, o)[0]
            o += struct.unpack_from('<I', r, o + 4)[0]

    def finde(self, no, a):
        return a.inst

    def ein(self, r, inst, neu):
        for o, t in self.attribute(r):
            if struct.unpack_from('<H', r, o + 14)[0] == inst:
                q = o + struct.unpack_from('<H', r, o + 32)[0]
                l = struct.unpack_from('<I', r, o + 4)[0]
                if q + 10 <= o + l:
                    r[q:q + 10] = neu + b'\0'

    def eltern(self, r, no):
        for o, t in self.attribute(r):
            if t == 0x30:
                q = o + struct.unpack_from('<H', r, o + 20)[0]
                struct.pack_into('<IHH', r, q, no, 0, self.v.recs[no].seq)

    def name(self, no):
        for a in self.v.recs[no].attrs:
            if a.type == 0x30:
                return a.val[66:].decode('utf-16le')


ARTEN = ['satz'] * 5 + ['satz weg', 'satz roh'] + ['block'] * 3 + ['block weg', 'bitmap', 'mftbitmap', 'boot',
         'anfang', 'liste', 'doppelt', 'doppelt', 'kreis']


def fehler(i, was, aus, img):
    global schlecht
    schlecht += 1
    print(f'FEHLER {i} {was}\n{aus[-1800:]}')
    if halten:
        shutil.copy(img, f'/tmp/chkntfs-{i}.img')
        shutil.copy(T + '/vor', f'/tmp/chkntfs-{i}.vor')


V = [vorlage(1, 9), vorlage(2, 11), vorlage(8, 24)]
OK = [inhalt(p) for p in V]
z = collections.Counter()
for i in range(S, S + N):
    R.seed(i)
    k = R.randrange(3)
    d = Platte(V[k])
    arten = [R.choice(ARTEN) for _ in range(R.choice((1, 1, 1, 2, 4)))]
    for a in arten:
        d.schaden(a)
    p = T + '/p'
    for q in p, T + '/vor':
        open(q, 'wb').write(d.b)
    was = f'({" + ".join(arten)}, Cluster {1 << k if k < 2 else 8})'
    try:
        vorher = sauber(p)
        rc, aus = kern(p)
        if open(p, 'rb').read() != bytes(d.b):
            fehler(i, was + ' ohne /F geschrieben', aus, p)
            continue
        if rc not in (0, 3) or (rc == 0 and vorher and not all('im Verzeichnis' in x and 'Groesse' in x for x in vorher)):
            fehler(i, was + f' nicht gefunden, {rc}', '\n'.join(vorher[:9]) + '\n' + aus, p)
            continue
        if strom:
            for _ in range(3):
                kern(p, '/F', CHKSTOP=str(R.randrange(1, 400)))
        rc, aus = kern(p, '/F')
        if rc == 3:
            z['aufgegeben'] += 1
            print(i, was, 'aufgegeben:', ' | '.join(aus.strip().split('\n'))[:300])
            continue
        r2, a2 = kern(p)
        e = sauber(p)
        if r2 or e or rc not in (0, 1):
            fehler(i, was + f' danach nicht sauber: {rc} {r2}', '\n'.join(e[:12]) + '\n--- /F\n' + aus + '\n--- danach\n' + a2, p)
            continue
        if os.environ.get('CHKNTFS_KEEP'):      # Reparierte fuer die Gegenprobe mit Windows
            shutil.copy(p, f'{os.environ["CHKNTFS_KEEP"]}/{i}.img')
        neu = inhalt(p)
        weg = sum(1 for q, x in OK[k].items() if neu.get(q) != x)
        z['Dateien anders'] += weg
        if weg > 3 and 'kreis' not in arten:
            print(i, was, weg, 'Dateien weg oder anders:', aus.split('\n')[:3])
        z['gut'] += 1
    except RuntimeError as x:
        fehler(i, was, str(x), p)
shutil.rmtree(T)
print(dict(z), schlecht, 'Fehler')
sys.exit(bool(schlecht))
