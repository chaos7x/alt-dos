#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Prueft die Pruef- und Formatierkerne fuer HPFS und ext2 bis ext4
(chk/uhpfs.c, chk/uext.c) auf dem Baurechner.

  chkfstest.py chkhost anlegen         verschieden grosse Laufwerke anlegen
  chkfstest.py chkhost schaden N [S]   N zufaellige Schaeden, Startwert S

Zufaellig getroffen werden nur Verwaltungsdaten. Ohne /F darf sich kein Byte
aendern. Meldet /F Erfolg, dann muessen ein zweiter Lauf und das unabhaengige
Pruefprogramm (e2fsck, tools/hpfsck.py) nichts mehr finden. Aufgeben (3) darf
/F bei schweren Schaeden, muss dann aber das Dateisystem als nicht sauber
stehen lassen. chkhost ist mit -fsanitize gebaut."""
import collections, os, random, shutil, subprocess, sys, tempfile

host = sys.argv[1]
T = tempfile.mkdtemp()
P = T + '/p.img'
bad = 0


def lauf(*a, **k):
    return subprocess.run(a, capture_output=True, timeout=120, env=dict(os.environ, **k))


def kern(*a, **k):
    r = lauf(host, P, *a, **k)
    aus = (r.stdout + r.stderr).decode('cp437')
    if 'Sanitizer' in aus or 'runtime error' in aus or r.returncode not in (0, 1, 3, 99):
        raise RuntimeError(aus[-1500:])
    return r.returncode, aus


# Den Inhalt von Attributbloecken und doppelte Namen prueft nur e2fsck
EGAL = 'xtended attribute', 'non-unique filename'


def linux(art):
    if art == 'hpfs':
        r = lauf(sys.executable, '../tools/hpfsck.py', P)
        return r.returncode, (r.stdout + r.stderr).decode('latin-1')
    r = lauf('e2fsck', '-fn', P)
    aus = (r.stdout + r.stderr).decode('latin-1')
    egal = r.returncode in (4, 12) and any(e in aus for e in EGAL)
    return 0 if egal else r.returncode, aus


def fehler(was, aus):
    global bad
    bad += 1
    print(f'FEHLER {was}\n{aus[-1500:]}')
    shutil.copy(P, f'/tmp/chkfs-fehler{bad}.img')


def anlegen():
    for mb in 2, 5, 17, 130, 511, 513, 5000, 31000, 300000:
        for art in ('ext4',) if mb > 32000 else ('hpfs', 'ext2', 'ext3', 'ext4'):
            with open(P, 'wb') as f:            # mit Resten: nichts darf Nullen erwarten
                for o in range(0, min(mb, 40) << 20, 1 << 20):
                    f.write(random.randbytes(1 << 20))
                f.truncate((mb << 20) - 512 * random.randrange(8))
            rc, aus = kern(art, 'Probe')
            if art in ('ext3', 'ext4') and mb == 2 and rc == 3 and 'Journal zu klein' in aus:
                continue
            if rc:
                fehler(f'{art} {mb} MB', aus)
                continue
            rc, aus = kern()
            r2, a2 = linux(art)
            if rc or r2 or 'Keine Fehler' not in aus:
                fehler(f'{art} {mb} MB: {rc}, {r2}', aus + a2)
        print(mb, 'MB geprüft')


def baum(d):
    os.makedirs(d + '/lang/tief/tiefer')
    n = 0
    def datei(p, k):
        nonlocal n
        with open(d + '/' + p, 'wb') as f:
            for _ in range(k):
                n += 1
                f.write((b'DATEI%7d ' % n) * 39 + b'.....')
    for i in range(700):
        datei(f'lang/datei-mit-langem-namen-{i:04}.txt', i % 3)
    for i in range(12):
        datei(f'lang/tief/d{i}', i * 7)
        datei(f'lang/tief/tiefer/gross{i}', i * 60)
    with open(d + '/luecken.bin', 'wb') as f:   # bei ext4 ein Baum mit mehreren Knoten
        for i in range(300):
            f.seek(i * 8192)
            f.write((b'DATEI%7d ' % i) * 39 + b'.....')
    datei('mittel.bin', 1500)
    datei('leer', 0)


def vorlage(art, d):
    if art == 'hpfs':
        r = lauf(sys.executable, '../tools/mkhpfs.py', P, '--sectors', '40000', '--add', d)
    else:
        # ext4 in Spielarten: ohne 64bit und flex_bg, nur Gruppen mit Summe, Waisendatei
        art, _, wie = art.partition(':')
        r = lauf('mke2fs', '-q', '-t', art, '-b', '1024', '-O', wie or '^resize_inode', '-d', d, P, '20000k')
    assert not r.returncode, r.stderr
    b = open(P, 'rb').read()
    r2, a2 = linux(art)
    assert not r2, a2
    # nur benutzte Verwaltungssektoren; das Journal ist leer und zaehlt nicht
    s = [i for i in range(len(b) // 512) if b[i * 512:i * 512 + 5] != b'DATEI' and any(b[i * 512:i * 512 + 512])]
    return b, s


def leer(b, art):
    """Strom weg, bevor der erste Block neuer Verzeichnisse auf der Platte war"""
    o = [i for i in range(2048, len(b), 1024) if b[i + 4:i + 9] == b'\x0c\0\x01\x02.' and b[i + 20:i + 22] == b'..'
         and b[i:i + 4] != b'\2\0\0\0']         # nicht das Stammverzeichnis
    assert o
    for wie in bytes(1024), bytes(4) + b'\0\4' + bytes(1018):
        for x in o:
            open(P, 'wb').write(b[:x] + wie + b[x + 1024:])
            rc, aus = kern('/F')
            r1, a1 = kern()
            r2, a2 = linux(art)
            if rc != 1 or r1 or r2:
                fehler(f'{art}: Verzeichnis bei {x} leer: {rc} {r1} {r2}', aus + '---\n' + a1 + '---\n' + a2)


def schaden(n, start):
    d = T + '/baum'
    baum(d)
    arten = 'hpfs', 'ext2', 'ext3', 'ext4', 'ext4:^64bit,^flex_bg,^resize_inode', 'ext4:^metadata_csum,uninit_bg,^resize_inode', \
        'ext4:orphan_file,metadata_csum_seed,^resize_inode'
    v = {a: vorlage(a, d) for a in os.environ.get('ARTEN', ' '.join(arten)).split()}
    for a in 'ext2', 'ext3', 'ext4':
        if a in v:
            leer(v[a][0], a)
    zahl = collections.Counter()
    for i in range(start, start + n):
        random.seed(i)
        art = random.choice(list(v))
        orig, sek = v[art]
        b = bytearray(orig)
        for _ in range(random.choice((1, 1, 1, 2, 5))):
            o = random.choice(sek) * 512 + random.randrange(512)
            k = random.choice((1, 1, 4))
            b[o:o + k] = random.choice((bytes(k), random.randbytes(k), bytes([b[o] ^ 1 << random.randrange(8)]) + b[o + 1:o + k]))
        b = b[:len(orig)]
        open(P, 'wb').write(b)
        try:
            rc, aus = kern()
            if open(P, 'rb').read() != b:
                fehler(f'{art} {i}: ohne /F geschrieben', aus)
                continue
            zahl[art, 'ohne', rc] += 1
            r2, a2 = linux(art)
            if not rc and r2:
                zahl[art, 'nur das andere Programm', 0] += 1
                if os.environ.get('ALLES'):
                    fehler(f'{art} {i}: übersehen', aus + a2)
            rc, aus = kern('/F')
            zahl[art, '/F', rc] += 1
            if rc == 1:
                r1, a1 = kern()
                r2, a2 = linux(art)
                if r1 or r2:
                    fehler(f'{art} {i}: nach /F {r1}, {r2}', aus + '---\n' + a1 + '---\n' + a2)
        except (RuntimeError, subprocess.TimeoutExpired) as e:
            fehler(f'{art} {i}: abgestürzt', str(e))
    for k in sorted(zahl):
        print(*k, zahl[k])


try:
    if sys.argv[2] == 'anlegen':
        anlegen()
    else:
        schaden(int(sys.argv[3]), int(sys.argv[4]) if len(sys.argv) > 4 else 0)
finally:
    shutil.rmtree(T)
print('Fehler:', bad)
sys.exit(bad != 0)
