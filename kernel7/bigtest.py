#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Grosse Platten in QEMU: ein Laufwerk quer ueber die Grenze der alten
IDE-Befehle (128 GB), mit -gpt eins hinter 2 TB in einer GUID-Tabelle.

  bigtest.py bauverzeichnis [-gpt] [-bus=...] [qemu-Schalter]

Geschrieben wird im laufenden System, geprueft mit mtools und fsck.fat. Die
Abbilder sind Dateien mit Loechern, sie brauchen kaum Platz."""
import atexit, os, random, shutil, struct, subprocess, sys, uuid, zlib
from qemutty import Maschine, anschluss

bau, rest = sys.argv[1], sys.argv[2:]
gpt = '-gpt' in rest
rest = [x for x in rest if x != '-gpt']
ort = anschluss(rest)
P = r'[A-Z]:\\>$'
env = dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C.UTF-8')
v = Maschine()
atexit.register(lambda: v.q.poll() is None and v.q.kill())
C, D = v.T + '/c.img', v.T + '/d.img'
# die Grenze liegt mitten in der Probedatei
if gpt:
    PLATTE, START = 3 << 31, (1 << 32) + 2048
else:
    PLATTE, START = 300 << 21, (1 << 28) - 24000
LANG = 1 << 21                          # 1 GB
EFI = (2048, 100 << 11)
probe = random.Random(5).randbytes(30 << 20)


def mt(*a, ein=None):
    return subprocess.run(a, env=env, input=ein, capture_output=True)


def tabelle():
    if not gpt:
        b = bytearray(512)
        struct.pack_into('<B3sB3sII', b, 446, 0, b'\xfe\xff\xff', 0x0C, b'\xfe\xff\xff', START, LANG)
        b[510:] = b'\x55\xaa'
        return [(0, bytes(b))]
    b = bytearray(512)
    struct.pack_into('<B3sB3sII', b, 446, 0, b'\0\2\0', 0xEE, b'\xff\xff\xff', 1, 0xFFFFFFFF)
    b[510:] = b'\x55\xaa'
    e = bytearray(128 * 128)
    for i, (art, a, n) in enumerate([
            ('C12A7328-F81F-11D2-BA4B-00A0C93EC93B', *EFI),
            ('EBD0A0A2-B9E5-4433-87C0-68B6B72699C7', START, LANG)]):
        struct.pack_into('<16s16sQQ', e, i * 128, uuid.UUID(art).bytes_le,
                         uuid.uuid4().bytes_le, a, a + n - 1)
    g = uuid.uuid4().bytes_le

    def kopf(ich, andere, wo):
        k = struct.pack('<8sIIIIQQQQ16sQIII', b'EFI PART', 0x10000, 92, 0, 0, ich, andere,
                        34, PLATTE - 34, g, wo, 128, 128, zlib.crc32(e))
        return k[:16] + struct.pack('<I', zlib.crc32(k)) + k[20:]
    return [(0, bytes(b)), (1, kopf(1, PLATTE - 1, 2)), (2, bytes(e)),
            (PLATTE - 33, bytes(e)), (PLATTE - 1, kopf(PLATTE - 1, 1, PLATTE - 33))]


def platte():
    with open(D, 'wb') as f:
        f.truncate(PLATTE * 512)
        for at, d in tabelle():
            f.seek(at * 512)
            f.write(d)
    if gpt:
        r = mt('mformat', '-i', f'{D}@@{EFI[0] * 512}', '-T', str(EFI[1]), '-h', '255', '-s', '63', '-v', 'EFI', '::')
        if r.returncode:
            sys.exit(r.stderr.decode())


def an(bis):
    k = []
    for i, p in enumerate((C, D)):
        a, b = ort(i)
        k += ['-drive', f'file={p},{a},format=raw', *b]
    v.at = 0
    for f in 'mon', 'log':
        if os.path.exists(f'{v.T}/{f}'):
            os.remove(f'{v.T}/{f}')
    v.start(*k, *rest, bis=bis)
    v.wait(P, 'Start', 60)


def aus():
    v.type('shutdown')
    v.keys('ret', 'j')
    try:
        v.q.wait(60)
    except subprocess.TimeoutExpired:
        v.fehler('endet nicht')
        v.q.kill()
        v.q.wait()


def cmd(line, want, sek=60):
    v.type(line)
    v.keys('ret')
    return v.wait(want, line, sek)


def teil():
    """die Partition als eigene Datei, ohne die leeren Stellen"""
    p = v.T + '/p'
    with open(D, 'rb') as f, open(p, 'wb') as g:
        g.truncate(LANG * 512)
        for i in range(0, LANG * 512, 1 << 20):
            f.seek(START * 512 + i)
            b = f.read(1 << 20)
            if b.count(0) != len(b):
                g.seek(i)
                g.write(b)
    return p


shutil.copy(bau + '/atdos7-hd.img', C)
platte()
gb = PLATTE >> 11
if gpt:                                 # ohne Dateisystem kein Buchstabe
    p = v.T + '/p'
    with open(p, 'wb') as f:
        f.truncate(LANG * 512)
    subprocess.run(['mkfs.fat', '-F', '32', '-n', 'WEIT', p], check=True, capture_output=True)
    with open(p, 'rb') as f, open(D, 'r+b') as g:
        g.seek(START * 512)
        g.write(f.read(4 << 20))
    an(r'%d MB(.|\n)*D: FAT32, 10\d\d MB[^\n]*WEIT' % gb)
    if 'EFI' in v.text():
        v.fehler('die EFI-Systempartition hat einen Buchstaben')
else:
    an(r'%d MB(.|\n)*D: nicht formatiert, 1024 MB' % gb)
    cmd('format d: /q /v:weit', r'\(J/N\)\? ')
    v.keys('j')
    v.wait(r'\(FAT32\)(.|\n)*?' + P, 'FORMAT', 60)
aus()

# eine Datei quer ueber die Grenze: kopieren, vergleichen
r = mt('mcopy', '-i', teil(), '-', '::PROBE.BIN', ein=probe)
if r.returncode:
    v.fehler('mcopy: ' + r.stderr.decode())
with open(v.T + '/p', 'rb') as f, open(D, 'r+b') as g:
    for i in range(0, 64 << 20, 1 << 20):
        g.seek(START * 512 + i)
        g.write(f.read(1 << 20))
if gpt:                                 # vordere Tabelle kaputt: es gilt die hintere
    with open(D, 'r+b') as f:
        f.seek(2 * 512 + 40)
        f.write(b'KAPUTT')
an(r'D: FAT32, 10\d\d MB[^\n]*WEIT')
cmd('copy d:\\probe.bin d:\\zwei.bin', r'1 Datei[^>]*\n' + P, 120)
cmd('fc /b d:\\probe.bin d:\\zwei.bin', r'[Kk]eine Unterschiede[^>]*\n' + P, 120)
cmd('md d:\\neu', P)
cmd('copy c:\\cmd.exe d:\\neu', r'1 Datei[^>]*\n' + P)
cmd('chkdsk d:', r'Keine Fehler[^>]*\n' + P, 120)
aus()
p = teil()
r = subprocess.run(['fsck.fat', '-n', p], capture_output=True, text=True, errors='replace')
if r.returncode:
    v.fehler('fsck.fat: ' + r.stdout[:900])
for n in 'PROBE', 'ZWEI':
    if mt('mtype', '-i', p, f'::{n}.BIN').stdout != probe:
        v.fehler(n + '.BIN ist anders')
sys.exit(v.ende('Große Platte'))
