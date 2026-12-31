# SPDX-License-Identifier: GPL-2.0-or-later
"""Pruefdateien, die ffmpeg nicht schreibt (oldvid.sh): Video 1 mit 8 Bit, RLE4,
Farbtabelle, die sich im Film aendert ("00pc"), Cinepak ohne Index."""
import random, struct, sys, os
T = sys.argv[1]
random.seed(5)
def chunk(k, d): return k + struct.pack('<I', len(d)) + d + b'\0' * (len(d) & 1)
def lst(k, d): return chunk(b'LIST', k + d)
def avi(name, w, h, bpp, comp, pal, frames, idx=True):
    """frames: Liste (Kennung, Daten, Schalter)"""
    n = sum(f[0] != b'00pc' for f in frames)
    bih = struct.pack('<IiiHHIIiiII', 40, w, h, 1, bpp, comp, 0, 0, 0, len(pal), 0)
    bih += b''.join(struct.pack('BBBB', b, g, r, 0) for r, g, b in pal)
    strh = struct.pack('<4s4sIHHIIIIIIIIHHHH', b'vids', b'\0' * 4, 0, 0, 0, 0, 1, 15, 0, n, 65536, 0, 0, 0, 0, w, h)
    avih = struct.pack('<14I', 66666, 0, 0, 0x10, n, 0, 1, 65536, w, h, 0, 0, 0, 0)
    movi, ix, o = b'', b'', 4
    for k, d, fl in frames:
        ix += k + struct.pack('<III', fl, o, len(d))
        c = chunk(k, d)
        movi += c
        o += len(c)
    d = lst(b'hdrl', chunk(b'avih', avih) + lst(b'strl', chunk(b'strh', strh) + chunk(b'strf', bih)))
    d += lst(b'movi', movi) + (chunk(b'idx1', ix) if idx else b'')
    open(os.path.join(T, name), 'wb').write(chunk(b'RIFF', b'AVI ' + d))
def rpal(n): return [tuple(random.randrange(256) for _ in 'rgb') for _ in range(n)]
rb = lambda n: bytes(random.randrange(256) for _ in range(n))
# Video 1, 8 Bit: alle Blockarten
fr = []
for f in range(60):
    d, k = b'', 0
    while k < 40 * 30:
        c = 1 if f == 0 else random.randrange(6)
        if f and c == 0:
            s = min(random.randrange(1, 700), 40 * 30 - k)
            d += bytes([s & 255, 0x84 + (s >> 8)])
            k += s
            continue
        d += [lambda: bytes([random.randrange(256), random.randrange(0x80)]) + rb(2),
              lambda: bytes([random.randrange(256), random.randrange(0x90, 256)]) + rb(8),
              lambda: bytes([random.randrange(256), random.randrange(0x80, 0x84)])][c % 3]()
        k += 1
    fr.append((b'00dc', d + b'\0\0', 0 if f else 16))
avi('cram8.avi', 160, 120, 8, 0x4D415243, rpal(256), fr)
# RLE4
def rle4(w, h, full):
    d = b''
    for y in range(h):
        x = 0
        while x < w:
            c = random.randrange(3)
            n = min(random.randrange(3, 40), w - x)
            if c == 0 and n >= 3:
                d += bytes([0, n]) + rb((n + 1) // 2)
                d += b'\0' * ((n + 1) // 2 & 1)
            elif c == 1 and not full:
                d += bytes([0, 2, n, 0])
            else:
                d += bytes([n, random.randrange(256)])
            x += n
        d += b'\0\0'
    return d + b'\0\1'
avi('rle4.avi', 120, 90, 4, 2, rpal(16), [(b'00dc', rle4(120, 90, not f), 0 if f else 16) for f in range(50)])
# 8 Bit mit wechselnder Farbtabelle
fr = []
img = bytes((x * 3 + y * 5) & 255 for y in range(60) for x in range(80))
for f in range(300):
    if f % 40 == 7:
        fr.append((b'00pc', struct.pack('<BBH', 0, 0, 0) + b''.join(bytes(c) + b'\0' for c in rpal(256)), 0x100))
    fr.append((b'00db', bytes((v + f) & 255 for v in img), 16))
avi('palette.avi', 80, 60, 8, 0, rpal(256), fr)
avi('raw32.avi', 100, 80, 32, 0, [], [(b'00db', b''.join(bytes((x + f & 255, y * 3 & 255, x * y & 255, 0))
    for y in range(80) for x in range(100)), 16) for f in range(30)])
for n in ('cvid', 'cram16'):
    d = open(os.path.join(T, n + '.avi'), 'rb').read()
    open(os.path.join(T, n + '-ohneidx.avi'), 'wb').write(d[:d.rindex(b'idx1')])
