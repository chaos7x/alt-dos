#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""CONVERT in QEMU: Datenlaufwerke im Betrieb (primaer und logisch), C: beim naechsten Start,
danach startet AT-DOS davon; Strom weg beim Umschalten, auf C: (das setzt der Startcode im
Bootsektor fort) und auf D: (der Kernel); C: zurueck nach FAT. Inhalt vorher und nachher
vergleicht convhost.

  convboot.py bauverzeichnis convhost ART [-gross[=MB]] [qemu-Schalter]

-gross: stattdessen zwei halbvolle FAT32-Platten mit krummem Anfang, eine mit MBR, eine mit GPT;
ext verschiebt dort den Anfang der Partition. Mit -uefi muss C: FAT bleiben."""
import atexit, os, random, shutil, struct, subprocess, sys, time, uuid, zlib
from qemutty import Maschine, anschluss

bau, host, art, rest = sys.argv[1], sys.argv[2], sys.argv[3].upper(), sys.argv[4:]
ort = anschluss(rest)
gross = ([540 if x == '-gross' else int(x[7:]) for x in rest if x.startswith('-gross')] or [0])[0]
rest = [x for x in rest if not x.startswith('-gross')]
P = r'[A-Z]:\\>$'
J = r'\(J/N\)\? '
MB = 2048
TYP = {'FAT16': 6, 'FAT32': 0x0B, 'NTFS': 7, 'HPFS': 7}.get(art, 0x83)
hier = os.path.dirname(os.path.abspath(__file__))
os.environ.update(LC_ALL='C.UTF-8')
v = Maschine()
atexit.register(lambda: v.q.poll() is None and v.q.kill())
C, D = v.T + '/c.img', v.T + '/d.img'


def teile(img):
    """(Tabelle, Eintrag, Art, Anfang, Sektoren), auch logische"""
    t, ebr, first = [], 0, 0
    with open(img, 'rb') as f:
        while True:
            f.seek(ebr * 512)
            b, nxt = f.read(512), 0
            for k in range(446, 510, 16):
                typ, a, n = b[k + 4], *struct.unpack_from('<II', b, k + 8)
                if typ in (5, 15):
                    nxt = first + a
                elif typ:
                    t.append((ebr, k, typ, ebr + a, n))
            if not nxt:
                return t
            first, ebr = first or nxt, nxt


def raus(img, i):
    _, _, typ, a, n = teile(img)[i]
    p = f'{v.T}/teil'
    subprocess.run(['dd', f'if={img}', f'of={p}', 'bs=512', f'skip={a}', f'count={n}', 'conv=sparse', 'status=none'],
                   check=True)
    return p, typ, a


def liste(img, i):
    r = subprocess.run([host, raus(img, i)[0], '-liste'], capture_output=True, text=True, errors='replace').stdout
    z = [x.split(' ', 5) for x in r.split('\n')[1:] if x]
    # was AT-DOS selbst anfasst, zaehlt nicht
    return r.split('\n')[0], {x[5]: x[:4] for x in z if x[0] in 'DF' and x[5] not in ('lost+found', 'AUTOCONV.LST')}


def pruefe(img, i, soll, was, typ=None, fs=None):
    fs, typ = fs or art, typ or TYP
    p, ist, _ = raus(img, i)
    kopf, neu = liste(img, i)
    if ist != typ:
        v.fehler(f'{was}: Partitionstyp {ist:X}h')
    if ' ' + fs not in kopf and ' FAT' not in ' ' + fs:
        v.fehler(f'{was}: {kopf}')
    weg = [k for k in soll if soll[k][:3] != neu.get(k, [0] * 4)[:3] or abs(int(soll[k][3]) - int(neu[k][3])) > 1]
    if weg or len(neu) != len(soll):
        v.fehler(f'{was}: {len(soll)} -> {len(neu)} Eintraege, {[(k, soll[k], neu.get(k)) for k in weg[:3]]}')
    r = {'F': ['fsck.fat', '-n', p], 'E': ['e2fsck', '-fn', p], 'N': ['python3', hier + '/../tools/ntfsck.py', p],
         'H': ['python3', hier + '/../tools/hpfsck.py', p]}[fs[0]]
    r = subprocess.run(r, capture_output=True, text=True, errors='replace')
    if r.returncode:
        v.fehler(f'{was}: {(r.stdout + r.stderr)[-900:]}')


def an(bis, platten=(C, D), endet=False):
    k = []
    for i, p in enumerate(platten):
        a, b = ort(i)
        k += ['-drive', f'file={p},{a},format=raw', *b]
    v.at = 0
    for f in 'mon', 'log':
        if os.path.exists(f'{v.T}/{f}'):
            os.remove(f'{v.T}/{f}')
    v.start(*k, *rest, bis=bis)
    if endet:                           # -no-reboot: QEMU hoert beim Neustart auf
        v.wait(r'startet neu', 'Umwandeln beim Start', 90)
        v.q.wait(30)
    else:
        v.wait(P, 'Start', 60)


def aus():
    v.type('shutdown')
    v.keys('ret', 'j')
    try:
        v.q.wait(40)
    except subprocess.TimeoutExpired:
        v.fehler('endet nicht')
        v.q.kill()
        v.q.wait()


def cmd(line, want, sek=60):
    v.type(line)
    v.keys('ret')
    return v.wait(want, line, sek)


def strom(img, i, ziel):
    """umwandeln und mitten im Umschalten aufhoeren, wieder hinein damit"""
    p, _, a = raus(img, i)
    q = p + '2'
    for n in range(20):
        shutil.copy(p, q)
        r = subprocess.run([host, q, ziel, f'-hidden={a}'], capture_output=True, text=True, errors='replace').stdout
        w = int(r.split('gelesen, ')[1].split()[0])
        shutil.copy(p, q)
        subprocess.run([host, q, ziel, f'-hidden={a}', f'-stop={w - 40 - 20 * n},{n * 4 + 1}'], capture_output=True)
        with open(q, 'rb') as f:
            if f.read(11)[3:] == b'ATCONV  ' and struct.unpack('<I', f.read(9)[5:])[0] == 0:
                break
    else:
        v.fehler('keine Marke')
    subprocess.run(['dd', f'if={q}', f'of={img}', 'bs=512', f'seek={a}', 'conv=notrunc', 'status=none'], check=True)
    e = teile(img)[i]
    with open(img, 'r+b') as f:         # den Typ setzt AUTOCONV vor der Marke
        f.seek(e[0] * 512 + e[1] + 4)
        f.write(bytes([TYP]))


def ende():
    sys.exit(v.ende('CONVERT nach ' + art + (f', {gross} MB' if gross else '')))


def gpt_lesen(img):
    with open(img, 'rb') as f:
        f.seek(512)
        k = f.read(92)
        f.seek(1024)
        e = f.read(128 * 128)
        if zlib.crc32(e) != struct.unpack_from('<I', k, 88)[0] or \
           zlib.crc32(k[:16] + b'\0' * 4 + k[20:]) != struct.unpack_from('<I', k, 16)[0]:
            v.fehler('GPT: Pruefsumme')
    return str(uuid.UUID(bytes_le=e[:16])).upper(), *struct.unpack_from('<QQ', e, 32)


def grosse():
    anfang, n = 2048, gross * MB
    ganz = anfang + n + 4096
    p, src = v.T + '/p', v.T + '/gsrc'
    R = random.Random(9)
    menge = gross * 6 // 10
    for i in range(menge // 3):
        os.makedirs(f'{src}/Ordner {i // 40}', exist_ok=True)
        with open(f'{src}/Ordner {i // 40}/Datei {i}.dat', 'wb') as f:
            f.write(R.randbytes(R.randint(0, 6 << 20)))
    with open(p, 'wb') as f:
        f.truncate(n * 512)
    subprocess.run(['mkfs.fat', '-F32', '-a', '-s8', '-R33', '-h', str(anfang), p], check=True, capture_output=True)
    subprocess.run(['mcopy', '-i', p, '-s', '-m'] + [f'{src}/{x}' for x in os.listdir(src)] + ['::'], check=True)
    shutil.rmtree(src)
    r = subprocess.run([host, p, '-liste'], capture_output=True, text=True, errors='replace').stdout
    soll = {z[5]: z[:4] for z in (x.split(' ', 5) for x in r.split('\n')[1:] if x)}
    G = v.T + '/g.img'
    for img in D, G:
        with open(img, 'wb') as f:
            f.truncate(ganz * 512)
        subprocess.run(['dd', f'if={p}', f'of={img}', 'bs=1M', f'seek={anfang // MB}', 'conv=notrunc,sparse',
                        'status=none'], check=True)
    with open(D, 'r+b') as f:
        b = bytearray(512)
        struct.pack_into('<B3sB3sII', b, 446, 0, b'\x20\x21\0', 0x0C, b'\xfe\xff\xff', anfang, n)
        b[510:] = b'\x55\xaa'
        f.write(b)
    with open(G, 'r+b') as f:
        b = bytearray(512)
        struct.pack_into('<B3sB3sII', b, 446, 0, b'\0\2\0', 0xEE, b'\xff\xff\xff', 1, ganz - 1)
        b[510:] = b'\x55\xaa'
        f.write(b)
        e = bytearray(128 * 128)
        struct.pack_into('<16s16sQQ', e, 0, uuid.UUID('EBD0A0A2-B9E5-4433-87C0-68B6B72699C7').bytes_le,
                         uuid.uuid4().bytes_le, anfang, anfang + n - 1)
        g = uuid.uuid4().bytes_le
        for ich, andere, wo in (1, ganz - 1, 2), (ganz - 1, 1, ganz - 33):
            k = struct.pack('<8sIIIIQQQQ16sQIII', b'EFI PART', 0x10000, 92, 0, 0, ich, andere, 34, ganz - 34, g, wo,
                            128, 128, zlib.crc32(e))
            f.seek(ich * 512)
            f.write(k[:16] + struct.pack('<I', zlib.crc32(k)) + k[20:])
            f.seek(wo * 512)
            f.write(e)
    os.remove(p)
    an(r'E: FAT32', (C, D, G))
    for d in 'de':
        t0 = time.time()
        cmd(f'convert {d}: /fs:{art} /auto', r'Dateien und \d+ Verzeichnisse umgewandelt[^>]*\n' + P, 120)
        print(f'{d.upper()}: {len(soll)} Eintraege in {time.time() - t0:.1f} s')
        cmd(f'dir "{d}:\\ordner 0"', r'Bytes frei[^>]*\n' + P)
        cmd(f'copy c:\\cmd.exe {d}:\\neu.exe', r'1 Datei[^>]*\n' + P)
        cmd(f'del {d}:\\neu.exe', P)
    aus()
    pruefe(D, 0, soll, 'MBR')
    a = teile(D)[0][3:]
    t, x, y = gpt_lesen(G)
    print(f'MBR ab {a[0]}, GPT ab {x}')
    if (a[0] == anfang) == art.startswith('EXT') or a[0] != x or a[0] + a[1] != anfang + n or y != anfang + n - 1:
        v.fehler(f'Anfang: {a} {x} {y}')
    if t[:4] != ('0FC6' if art.startswith('EXT') else 'EBD0'):
        v.fehler('GPT: Art ' + t)
    with open(G, 'r+b') as f:           # fuer den Vergleich wie eine MBR-Platte
        b = bytearray(512)
        struct.pack_into('<B3sB3sII', b, 446, 0, bytes(3), TYP, bytes(3), x, y - x + 1)
        b[510:] = b'\x55\xaa'
        f.write(b)
    pruefe(G, 0, soll, 'GPT')
    ende()


shutil.copy(bau + '/atdos7-hd.img', C)
if gross:
    grosse()
if '-uefi' in rest:
    an(r'C: FAT16', (C,))
    cmd('convert c: /fs:' + art + ' /auto', r'startet der Rechner mit UEFI, es muß FAT bleiben\.\n' + P)
    cmd('echo C: /FS:' + art + '> autoconv.lst', P)
    aus()
    an(r'startet der Rechner mit UEFI, es muß FAT bleiben', (C,))
    aus()
    ende()
R = random.Random(5)
src = v.T + '/src'
for d in ('', '/VERZ', '/VERZ/Langer Ordner'):
    os.makedirs(src + d, exist_ok=True)
    for i in range(12):
        with open(f'{src}{d}/Datei {i}.txt', 'wb') as f:
            f.write(R.randbytes(R.choice([0, 200, 5000, R.randint(0, 900000)])))
teil = [(63, 40 * MB - 63), (40 * MB + 63, 38 * MB - 63)]
with open(D, 'wb') as f:
    b = bytearray(512)
    struct.pack_into('<B3sB3sII', b, 446, 0, b'\1\1\0', 6, bytes([15, 63, 80]), *teil[0])
    struct.pack_into('<B3sB3sII', b, 462, 0, b'\0\1\x51', 5, bytes([15, 63, 140]), 40 * MB, 38 * MB)
    b[510:] = b'\x55\xaa'
    f.write(b)
    f.seek(40 * MB * 512)
    b = bytearray(512)
    struct.pack_into('<B3sB3sII', b, 446, 0, b'\1\1\x51', 6, bytes([15, 63, 140]), 63, 38 * MB - 63)
    b[510:] = b'\x55\xaa'
    f.write(b)
    f.truncate(80 * MB * 512)
for (a, n), spc in zip(teil, (4, 2)):
    p = v.T + '/p'
    with open(p, 'wb') as f:
        f.truncate(n * 512)
    subprocess.run(['mkfs.fat', '-F16', '-s', str(spc), '-h', str(a), p], check=True, capture_output=True)
    subprocess.run(['mcopy', '-i', p, '-s', '-m'] + [f'{src}/{x}' for x in os.listdir(src)] + ['::'], check=True)
    subprocess.run(['dd', f'if={p}', f'of={D}', 'bs=512', f'seek={a}', 'conv=notrunc', 'status=none'], check=True)

d1, d2, D0 = liste(D, 0)[1], liste(D, 1)[1], D + '0'
shutil.copy(D, D0)
an(r'D: FAT16')
cmd('convert d: /fs:' + art, J)
v.keys('j')
t0 = time.time()
v.wait(r'\d+ Dateien und \d+ Verzeichnisse umgewandelt[^>]*\n' + P, 'D:')
if 'AUTOCONV.EXE' in open(v.T + '/log', 'rb').read().decode('cp437'):
    sys.exit(1)
print(f'D: in {time.time() - t0:.1f} s')
cmd('dir d:', r'Bytes frei[^>]*\n' + P)
cmd(f'convert e: /fs:{art} /auto', r'Dateien und \d+ Verzeichnisse umgewandelt[^>]*\n' + P)
cmd('dir e:\\verz', r'Bytes frei[^>]*\n' + P)
cmd('convert e: /fs:' + art, r'schon\.\n' + P)
cmd('mem', P)
aus()
pruefe(D, 0, d1, 'D:')
pruefe(D, 1, d2, 'E:')

c0 = liste(C, 0)[1]
shutil.copy(C, C + '0')
an(r'C: FAT16')
cmd('convert c: /fs:' + art, J)
v.keys('j')
v.wait(J, 'C: vormerken')
v.keys('j')
v.wait(r'beim nächsten Neustart umgewandelt\.\n' + P, 'C: vorgemerkt')
aus()
UM = r'Umwandeln beim Start: Laufwerk C:(.|\n)*?Verzeichnisse umgewandelt'
an(UM, endet=True)
an(rf'C: {art[:3]}')
cmd('dir c:', r'Bytes frei[^>]*\n' + P)
aus()
pruefe(C, 0, c0, 'C:')
an(rf'C: {art[:3]}')
cmd('chkdsk', r'(?i)keine Fehler[^>]*\n' + P)
aus()

shutil.copy(C + '0', C)
shutil.copy(D0, D)
strom(C, 0, art)
strom(D, 0, art)
an(rf'C: {art[:3]}(.|\n)*D: {art[:3]}')
cmd('dir d:\\verz', r'Bytes frei[^>]*\n' + P)
aus()
pruefe(C, 0, c0, 'C: nach Stromausfall')
pruefe(D, 0, d1, 'D: nach Stromausfall')
if art[:3] != 'FAT':
    an(rf'C: {art[:3]}')
    cmd('convert c: /fs:fat16 /auto', r'beim nächsten Neustart umgewandelt\.\n' + P)
    aus()
    an(UM, endet=True)
    an(r'C: FAT16')
    aus()
    pruefe(C, 0, c0, 'C: zurueck', 6, 'FAT16')
ende()
