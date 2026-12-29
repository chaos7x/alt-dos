#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Prueft ntfs.c auf dem Baurechner: Laufwerke legt ntfs-3g an (mkntfs, mount
ueber FUSE), ntfshost liest sie mit dem Code des Kernels, verglichen wird jede
Datei. Danach dieselben Laufwerke mit zufaelligen Schaeden: Fehler darf es
melden, aber nicht danebengreifen oder haengen.

  ntfstest.py ntfshost [schaeden]"""
import os, random, re, struct, subprocess, sys, tempfile, time, zlib

rnd = random.Random(11)
FA = {'ro': 1, 'hidden': 2, 'system': 4}


def lauf(*a, **k):
    r = subprocess.run(a, capture_output=True, text=True, errors='replace', **k)
    if r.returncode:
        sys.exit(f'{a}: {r.stdout[-800:]}{r.stderr[-800:]}')
    return r.stdout


def text(n):
    """laesst sich packen, aber nicht zu gut"""
    w = [rnd.randbytes(rnd.randint(1, 9)).hex().encode() for _ in range(200)]
    b = b''
    while len(b) < n:
        b += b' '.join(rnd.choice(w) for _ in range(500)) + b'\r\n'
    return b[:n]


def attrib(p, a):
    os.setxattr(p, 'system.ntfs_attrib', struct.pack('<I', a))


def reparse(p, tag, data):
    os.setxattr(p, 'system.ntfs_reparse_data', struct.pack('<IHH', tag, len(data), 0) + data)


def link(tag, ziel, flags=1):
    s = ziel.encode('utf-16le')
    pr = ziel.removeprefix('\\??\\').encode('utf-16le')
    kopf = struct.pack('<4H', 0, len(s), len(s) + 2, len(pr))
    if tag == 0xA000000C:
        kopf += struct.pack('<I', flags)
    return kopf + s + b'\0\0' + pr + b'\0\0'


def baue_voll(img, m, mb):
    """Laufwerk voll, dann Luecken zu einem Cluster: $MFT selbst besteht aus so vielen
    Stuecken, dass ihre Liste mehrere Saetze braucht"""
    with open(img, 'wb') as f:
        f.truncate(mb << 20)
    lauf('mkntfs', '-q', '-F', '-Q', '-c', '4096', '-p', '2048', '-H', '255', '-S', '63', img)
    os.makedirs(m, exist_ok=True)
    lauf('ntfs-3g', img, m)
    soll = {}

    def fuelle(name, k):
        for i in range(20000):
            b = rnd.randbytes(k)
            try:
                with open(f'{m}/{name}{i}', 'wb', buffering=0) as h:
                    if h.write(b) != k:
                        raise OSError
            except OSError:
                if os.path.exists(f'{m}/{name}{i}'):
                    os.remove(f'{m}/{name}{i}')
                return
            soll[f'{name}{i}'] = b
    fuelle('a', 4000)
    for p in list(soll)[::2]:
        os.remove(f'{m}/{p}')
        del soll[p]
    fuelle('b', 20)
    weg(m)
    return soll


def weg(m):
    for _ in range(20):
        if not subprocess.run(['umount', m], capture_output=True).returncode:
            break
        time.sleep(.3)
    while re.search(re.escape(m) + ' ', open('/proc/mounts').read()):
        time.sleep(.1)
    time.sleep(.3)                      # der Dienst schreibt noch zu Ende


def baue(img, m, mb, opt=(), viele=1500, gross=5 << 20, mft=2500):
    """-> soll: Pfad -> Inhalt, None = Verzeichnis, False = nicht zu oeffnen"""
    with open(img, 'wb') as f:
        f.truncate(mb << 20)
    lauf('mkntfs', '-q', '-F', '-Q', '-L', 'Prüfung', '-p', '2048', '-H', '255', '-S', '63', *opt, img)
    os.makedirs(m, exist_ok=True)
    cs = int(opt[opt.index('-c') + 1]) if '-c' in opt else 4096
    lauf('ntfs-3g', '-o', 'compression,streams_interface=none', img, m)
    soll = {}
    try:
        def d(p):
            os.mkdir(f'{m}/{p}')
            soll[p] = None

        def f(p, b):
            with open(f'{m}/{p}', 'wb') as h:
                h.write(b)
            soll[p] = b
        f('leer.txt', b'')
        f('kurz.txt', b'kurz\r\n')
        f('Größe und Maß.dat', rnd.randbytes(70001))
        f('gross.bin', rnd.randbytes(gross))
        d('Ordner'); d('Ordner/viele'); d('Ordner/tief')
        f('Ordner/tief/x.y.z', rnd.randbytes(513))
        for i in range(8):
            f(f'Ordner/tief/rand{i}', rnd.randbytes(cs * 2 + (i - 4) * 100 if i % 2 else 600 + 20 * i))
        for i in range(viele):
            f(f'Ordner/viele/Datei Nummer {i} mit langem Namen.txt', b'%d\r\n' % i * (i % 7))
        for i in range(0, viele, 5):    # Loecher im Baum und in $MFT
            p = f'Ordner/viele/Datei Nummer {i} mit langem Namen.txt'
            os.remove(f'{m}/{p}')
            del soll[p]
        for n in ('ÄÖÜ äöü ß', 'Ελληνικά', 'Кириллица', '日本語', 'żółć', 'a' * 255, '~tilde', '[x]{y}'):
            f('Ordner/' + n, n.encode())
        # Luecken
        with open(f'{m}/loecher.bin', 'wb') as h:
            b = bytearray(6 << 20)
            for i in range(0, len(b), 262144):
                x = rnd.randbytes(rnd.randint(1, 9000))
                h.seek(i + 5000)
                h.write(x)
                b[i + 5000:i + 5000 + len(x)] = x
            h.seek(len(b))
            h.write(b'Ende')
        soll['loecher.bin'] = bytes(b) + b'Ende'
        with open(f'{m}/nur halb.bin', 'wb') as h:      # Laenge ohne Inhalt
            h.write(b'x' * 9000)
            h.truncate(300000)
        soll['nur halb.bin'] = b'x' * 9000 + bytes(291000)
        # zerstueckelt: zwei Dateien wachsen abwechselnd, dann kommt eine weg.
        # Die Liste der Stuecke braucht so mehrere Saetze
        if cs <= 4096:
            t = {p: open(f'{m}/{p}', 'wb', buffering=0) for p in ('zer1.bin', 'zer2.bin')}
            z = {p: [] for p in t}
            for i in range(1200):
                for p, h in t.items():
                    z[p].append(rnd.randbytes(cs))
                    h.write(z[p][-1])
                    os.fsync(h.fileno()) if i % 50 == 0 else None
            for p, h in t.items():
                h.close()
                soll[p] = b''.join(z[p])
            # $MFT waechst abwechselnd mit einer Datei
            d('mft')
            with open(f'{m}/fuell.bin', 'wb', buffering=0) as h:
                b = b''
                for i in range(mft):
                    f(f'mft/{i}', b'%d' % i)
                    if i % 40 == 0:
                        b += rnd.randbytes(cs * 9)
                        h.write(b[-cs * 9:])
            soll['fuell.bin'] = b
            d('gepackt')
            attrib(f'{m}/gepackt', 0x800)
            for i, n in enumerate((0, 5, 700, 4096, 65535, 65536, 65537, 200000, 1 << 20)):
                f(f'gepackt/text{i}.txt', text(n))
            f('gepackt/zufall.bin', rnd.randbytes(300001))
            f('gepackt/nullen.bin', bytes(500000))
            f('gepackt/gemischt.bin', b''.join(rnd.choice((text(40000), bytes(40000), rnd.randbytes(40000)))
                                               for _ in range(30)))
            f('gepackt/abab.bin', b'ab' * 100000 + b'c')
        # zweite Namen und Verknuepfungen
        os.link(f'{m}/kurz.txt', f'{m}/Ordner/zweiter.txt')
        soll['Ordner/zweiter.txt'] = soll['kurz.txt']
        for i in range(60):             # viele Namen: Attribute in mehreren Saetzen
            os.link(f'{m}/Größe und Maß.dat', f'{m}/Ordner/noch ein recht langer Name fuer dieselbe Datei {i}')
            soll[f'Ordner/noch ein recht langer Name fuer dieselbe Datei {i}'] = soll['Größe und Maß.dat']
        for p, tag, ziel, fl, dreh in (
                ('link.txt', 0xA000000C, 'kurz.txt', 1, 'kurz.txt'),
                ('Ordner/hoch.txt', 0xA000000C, '..\\kurz.txt', 1, 'kurz.txt'),
                ('Ordner/abs.txt', 0xA000000C, '\\??\\C:\\Ordner\\tief\\x.y.z', 0, 'Ordner/tief/x.y.z'),
                ('Ordner/kette.txt', 0xA000000C, '..\\link.txt', 1, 'kurz.txt'),
                ('tot.txt', 0xA000000C, 'gibt es nicht', 1, None),
                ('netz.txt', 0xA000000C, '\\??\\UNC\\server\\x', 0, None)):
            open(f'{m}/{p}', 'wb').close()
            reparse(f'{m}/{p}', tag, link(tag, ziel, fl))
            soll[p] = soll[dreh] if dreh else False
        os.mkdir(f'{m}/Junction')
        reparse(f'{m}/Junction', 0xA0000003, link(0xA0000003, '\\??\\D:\\Ordner\\tief'))
        for p in [x for x in soll if x == 'Ordner/tief' or x.startswith('Ordner/tief/')]:
            soll['Junction' + p[len('Ordner/tief'):]] = soll[p]
        os.mkdir(f'{m}/Ordner/tief/Kreis')      # wie Anwendungsdaten unter Windows
        reparse(f'{m}/Ordner/tief/Kreis', 0xA0000003, link(0xA0000003, '\\??\\C:\\Ordner'))
        soll['Ordner/tief/Kreis'] = False
        soll['Junction/Kreis'] = False
        open(f'{m}/riesig.bin', 'wb').truncate(5 << 30)
        soll['riesig.bin'] = False
        f('versteckt.sys', b'hs')
        attrib(f'{m}/versteckt.sys', 0x27)
        os.utime(f'{m}/kurz.txt', (1782907200, 1782907200))     # 1.7.2026 12:00 UTC
    finally:
        weg(m)
    return soll


def lies(host, img, *a, frist=60):
    r = subprocess.run([host, img, *a], capture_output=True, timeout=frist)
    return r.returncode, r.stdout.decode('utf-8', 'replace'), r.stderr.decode('utf-8', 'replace')


def vergleiche(aus, soll):
    bad, ist = [], {}
    for z in aus.splitlines():
        t = z.split(' ')
        if t[0] == 'F':
            ist[' '.join(t[5:])] = (int(t[1]), int(t[2], 16))
        elif t[0] == 'D':
            ist[' '.join(t[3:])] = None
        elif t[0] == 'FEHLER':
            ist[' '.join(t[2:])] = False
    for p, b in soll.items():
        w = b if not b and not isinstance(b, bytes) else (len(b), zlib.crc32(b))
        if p not in ist:
            bad.append(f'fehlt: {p}')
        elif ist[p] != w:
            bad.append(f'anders: {p}: {ist[p]} statt {w}')
    return bad + [f'zu viel: {p}' for p in ist if p not in soll]


def auftraege(aus):
    """60 zufaellige Auftraege fuer vorhandene und neue Dateien"""
    da = [' '.join(z.split(' ')[5:]) for z in aus.splitlines() if z[:2] == 'F ']
    dirs = [' '.join(z.split(' ')[3:]) + '/' for z in aus.splitlines() if z[:2] == 'D '] + ['']
    z = []
    for i in range(60):
        q, w = rnd.choice(da), rnd.random()
        neu = rnd.choice(dirs) + f'Neu {i} ' + 'x' * rnd.choice((1, 30, 180))
        if w < .3:
            z.append(f'W C:/{q}\t{rnd.randrange(1 << rnd.randrange(1, 20))}\t{rnd.randrange(1, 50000)}\t{i}')
        elif w < .5:
            z.append(f'D C:/{q}')
        elif w < .6:
            z.append(f'R C:/{q}\tC:/{neu}')
        elif w < .7:
            z.append(f'T C:/{q}\t{rnd.randrange(100000)}')
        elif w < .8:
            z.append(f'M C:/{neu}')
        else:
            z.append(f'C C:/{neu}')
    return ('\n'.join(z + ['S', '']) ).encode()


def main():
    host = sys.argv[1]
    schaeden = int(sys.argv[2]) if len(sys.argv) > 2 else 300
    T = tempfile.mkdtemp()
    fehler = 0
    bilder = []
    for name, mb, opt in (('4-KB-Cluster', 96, ['-c', '4096']), ('512-Byte-Cluster', 64, ['-c', '512']),
                          ('2-KB-Cluster', 96, ['-c', '2048']), ('64-KB-Cluster', 256, ['-c', '65536']),
                          ('voll', 24, 0),
                          ('4-KB-Sektoren', 96, ['-s', '4096', '-c', '4096'])):
        img = f'{T}/{len(bilder)}.img'
        soll = baue(img, T + '/m', mb, opt) if opt else baue_voll(img, T + '/m', mb)
        rc, aus, err = lies(host, img)
        bad = vergleiche(aus, soll)
        if rc or err:
            bad.append(f'Ende {rc} {err[:1500]}')
        print(f'  {"FEHLER" if bad else "ok    "} {name}: {len(soll)} Eintraege, {aus.splitlines()[-1]}')
        for z in bad[:12]:
            print('     ', z)
        fehler += bool(bad)
        bilder.append(img)
    n = [0, 0]
    ende = time.time() + 600
    for i in range(schaeden):
        d = bytearray(open(bilder[(0, 1, 2, 4)[i % 4]], 'rb').read())
        cs = d[13] * 512
        mft = struct.unpack_from('<Q', d, 0x30)[0] * cs
        for _ in range(rnd.choice((1, 1, 3, 20, 200))):
            wo = rnd.random()
            if wo < .6:                 # in den Saetzen, vorn bei den Attributen
                o = mft + rnd.choice((rnd.randrange(12), rnd.randrange(200))) * 1024 + rnd.randrange(500)
            elif wo < .95:              # in einem Verzeichnisblock
                o = d.find(b'INDX', rnd.randrange(len(d)))
                if o < 0:
                    continue
                o += rnd.randrange(4096)
            else:
                o = rnd.randrange(512)
            if o < len(d):
                d[o] = rnd.choice((0, 255, d[o] ^ 1 << rnd.randrange(8), rnd.randrange(256)))
        p = T + '/kaputt.img'
        open(p, 'wb').write(d)
        try:
            rc, aus, err = lies(host, p, '-t', frist=100)
        except subprocess.TimeoutExpired:
            rc, aus, err = 99, '', 'haengt'
        n['MOUNT' in aus] += 1
        if not rc and not err:          # und darauf schreiben
            try:
                r = subprocess.run([host, p, '-x', '0', '1', '64'], input=auftraege(lies(host, bilder[(0, 1, 2, 4)[i % 4]])[1]),
                                   capture_output=True, timeout=100)
                rc, err = r.returncode, r.stderr.decode('utf-8', 'replace')
            except subprocess.TimeoutExpired:
                rc, err = 98, 'Schreiben haengt'
        if rc or err:
            fehler += 1
            q = f'/tmp/ntfs-fehler{fehler}.img'
            os.rename(p, q)
            print(f'  FEHLER Schaden {i}: Ende {rc}, {q}\n{err[:900]}')
            if fehler > 4:
                break
    print(f'  {n[0]} beschaedigte Laufwerke gelesen, {n[1]} abgelehnt')
    # zufaellig aendern, dann dasselbe mit Stromausfaellen (ntfsw.py)
    laeufe = [subprocess.Popen([sys.executable, os.path.dirname(os.path.abspath(__file__)) + '/ntfsw.py', host, b,
                                '-s', str(s), '-n', '250', *w], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
              for b in bilder[:5] for s, w in ((1, ('-m',)), (2, ('-k', '4')))]
    for i, p in enumerate(laeufe):
        aus = p.communicate()[0]
        if p.returncode:
            fehler += 1
            print(f'  FEHLER ntfsw.py {i}:\n{aus[-900:]}')
    print(f'  {len(laeufe)} Laeufe mit zufaelligen Aenderungen')
    subprocess.run(['rm', '-rf', T])
    print(f'TEST NTFS: {fehler} Fehler, {"FEHLER" if fehler else "OK"}')
    return fehler


if __name__ == '__main__':
    sys.exit(bool(main()))
