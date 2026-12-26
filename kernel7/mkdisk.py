#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Testplatten fuer TEST=DISK (prog/dtest.c), gefuellt von mtools/mkfs.fat.

  mkdisk.py atdos7-hd.img ziel     -> ziel/d0.img (Startplatte) und
                                      ziel/d1.img (FAT12, logisch FAT32, FAT16),
                                      mittel.bin fuer shelltest.py

Startplatte: Dateien zerstueckelt, Verzeichnis mit 303 Eintraegen, lange Namen.
C:\\LISTE.TXT nennt Pfad, Groesse und CRC-32 aller Dateien."""
import os, random, struct, subprocess, sys, zlib

src, out = sys.argv[1:3]
os.makedirs(out, exist_ok=True)
env = dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C.UTF-8')
rnd = random.Random(7)
liste = []
tmp = os.path.join(out, 'tmp')


def run(*a):
    subprocess.run(a, check=True, env=env, stdout=subprocess.DEVNULL)


def put(img, letter, path, data):
    with open(tmp, 'wb') as f:
        f.write(data)
    run('mcopy', '-o', '-i', img, tmp, '::' + path)
    if letter:
        liste.append(f'{letter}:\\{path.replace("/", chr(92))}\t{len(data)}\t'
                     f'{zlib.crc32(data):08x}\n')
        if letter == 'C' and path.startswith('mittel'):
            os.replace(tmp, os.path.join(out, 'mittel.bin'))


def fill(img, letter, big):
    # Luecken: 40 kleine Dateien, jede zweite wieder weg
    for i in range(40):
        put(img, None, f'L{i}', rnd.randbytes(9000))
    run('mdel', '-i', img, *[f'::L{i}' for i in range(0, 40, 2)])
    put(img, letter, 'GROSS.BIN', rnd.randbytes(big))
    put(img, letter, 'mittel mit langem Namen.dat',
        b''.join(b'Zeile %d %d\r\n' % (i, rnd.random() * 1e9)
                 for i in range(3000)))
    for n in (0, 1, 511, 512, 4095, 4096, 4097):
        put(img, letter, f'G{n}.BIN', rnd.randbytes(n))
    run('mmd', '-i', img, '::Ünter Ordner', '::Ünter Ordner/zwei')
    put(img, letter, 'Ünter Ordner/zwei/Größe €uro.txt', b'Hallo\r\n' * 100)


def part(img, start, count):
    p = os.path.join(out, 'part.img')
    with open(img, 'rb') as f, open(p, 'wb') as g:
        f.seek(start * 512)
        g.write(f.read(count * 512))
    return p


d0 = os.path.join(out, 'd0.img')
data = bytearray(open(src, 'rb').read())
start, count = struct.unpack_from('<II', data, 0x1BE + 8)
p = part(src, start, count)
for f in ('DTEST.EXE', 'WTEST.EXE'):
    run('mcopy', '-i', p, os.path.join(os.path.dirname(src),
                                 f.lower().replace('.exe', '.elf')), '::' + f)
fill(p, 'C', 5000000)
run('mmd', '-i', p, '::UNTER')
many = os.path.join(out, 'viele')
os.makedirs(many, exist_ok=True)
for i in range(302):
    open(os.path.join(many, f'Eintrag Nummer {i}.txt'), 'w').write(str(i))
run('mcopy', '-i', p, *[os.path.join(many, f) for f in sorted(os.listdir(many))],
    '::UNTER')
put(p, 'C', 'UNTER/Ein langer Name mit Umlauten äöüß.txt', b'da')
run('mdel', '-i', p, '::UNTER/Eintrag Nummer 0.txt')
run('mcopy', '-i', p, os.path.join(many, 'Eintrag Nummer 0.txt'), '::UNTER')

# zweite Platte: 1 primaere (FAT12, 8 MB), erweiterte mit FAT32 (64 MB,
# 512-Byte-Cluster) und FAT16 (20 MB)
d1 = os.path.join(out, 'd1.img')
SP = 63
sizes = [(8 << 11, 12, 1, []), (40 << 11, 32, 0x0B, ['-s', '1']),
         (20 << 11, 16, 0x06, ['-s', '4'])]
total = SP + sum(s + SP for s, *_ in sizes) + 100
total += -total % (16 * 63)
disk = bytearray(total * 512)


def entry(at, typ, start, n):
    struct.pack_into('<B3sB3sII', disk, at, 0, b'\xfe\xff\xff', typ,
                     b'\xfe\xff\xff', start, n)


pos = SP
entry(0x1BE, sizes[0][2], pos, sizes[0][0])
ext = pos + sizes[0][0]
entry(0x1CE, 0x0F, ext, total - ext)
disk[510:512] = b'\x55\xaa'
for i, (n, fat, typ, opt) in enumerate(sizes):
    if i:
        ebr = pos
        entry(ebr * 512 + 0x1BE, typ, SP, n)
        disk[ebr * 512 + 510:ebr * 512 + 512] = b'\x55\xaa'
        nxt = ebr + SP + n
        if i + 1 < len(sizes):
            entry(ebr * 512 + 0x1CE, 5, nxt - ext, sizes[i + 1][0] + SP)
        pos = ebr + SP
    q = os.path.join(out, 'q.img')
    open(q, 'wb').truncate(n * 512)
    run('mkfs.fat', '-F', str(fat), '-n', f'FAT{fat}', *opt, q)
    fill(q, 'DEF'[i], 700000 if fat == 12 else 3000000)
    run('fsck.fat', '-n', q)
    disk[pos * 512:(pos + n) * 512] = open(q, 'rb').read()
    pos += n
open(d1, 'wb').write(disk)

with open(tmp, 'w', encoding='utf-8', newline='') as f:
    f.writelines(liste)
run('mcopy', '-o', '-i', p, tmp, '::LISTE.TXT')
data[start * 512:(start + count) * 512] = open(p, 'rb').read()
open(d0, 'wb').write(data)
for f in ('tmp', 'part.img', 'q.img'):
    os.remove(os.path.join(out, f))
