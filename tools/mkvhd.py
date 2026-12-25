#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""mkvhd.py - Rohabbild -> dynamische VHD (Virtual PC/Hyper-V, Format 1.0)

  mkvhd.py roh.img ziel.vhd --chs C,H,S

Aufbau nach der VHD-Spezifikation von Microsoft (Virtual Hard Disk Image
Format Specification 1.0): Kopie der Fusszeile, dynamischer Kopf
("cxsparse"), Blocktabelle (BAT), Bloecke zu 2 MB mit vorangestellter
Sektor-Bitmap, Fusszeile am Ende. Nur Bloecke mit Daten (nicht nur
Nullen) kommen in die Datei - eine 600-MB-Platte mit wenigen MB Inhalt
bleibt klein. Die Geometrie steht in der Fusszeile (86Box, VirtualBox
und Hyper-V nehmen sie von dort); die Groesse des Rohabbilds muss
C * H * S * 512 sein, damit Partitionstabelle und Fusszeile passen.
Zeitstempel und Kennung leiten sich aus dem Inhalt ab: gleiches Abbild,
gleiche VHD (SOURCE_DATE_EPOCH setzt den Zeitstempel).
"""
import hashlib, os, struct, sys

BLOCK = 2 * 1024 * 1024
SPB = BLOCK // 512                      # Sektoren je Block
BMP = 512                               # Sektor-Bitmap je Block (4096 Bit)
VHD_EPOCH = 946684800                   # 1.1.2000 0:00 UTC


def csum(b):
    return (~sum(b)) & 0xFFFFFFFF


def footer(size, chs, stamp, uid):
    f = bytearray(512)
    struct.pack_into('>8sIIQI4sI4sQQHBBII16sB', f, 0,
                     b'conectix', 2, 0x00010000, 512, stamp,
                     b'atds', 0x00060006, b'Wi2k', size, size,
                     chs[0], chs[1], chs[2], 3, 0, uid, 0)
    struct.pack_into('>I', f, 64, csum(f))
    return bytes(f)


def dynheader(nblk):
    h = bytearray(1024)
    struct.pack_into('>8sQQIII', h, 0, b'cxsparse', 0xFFFFFFFFFFFFFFFF,
                     1536, 0x00010000, nblk, BLOCK)
    struct.pack_into('>I', h, 36, csum(h))
    return bytes(h)


def main():
    a = sys.argv[1:]
    if len(a) != 4 or a[2] != '--chs':
        sys.exit(__doc__)
    src, dst = a[0], a[1]
    chs = [int(x) for x in a[3].split(',')]
    size = os.path.getsize(src)
    if size != chs[0] * chs[1] * chs[2] * 512 or chs[0] > 65535 or \
            chs[1] > 255 or chs[2] > 255:
        sys.exit('mkvhd: Groesse passt nicht zur Geometrie %s' % a[3])
    nblk = (size + BLOCK - 1) // BLOCK
    batsz = (nblk * 4 + 511) // 512 * 512
    bat = [0xFFFFFFFF] * nblk
    h = hashlib.sha256()
    data = []
    off = (1536 + batsz) // 512         # Sektor des naechsten Blocks
    with open(src, 'rb') as f:
        for i in range(nblk):
            b = f.read(BLOCK)
            h.update(b)
            if b.count(0) == len(b):
                continue
            bat[i] = off
            data.append(b.ljust(BLOCK, b'\0'))
            off += (BMP + BLOCK) // 512
    d = h.digest()
    stamp = int(os.environ.get('SOURCE_DATE_EPOCH', '0')) or \
        VHD_EPOCH + int.from_bytes(d[:3], 'big')
    ft = footer(size, chs, max(0, stamp - VHD_EPOCH), d[:16])
    with open(dst, 'wb') as o:
        o.write(ft)
        o.write(dynheader(nblk))
        o.write(struct.pack('>%dI' % nblk, *bat).ljust(batsz, b'\xFF'))
        for b in data:
            o.write(b'\xFF' * BMP)
            o.write(b)
        o.write(ft)
    print('  %s: %d MB, %d/%d Bloecke belegt, %d KB' %
          (os.path.basename(dst), size >> 20, len(data), nblk,
           os.path.getsize(dst) >> 10))


if __name__ == '__main__':
    main()
