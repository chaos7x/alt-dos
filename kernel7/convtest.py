#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""CONVERT auf dem Baurechner: jedes Dateisystem in jedes andere, mit dem Code von AUTOCONV
(conv/host.c); Inhalt, Zeit und Name jeder Datei muessen bleiben, das letzte Wort haben fsck.fat,
e2fsck, tools/ntfsck.py und tools/hpfsck.py.

  convtest.py convhost [zahl [zeit]]

  paar     alle Paare, vom zerstueckelten Laufwerk aus, einmal reichlich Platz, einmal knapp
  kette    ein Laufwerk nacheinander durch alle Dateisysteme und zurueck
  strom    ausschalten an zufaelliger Stelle: danach gilt ganz das alte oder ganz das neue"""
import os, random, shutil, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor

host = sys.argv[1]
zahl = int(sys.argv[2]) if len(sys.argv) > 2 else random.randrange(1 << 20)
zeit = int(sys.argv[3]) if len(sys.argv) > 3 else 40
T = tempfile.mkdtemp()
TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools')
with open(T + '/e2fsck.conf', 'w') as f:
    f.write('[options]\n\tbroken_system_clock = 1\n')
os.environ.update(E2FSCK_CONFIG=T + '/e2fsck.conf', LC_ALL='C.UTF-8', MTOOLS_SKIP_CHECK='1')
ZIELE = ['FAT16', 'FAT32', 'NTFS', 'HPFS', 'EXT2', 'EXT3', 'EXT4']


def lauf(*a, **k):
    return subprocess.run([str(x) for x in a], capture_output=True, text=True, errors='replace', **k)


def baum(R, d, menge, tief=0):
    """Dateien, zusammen etwa menge Byte"""
    os.makedirs(d, exist_ok=True)
    i = 0
    while menge > 0:
        i += 1
        art = R.choice(['F%d.TXT', 'Langer Name %d.txt', 'klein%d', 'Ümläut %d.dat', 'a.b.c%d'])
        n = R.choice([0, 1, 300, 511, 512, 600, 700, 4096, 5000, R.randint(0, 40000), R.randint(0, 400000)])
        n = min(n, menge)
        p = f'{d}/{art % i}'
        with open(p, 'wb') as f:
            f.write(R.randbytes(n))
        t = R.randint(800000000, 1900000000) // 2 * 2
        if time.gmtime(t)[1:4:2] == (3, 2):       # die Stunde, die im Maerz fehlt
            t += 7200
        os.utime(p, (t, t))
        menge -= (n // 8192 + 1) * 8192     # mit Verschnitt
        if tief < 5 and R.random() < .12:
            m = R.randint(0, menge // 2 if menge > 0 else 0)
            baum(R, f'{d}/VERZ{i}' if R.random() < .5 else f'{d}/Unter ordner {i}', m, tief + 1)
            menge -= m


def quelle(art, s, voll, mb):
    """Laufwerk der Art art, zu voll Prozent belegt"""
    R, img, src = random.Random(s), f'{T}/q{art}{s}.img', f'{T}/s{art}{s}'
    if art in ('NTFS', 'HPFS'):
        voll = min(voll, 80)         # beim Anlegen durch Umwandeln braucht es Platz
    menge = mb * 1024 * 1024 * voll // 100
    baum(R, src, menge)
    with open(img, 'wb') as f:
        f.truncate(mb << 20)
    if art.startswith('EXT'):
        r = lauf('mke2fs', '-q', '-F', '-t', art.lower(), '-b', R.choice([1024, 4096]), '-m', 0,
                 '-d', src, img)
        if r.returncode:
            sys.exit(r.stderr)
    else:
        bits = '32' if art == 'FAT32' else '16'
        # FAT32 mit weniger als 65525 Clustern gilt nicht: bei 48 MB nur 512 Byte je Cluster
        spc = 1 if art == 'FAT32' else R.choice([4, 8, 16])
        r = lauf('mkfs.fat', '-F', bits, '-s', spc, '-h', 63, '-n', 'TESTPLATTE', '-R', R.choice([1, 2, 5, 8]) if
                 bits == '16' else 32, img)
        if r.returncode:
            sys.exit(r.stderr)
        # Loecher: erst Fuellung zwischen die Dateien, dann weg damit und den Rest dahinter
        klotz = f'{T}/klotz{s}'
        with open(klotz, 'wb') as f:
            f.write(R.randbytes(30000))
        oben = sorted(os.listdir(src))
        R.shuffle(oben)
        weg = []
        for i, n in enumerate(oben):
            if voll < 70 and i % 3 == 0:
                lauf('mcopy', '-i', img, klotz, f'::K{i}')
                weg.append(f'::K{i}')
            if i == len(oben) // 2 and weg:
                lauf('mdel', '-i', img, *weg)
                weg = []
            r = lauf('mcopy', '-i', img, '-s', '-m', f'{src}/{n}', '::')
            if r.returncode:
                sys.exit('mcopy ' + r.stderr)
        if weg:
            lauf('mdel', '-i', img, *weg)
        os.remove(klotz)
        if art in ('NTFS', 'HPFS'):
            r = lauf(host, img, art)
            if r.returncode:
                sys.exit(r.stdout + r.stderr)
    shutil.rmtree(src)
    return img


def liste(img):
    r = lauf(host, img, '-liste')
    d = {}
    for z in r.stdout.split('\n')[1:]:
        t = z.split(' ', 5)
        if len(t) == 6 and t[5] != 'lost+found':
            d[t[5]] = (t[0], t[1], t[2], int(t[3]))
        elif z.startswith('FEHLER'):
            d['?'] = z
    if r.returncode:
        d['??'] = r.stdout[-200:] + r.stderr[-1500:]
    return r.stdout.split('\n')[0].split(' ')[1], d


def gleich(a, b):
    if a.keys() != b.keys():
        return 'Namen: ' + str(sorted(set(a) ^ set(b))[:6])
    for p in a:
        if a[p][:3] != b[p][:3] or abs(a[p][3] - b[p][3]) > 1:
            return f'{p}: {a[p]} {b[p]}'
    return ''


def fsck(img, art):
    if art.startswith('FAT'):
        r = lauf('fsck.fat', '-n', img)
    elif art.startswith('EXT'):
        r = lauf('e2fsck', '-fn', img)
    else:
        r = lauf('python3', f'{TOOLS}/{"ntfsck" if art == "NTFS" else "hpfsck"}.py', img)
    return '' if r.returncode == 0 else (r.stdout + r.stderr)[-900:]


def versatz(aus):
    for z in aus.split('\n'):
        if z.startswith('Partition'):
            t = z.replace(',', '').split()
            return int(t[3]) - int(t[1])
    return 0


def ab(img, n):
    """das Laufwerk beginnt jetzt n Sektoren spaeter"""
    if n:
        with open(img, 'rb') as f, open(img + 'x', 'wb') as g:
            f.seek(n * 512)
            shutil.copyfileobj(f, g)
        os.rename(img + 'x', img)


def paar(q, ziel, alt):
    img = f'{q}-{ziel}'
    shutil.copy(q, img)
    r = lauf(host, img, ziel)
    if r.returncode:
        aus = (r.stdout.replace('\r', '\n') + r.stderr)[-1500:]
        if r.returncode == 1 and 'Zu wenig freier Platz' in aus:
            aus = gleich(alt[1], liste(img)[1])
            os.remove(img)
            return aus and 'nach Abbruch: ' + aus, 'voll'
        return aus, ''
    ab(img, versatz(r.stdout))
    neu = liste(img)
    aus = gleich(alt[1], neu[1]) or fsck(img, ziel)
    if not aus and not neu[0].startswith(ziel):
        aus = f'{neu[0]} statt {ziel}'
    if not aus:
        os.remove(img)
    return aus, r.stdout.split('\n')[-2]


def strom(q, ziel, alt, s):
    """0 = es blieb das alte, 1 = das neue"""
    R, img = random.Random(s), f'{T}/strom{s}.img'
    shutil.copy(q, img)
    r = lauf(host, img, ziel)
    if r.returncode:
        os.remove(img)
        return ('' if 'freier Platz' in r.stdout else r.stdout[-600:] + r.stderr[-600:]), 0
    n = int(r.stdout.split('gelesen, ')[1].split()[0])
    shutil.copy(q, img)
    r = lauf(host, img, ziel, f'-stop={max(1, n - R.randint(0, R.choice([20, 200, n - 1])))},{s}')
    if r.returncode != 99:
        return f'kein Abbruch: {r.returncode} ' + r.stdout[-300:], 0
    marke = 0
    for i in range(20):
        r = lauf(host, img, '-weiter', *([f'-stop={R.randint(1, 60)},{s + i}'] if i < 3 else []))
        if 'AUS' in r.stdout:
            marke = 1
            continue
        break
    if 'MARKE 0' in r.stdout:
        marke = 1
        ab(img, int(r.stdout.split()[-1]))
    elif 'KEINE' not in r.stdout:
        return 'weiter: ' + r.stdout[-300:] + r.stderr[-900:], 0
    art, neu = liste(img)
    ist = art if art.startswith('FAT') else art
    aus = gleich(alt[1], neu) or fsck(img, ist)
    if not aus and marke and not art.startswith(ziel):
        aus = f'{art} statt {ziel}'
    if not aus:
        os.remove(img)
    return aus and f'{img}: {aus}', int(art.startswith(ziel))


def verluste():
    """Verweise, Geraete, Attribute, zweite Namen, Luecken"""
    s, img = f'{T}/verl', f'{T}/verl.img'
    os.makedirs(s + '/d')
    open(s + '/a.txt', 'wb').write(b'abc' * 5000)
    os.link(s + '/a.txt', s + '/d/zweiter name')
    os.symlink('a.txt', s + '/verweis')
    with open(s + '/luecke', 'wb') as f:
        f.seek(3000000)
        f.write(b'Ende')
    lauf('mke2fs', '-q', '-F', '-t', 'ext4', '-d', s, img, '40M')
    open(T + '/dbg', 'w').write('mknod rohr p\nea_set /a.txt user.x wert\n')
    lauf('debugfs', '-w', '-f', T + '/dbg', img)
    alt = liste(img)[1]
    for z in ('NTFS', 'FAT16', 'HPFS', 'FAT32'):
        shutil.copy(img, img + z)
        r = lauf(host, img + z, z)
        if r.returncode != 1 or 'NOEA' not in r.stdout.upper():
            return 'Verluste', f'{z} ohne /NOEA: {r.returncode} {r.stdout[-400:]}{r.stderr[-900:]}'
        r = lauf(host, img + z, z, '-noea')
        if r.returncode:
            return 'Verluste', f'{z} mit /NOEA: {r.stdout[-400:]}{r.stderr[-900:]}'
        ab(img + z, versatz(r.stdout))
        neu = liste(img + z)[1]
        aus = gleich({p: alt[p] for p in alt if p not in ('verweis', 'rohr')}, neu) or fsck(img + z, z)
        if aus:
            return 'Verluste', f'{z}: {aus}'
    return 'Verweise, Attribute, zweite Namen, Luecken', ''


def gross(art, mb, spc):
    """grosse Cluster, krummer Anfang; ext braucht hier 4-KB-Bloecke"""
    R, img, src = random.Random(zahl + mb), f'{T}/g{art}.img', f'{T}/g{art}'
    baum(R, src, 60 << 20)
    with open(img, 'wb') as f:
        f.truncate(mb << 20)
    if art == 'EXT4':
        r = lauf('mke2fs', '-q', '-F', '-t', 'ext4', '-d', src, img)
    else:
        r = lauf('mkfs.fat', '-F', art[3:], '-s', spc, '-h', 63, '-R', R.choice([1, 3, 6]) if art == 'FAT16' else 33,
                 img)
        r = lauf('mcopy', '-i', img, '-s', '-m', *[f'{src}/{n}' for n in os.listdir(src)], '::')
    if r.returncode:
        return art, r.stderr
    alt, info = liste(img), ''
    for z in ('EXT4', 'NTFS', 'HPFS', 'FAT32', 'EXT2'):
        if z[:3] == art[:3] and z[3:] != '32' or z == art:
            continue
        x = f'{img}{z}'
        lauf('cp', '--sparse=always', img, x)
        t = time.time()
        r = lauf(host, x, z)
        if r.returncode:
            return f'gross {art}', f'{z}: {r.stdout[-500:]}{r.stderr[-900:]}'
        info += f' {z} {time.time() - t:.0f} s,'
        n = versatz(r.stdout)
        if n:
            info += f' um {n} verschoben,'
            lauf('fallocate', '-d', x)
            ab(x, n)
        aus = gleich(alt[1], liste(x)[1]) or fsck(x, z)
        if aus:
            return f'gross {art}', f'{z}: {aus}'
        os.remove(x)
    return f'{mb} MB {art}:{info}', ''


fehler = 0


def melde(was, aus):
    global fehler
    fehler += bool(aus)
    print(('FEHLER ' if aus else 'gut    ') + was + (('\n' + aus) if aus else ''), flush=True)


with ThreadPoolExecutor(4) as pool:
    ARTEN = ['FAT16', 'FAT32', 'NTFS', 'HPFS', 'EXT2', 'EXT4']
    Q = list(pool.map(lambda a: quelle(a[0], zahl + a[1], a[2], 48), [
        (a, i, v) for i, (a, v) in enumerate([(a, v) for v in (35, 92) for a in ARTEN])]))
    L = list(pool.map(liste, Q))
    for q, l in zip(Q, L):
        art = l[0]
        erg = list(pool.map(lambda z: (z, *paar(q, z, l)), [z for z in ZIELE if z != art and not (
            z.startswith('EXT') and art.startswith('EXT'))]))
        for z, aus, info in erg:
            melde(f'{art} -> {z}, {len(l[1])} Eintraege: {info}', aus)

    for was, aus in pool.map(lambda f: f(), [verluste, lambda: gross('FAT16', 1500, 64), lambda: gross(
            'FAT32', 3000, 8), lambda: gross('EXT4', 3000, 0)]):
        melde(was, aus)

    k = f'{T}/kette.img'
    shutil.copy(Q[0], k)
    aus = ''
    for z in ('NTFS', 'EXT4', 'HPFS', 'EXT2', 'FAT32', 'EXT3', 'NTFS', 'HPFS', 'FAT16'):
        r = lauf(host, k, z)
        ab(k, versatz(r.stdout))
        aus = (r.returncode and f'{z}: {r.stdout[-500:]}{r.stderr[-800:]}') or gleich(L[0][1], liste(k)[1]) or fsck(k, z)
        if aus:
            aus = f'{z}: {aus}'
            break
    melde('Kette', aus)

    ende, n, neu, aus, R = time.time() + zeit, 0, 0, [], random.Random(zahl)
    while time.time() < ende and len(aus) < 4:
        a = []
        for i in range(16):
            j = R.randrange(len(Q))
            z = R.choice([z for z in ZIELE if z != L[j][0] and not (z[:3] == 'EXT' and L[j][0][:3] == 'EXT')])
            a.append((Q[j], z, L[j], zahl * 1000 + n + i))
        for e, x in pool.map(lambda t: strom(*t), a):
            aus += [e] if e else []
            neu += x
        n += 16
    melde(f'Strom weg, {n} mal, davon {neu} mal nach der Marke', '\n'.join(aus))
if fehler:
    print('Dateien in', T, 'Zahl', zahl)
else:
    shutil.rmtree(T)
sys.exit(fehler != 0)
