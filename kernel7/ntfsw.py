#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""NTFS und ext schreiben auf dem Baurechner: zufaellige Auftraege an ntfshost (der Code des
Kernels), daneben ein Modell. Danach muessen Inhalt und Aufbau (tools/ntfsck.py,
ntfsresize) stimmen.

  ntfsw.py ntfshost ABBILD [-n auftraege] [-s zahl] [-p seiten] [-k abstuerze] [-m]

ntfshost mit -DHOST_EXT und ABBILD mit ext2/3/4: der Aufbau wird dann mit e2fsck geprueft;
mit -DHOST_HPFS und HPFS mit tools/hpfsck.py.

ABBILD bleibt, wie es ist (auch was schon darauf ist, muss bleiben). -k: so oft faellt
unterwegs der Strom aus; danach muss alles da sein, was vor dem letzten Sichern stand, und
der Aufbau stimmen. -m: zum Schluss mit ntfs-3g einhaengen und dort noch einmal lesen."""
import sys, os, random, subprocess, zlib, shutil, argparse, tempfile
import numpy as np

p = argparse.ArgumentParser()
p.add_argument('host')
p.add_argument('abbild')
p.add_argument('-n', type=int, default=400)
p.add_argument('-s', type=int, default=1)
p.add_argument('-p', type=int, default=256)
p.add_argument('-k', type=int, default=0)
p.add_argument('-m', action='store_true')
p.add_argument('-gross', type=int, default=300000)
p.add_argument('-tief', type=int, default=8)
p.add_argument('-halten', action='store_true')
a = p.parse_args()
TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools')
sys.path.insert(0, TOOLS)
import ntfsck

# Windows fuehrt Groessen im Verzeichnis nicht immer nach
with open(a.abbild, 'rb') as h:
    EXT = h.read(1082)[1080:] == b'\x53\xef'
with open(a.abbild, 'rb') as h:
    HPFS = h.read(16 * 512 + 4)[-4:] == b'\x49\xe8\x95\xf9'
VORHER = set() if EXT or HPFS else set(ntfsck.Vol(a.abbild).check())
R = random.Random(a.s)
IDX = np.arange(1 << 25, dtype=np.uint32) * np.uint32(0x9E3779B1)


def muster(at, n, seed):
    return ((IDX[at:at + n] + np.uint32(seed * 0x85EBCA6B & 0xFFFFFFFF)) >> np.uint32(24)).astype(np.uint8)


def liste(img):
    o = subprocess.run([a.host, img], capture_output=True)
    if o.returncode or o.stderr:
        sys.exit('LESEN: ' + o.stderr.decode()[-3000:])
    d, f, v, bad = {}, {}, '', []
    for z in o.stdout.decode(errors='replace').split('\n'):
        w = z.split(' ')
        if w[0] == 'D':
            d[z.split(' ', 3)[3]] = (int(w[1], 16), int(w[2]))
        elif w[0] == 'F':
            f[z.split(' ', 5)[5]] = (int(w[1]), int(w[2], 16), int(w[3]), int(w[4], 16))
        elif w[0] == 'V':
            v = z
        elif w[0] not in ('E', ''):
            bad.append(z)
    return d, f, v, bad


def pruefe(img, dirty=False):
    if EXT:
        r = subprocess.run(['e2fsck', '-fn', img], capture_output=True, text=True)
        if r.returncode:
            print(r.returncode, r.stdout[-3000:], r.stderr[-600:])
        return not r.returncode
    if HPFS:
        r = subprocess.run(['python3', TOOLS + '/hpfsck.py', img], capture_output=True, text=True)
        if r.returncode:
            print(r.stdout[-2000:], r.stderr[-600:])
        return not r.returncode
    v = ntfsck.Vol(img)
    e = [x for x in v.check(dirty) if x not in VORHER]
    if e:
        print('\n'.join(e[:20]))
        return False
    r = subprocess.run(['ntfsresize', '-i', '-f', '-P', img], capture_output=True, text=True)
    if r.returncode and not any(w in r.stdout + r.stderr for w in ('minimum', 'Volume is full')) and 'ERROR(28)' not in r.stderr:
        print(r.stdout[-600:], r.stderr[-600:])
        return False
    return True


ZEICHEN = 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-äöüßÄÖÜéñЖжΩ中'
if HPFS:                                # Codepage 850 bzw. 437
    ZEICHEN = ZEICHEN[:-4]


def name():
    x = R.random()
    n = R.randint(1, 8) if x < .4 else R.randint(9, 40) if x < .85 else R.randint(41, 120)
    s = ''.join(R.choice(ZEICHEN) for _ in range(n))
    if R.random() < .5:
        s += '.' + ''.join(R.choice(ZEICHEN[:52]) for _ in range(R.randint(1, 3)))
    return s


class Lauf:
    def __init__(self, img, nach=0):
        self.img = img
        self.p = subprocess.Popen([a.host, img, '-x', str(nach), str(R.randint(1, 1 << 30)), str(a.p)],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.log = open(img + '.log', 'w')
        self.weg = False

    def __call__(self, z):
        self.log.write(z + '\n')
        try:
            self.p.stdin.write((z + '\n').encode())
            self.p.stdin.flush()
        except BrokenPipeError:
            pass
        while True:
            l = self.p.stdout.readline().decode(errors='replace')
            if not l or l.startswith('AUS'):
                self.weg = True
                return None
            if l[0].isdigit():
                r = int(l.split()[1])
                self.log.write('  %d\n' % r)
                return r
            print(l.rstrip())
            if 'verloren' in l:
                raise SystemExit('gescheitert bei: ' + z)

    def ende(self):
        o, e = self.p.communicate()
        self.log.close()
        if e or self.p.returncode not in (0, 3):
            sys.exit('ENDE %d %s' % (self.p.returncode, e.decode()[-4000:]))
        return o.decode()


def grossklein(s):
    return s.upper()


def runde(img, nach):
    """ein Lauf; Ergebnis: Lauf, Modell, zuletzt gesichertes Modell, seitdem Geaendertes"""
    d0, f0, v, bad = liste(img)
    schlecht = {b.split(' ', 2)[2] for b in bad}
    dirs = {''} | set(d0)
    fremd = {k: (v[0], v[1], v[3]) for k, v in f0.items()}  # nur Pruefsumme bekannt
    fest = {k for k in list(f0) + list(d0) if f0.get(k, d0.get(k))[-1 if k in f0 else 0] & 5} | schlecht
    # weitere Namen und Verknuepfungen (ntfstest.py): nur loeschen und umbenennen
    fest |= {k for k in list(f0) + list(d0) if k.startswith(('Junction', 'Ordner/tief')) or k in ('kurz.txt', 'link.txt', 'Ordner/hoch.txt', 'Ordner/kette.txt')}
    doppelt = {k for k in f0 if f0[k][0] and sum(x[1] == f0[k][1] for x in f0.values()) > 1}
    doppelt |= {k for k in f0 if k.endswith('.txt') and k.startswith('Ordner/') and k.count('/') == 1}
    files = {}
    oben = {grossklein(k) for k in list(dirs) + list(fremd) + list(schlecht)}
    x = Lauf(img, nach)
    sicher, neu = (dict(fremd), {}, set(dirs)), set()
    voll = 0
    orte = lambda: sorted(q for q in dirs if not q.startswith(('Junction', 'Ordner/tief')))
    lieb = ''
    for i in range(a.n):
        alle = list(files) + list(fremd)
        w = R.random()
        tu = lambda z: x(z)
        kind = lambda q: (R.choice(orte()) if R.random() < .3 else q)
        if R.random() < .02:
            lieb = R.choice(orte())
        if w < .30 or not alle:
            q = (kind(lieb) + '/' + name()).lstrip('/')
            if grossklein(q) in oben or q.count('/') > a.tief:
                continue
            if R.random() < .15:
                r = tu('M C:/' + q)
                if r == 0:
                    dirs.add(q)
            else:
                r = tu('C C:/' + q)
                if r == 0:
                    files[q] = np.zeros(0, np.uint8)
            if r == 0:
                oben.add(grossklein(q))
                neu.add(q)
            if r == -13:
                voll += 1
        elif w < .62:
            q = R.choice(sorted(files) or [None]) if R.random() < .9 else R.choice(sorted(alle))
            if q is None or q in fest or q in doppelt:
                continue
            y = files.get(q)
            neu.add(q)
            if y is None:               # fremde Datei: Inhalt holen
                y = fremd.pop(q)[0]
                r = tu('T C:/%s\t0' % q)
                if r is None:
                    break
                if r:
                    if y and r != -9:
                        raise SystemExit('T %s: %d' % (q, r))
                    fest.add(q)
                    fremd[q] = (y, f0[q][1], f0[q][3])
                    continue
                y = np.zeros(0, np.uint8)
            n = R.choice([1, 100, 700, 4096, 9000, 40000, R.randint(1, a.gross)])
            at = R.choice([len(y), len(y), R.randint(0, len(y)), R.randint(0, len(y) + 20000)])
            s = R.randint(1, 1 << 20)
            r = tu('W C:/%s\t%d\t%d\t%d' % (q, at, n, s))
            if r is None:
                break
            if r == 0:
                if at + n > len(y):
                    y = np.concatenate([y, np.zeros(at + n - len(y), np.uint8)])
                y[at:at + n] = muster(at, n, s)
                files[q] = y
            elif r == -13:
                voll += 1
                files.pop(q, 0)
                r = tu('D C:/' + q)
                oben.discard(grossklein(q))
                if r:
                    break
            else:
                raise SystemExit('W %s: %d' % (q, r))
        elif w < .72:
            q = R.choice(sorted(files) or [None])
            if q is None:
                continue
            n = R.choice([0, R.randint(0, len(files[q])), len(files[q]) + R.randint(0, 50000)])
            neu.add(q)
            r = tu('T C:/%s\t%d' % (q, n))
            if r is None:
                break
            if r == -13:
                voll += 1
                files.pop(q)
                r = tu('D C:/' + q)
                oben.discard(grossklein(q))
                if r:
                    break
                continue
            if r:
                raise SystemExit('T %s: %d' % (q, r))
            y = files[q]
            files[q] = y[:n].copy() if n <= len(y) else np.concatenate([y, np.zeros(n - len(y), np.uint8)])
        elif w < .84:
            q = R.choice(sorted(alle))
            if q in fest:
                continue
            neu.add(q)
            r = tu('D C:/' + q)
            if r is None:
                break
            if r == -13 and HPFS:       # kein Platz zum Umhaengen: es bleibt alles
                voll += 1
                continue
            if r:
                raise SystemExit('D %s: %d' % (q, r))
            files.pop(q, 0)
            fremd.pop(q, 0)
            oben.discard(grossklein(q))
        elif w < .86:
            leer = [q for q in dirs if q and q not in fest and not any(
                k.startswith(q + '/') for k in list(files) + list(fremd) + list(dirs) + list(schlecht))]
            if not leer:
                continue
            q = R.choice(sorted(leer))
            neu.add(q)
            r = tu('D C:/' + q)
            if r is None:
                break
            if r == -13 and HPFS:
                voll += 1
                continue
            if r:
                raise SystemExit('D %s: %d' % (q, r))
            dirs.discard(q)
            oben.discard(grossklein(q))
            lieb = '' if lieb == q else lieb
        elif w < .93:
            q = R.choice(sorted(alle))
            if q in fest:
                continue
            z = (kind(q.rpartition('/')[0]) + '/' + name()).lstrip('/')
            ziel = R.choice(sorted(files)) if files and R.random() < .3 else None
            if ziel and ziel != q and ziel not in fest:
                z = ziel
            elif grossklein(z) in oben:
                continue
            neu |= {q, z}
            r = tu('R C:/%s\tC:/%s' % (q, z))
            if r is None:
                break
            if r == -13:
                voll += 1
                continue
            if r:
                raise SystemExit('R %s %s: %d' % (q, z, r))
            files.pop(z, 0)
            if q in files:
                files[z] = files.pop(q)
            else:
                fremd[z] = fremd.pop(q)
                if q in doppelt:
                    doppelt.add(z)
            oben.discard(grossklein(q))
            oben.add(grossklein(z))
        elif w < .94:
            q = R.choice(sorted(d for d in dirs) or [''])
            z = (R.choice(orte()) + '/' + name()).lstrip('/')
            if not q or q in fest or (z + '/').startswith(q + '/') or grossklein(z) in oben or z.count('/') > 4 or \
                    any(k.startswith(q + '/') for k in fest):
                continue
            um = lambda k: z + k[len(q):] if k == q or k.startswith(q + '/') else k
            bewegt = [k for k in list(dirs) + list(files) + list(fremd) if um(k) != k]
            neu |= set(bewegt) | {um(k) for k in bewegt}
            r = tu('R C:/%s\tC:/%s' % (q, z))
            if r is None:
                break
            if r == -13:
                voll += 1
                continue
            if r:
                raise SystemExit('R %s %s: %d' % (q, z, r))
            dirs = {um(k) for k in dirs}
            files = {um(k): v for k, v in files.items()}
            fremd = {um(k): v for k, v in fremd.items()}
            schlecht = {um(k) for k in schlecht}
            oben = {grossklein(k) for k in list(dirs) + list(fremd) + list(schlecht) + list(files)}
            lieb = um(lieb)
        elif w < .95:
            r = tu('L ' + ''.join(R.choice('ABCdef 12') for _ in range(R.randint(0, 11))).strip())
        else:
            r = tu(R.choice('SSU'))
            if r is None:
                break
            if r:
                raise SystemExit('Sichern: %d' % r)
            sicher, neu = (dict(fremd), {k: v.copy() for k, v in files.items()}, set(dirs)), set()
        if r is None:
            break
        if r and r != -13:
            raise SystemExit('Auftrag %d: %d' % (i, r))
    o = x.ende()
    if voll:
        print('  %dmal voll' % voll)
    return x, (fremd, files, dirs), sicher, neu, schlecht


def vergleiche(img, m, neu=(), genau=True):
    d, f, v, bad = liste(img)
    fremd, files, dirs = m
    n = 0
    for q in set(files) | set(fremd):
        if q in neu:
            continue
        if q in files:
            soll = (len(files[q]), zlib.crc32(files[q].tobytes()))
        else:
            soll = fremd[q][:2]
        if q not in f or f[q][:2] != soll:
            print('ANDERS', q, f.get(q), soll)
            n += 1
    for q in dirs:
        if q and q not in d and q not in neu:
            print('FEHLT Verzeichnis', q)
            n += 1
    if genau:
        for q in (set(f) | set(d)) - set(files) - set(fremd) - dirs:
            print('ZU VIEL', q)
            n += 1
    return n == 0, bad


tmp = tempfile.mkdtemp(prefix='ntfsw')
img = tmp + '/t.img'
try:
    if not a.k:
        shutil.copy(a.abbild, img)
        x, m, sicher, neu, sch = runde(img, 0)
        ok, bad = vergleiche(img, m)
        if len(bad) != len(sch):
            print(bad[:5], sch)
            ok = False
        ok = pruefe(img) and ok
        if ok and a.m:
            mnt = tmp + '/m'
            os.mkdir(mnt)
            subprocess.run(['ntfs-3g', '-o', 'ro', img, mnt], check=True)
            for q, y in m[1].items():
                if open(mnt + '/' + q, 'rb').read() != y.tobytes():
                    print('ntfs-3g liest anders:', q)
                    ok = False
            subprocess.run(['umount', mnt], check=True)
        print('gut' if ok else 'FALSCH', len(m[1]), 'Dateien', len(m[2]), 'Verzeichnisse')
    else:
        shutil.copy(a.abbild, img)
        ok = True
        stand = R.getstate()
        for i in range(a.k):
            shutil.copy(a.abbild, img)
            R.seed('%d.%d' % (a.s, i))
            x, m, sicher, neu, sch = runde(img, int(R.expovariate(1 / (6. * a.n))) + 1)
            if not x.weg:
                continue
            shutil.copy(img, img + '.aus')
            for j in range(R.randint(0, 2)):    # auch dabei faellt der Strom aus
                y = Lauf(img, R.randint(1, 1 << R.randint(1, 10)))
                y('S')
                y.ende()
            if EXT and R.random() < .5:     # Linux spielt nach; danach darf nichts zu tun sein
                r = subprocess.run(['e2fsck', '-p', img], capture_output=True, text=True)
                if r.returncode > 1:
                    print('e2fsck -p', r.returncode, r.stdout[-2000:])
                    ok = False
                ok = pruefe(img) and ok
            y = Lauf(img)               # nachspielen, dann ordentlich beenden
            y('L nach')                 # das erste Schreiben raeumt auch Verwaistes auf
            y('S')
            o = y.ende()
            if 'ENDE 0' not in o:
                print(o)
                ok = False
            ok = pruefe(img) and ok
            k, bad = vergleiche(img, sicher, neu, False)
            if len(bad) > len(sch):
                print(bad[:5])
                k = False
            ok = ok and k
            if not ok:
                print('FALSCH bei Absturz', i)
                break
        if ok:
            print('gut,', a.k, 'Abstuerze')
    if not ok:
        a.halten = True
except SystemExit as e:
    print('FALSCH', e)
    a.halten = True
    ok = False
finally:
    if a.halten:
        print(tmp)
    else:
        shutil.rmtree(tmp)
sys.exit(not ok)
