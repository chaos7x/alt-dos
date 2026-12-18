#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
mkavi.py - Test-AVI fuer MCI avivideo (docs/MULTIMEDIA.md Stufe 4)

Erzeugt ein kleines AVI aus eigenem Bild und Ton: 160x120, 8 Bit mit
Palette, 15 Bilder/s, 90 Bilder; ein Quadrat springt ueber einen
Verlauf, unten zaehlt ein Balken die Sekunden. Bild als MS Video 1
(CRAM, alle drei Blockarten und Uebernehmen unveraenderter Bloecke,
Schluesselbild jede Sekunde) oder mit --rle als RLE8 (Schluesselbild
jede Sekunde, dazwischen nur geaenderte Zeilen). Ton PCM 11025 Hz,
8 Bit, mono: 2 s 440 Hz, 2 s 660 Hz, 2 s 880 Hz - so hoert man, ob
Bild und Ton zusammenpassen. Je Bild ein Tonstueck vor dem Bild, idx1.

Aufruf: mkavi.py [--rle] ziel.avi
"""
import math
import struct
import sys

W, H, FPS, NF, RATE = 160, 120, 15, 90, 11025


def palette():
    p = []
    for i in range(64):                         # 0..63 Verlauf blau
        p.append((i * 2, i * 3, 64 + i * 3))
    for i in range(64):                         # 64..127 Verlauf rot
        p.append((128 + i * 2, 32 + i, 16))
    fix = [(0, 0, 0), (255, 255, 255), (255, 255, 0), (0, 255, 0), (255, 0, 255),
           (0, 255, 255), (255, 128, 0), (128, 128, 128)]
    p += fix                                    # 128..135
    while len(p) < 256:
        p.append((0, 0, 0))
    return p


def frame(n):
    """Bild n, Zeile 0 oben"""
    img = [[(x // 8) * 2 + (y // 30) for x in range(W)] for y in range(H)]
    t = n / FPS
    x0 = int(abs(math.sin(t * 1.3)) * (W - 32))
    y0 = int(abs(math.sin(t * 2.1)) * (H - 48))
    for y in range(y0, y0 + 32):
        for x in range(x0, x0 + 32):
            img[y][x] = 64 + ((x - x0) // 4) * 6 + (y - y0) // 8  # 2 Farben je Block
    for x in range(4, 4 + (n % FPS + 1) * 8):  # Balken: Bild in der Sekunde
        for y in range(H - 10, H - 4):
            img[y][x] = 130 + n // FPS
    return img


def bottom_up(img):
    return img[::-1]


# ---- MS Video 1, 8 Bit ----------------------------------------------------
def cram_block(px):
    """px: 16 Werte, Blockzeilen von unten, je links nach rechts"""
    cols = sorted(set(px))
    if len(cols) == 1:
        return bytes([cols[0], 0x80])
    if len(cols) == 2:
        c0, c1 = cols
        fl = sum(1 << i for i, v in enumerate(px) if v == c0)
        if fl & 0x8000:                         # Bit 15 frei halten
            c0, c1 = c1, c0
            fl ^= 0xFFFF
        return struct.pack('<HBB', fl, c0, c1)
    # acht Farben: je Viertel zwei (die haeufigsten, Rest auf die naehere Nummer)
    c = [0] * 8
    fl = 0
    for q in range(4):
        qy, qx = (q >> 1) * 2, (q & 1) * 2
        idx = [(qy + dy) * 4 + qx + dx for dy in range(2) for dx in range(2)]
        vals = [px[i] for i in idx]
        top = sorted(set(vals), key=lambda v: -vals.count(v))[:2]
        if len(top) == 1:
            top.append(top[0])
        # Bit 12 (Punkt 0/3) und 15 (Punkt 3/3) muessen 1 sein (zweites
        # Byte >= 90h): oben die Farbe dieser Punkte zuerst
        if q == 2 and px[12] in top:
            top.sort(key=lambda v: v != px[12])
        if q == 3 and px[15] in top:
            top.sort(key=lambda v: v != px[15])
        c[q * 2], c[q * 2 + 1] = top
        for i in idx:
            v = px[i]
            first = v == top[0] or (v != top[1] and abs(v - top[0]) <= abs(v - top[1]))
            if first:
                fl |= 1 << i
    fl |= 0x9000
    return struct.pack('<H', fl) + bytes(c)


def cram_frame(cur, prev, key):
    out = bytearray()
    skip = 0

    def flush():
        nonlocal skip
        while skip:
            n = min(skip, 0x3FF)
            out.extend(bytes([n & 0xFF, 0x84 + (n >> 8)]))
            skip -= n
    for by in range(H // 4):
        for bx in range(W // 4):
            px = [cur[by * 4 + py][bx * 4 + p] for py in range(4) for p in range(4)]
            if not key and prev is not None:
                old = [prev[by * 4 + py][bx * 4 + p] for py in range(4) for p in range(4)]
                if old == px:
                    skip += 1
                    continue
            flush()
            out.extend(cram_block(px))
    flush()
    return bytes(out)


# ---- RLE8 --------------------------------------------------------------------
def rle_row(r):
    out = bytearray()
    x = 0
    while x < len(r):
        n = 1
        while x + n < len(r) and r[x + n] == r[x] and n < 255:
            n += 1
        out.extend(bytes([n, r[x]]))
        x += n
    return out


def rle_frame(cur, prev, key):
    out = bytearray()
    y = 0
    skipped = 0
    while y < H:
        if not key and prev is not None and cur[y] == prev[y]:
            skipped += 1
            y += 1
            continue
        if skipped:
            while skipped:
                n = min(skipped, 255)
                out.extend(bytes([0, 2, 0, n]))  # Sprung: x 0, y n
                skipped -= n
        out.extend(rle_row(cur[y]))
        out.extend(b'\0\0')                     # Zeilenende
        y += 1
    out.extend(b'\0\1')                         # Bildende
    return bytes(out)


def chunk(fcc, data):
    return fcc + struct.pack('<I', len(data)) + data + (b'\0' if len(data) & 1 else b'')


def lst(typ, data):
    return b'LIST' + struct.pack('<I', len(data) + 4) + typ + data


def main():
    a = sys.argv[1:]
    rle = '--rle' in a
    a = [x for x in a if x != '--rle']
    if len(a) != 1:
        sys.exit(__doc__)
    pal = palette()
    spf = RATE // FPS
    frames, prev = [], None
    for n in range(NF):
        cur = bottom_up(frame(n))
        key = n % FPS == 0
        d = rle_frame(cur, prev, key) if rle else cram_frame(cur, prev, key)
        frames.append((d, key))
        prev = cur
    audio = []
    for n in range(NF):
        f = 440 if n < 30 else 660 if n < 60 else 880
        audio.append(bytes(int(128 + 60 * math.sin(2 * math.pi * f * (n * spf + i) / RATE))
                           for i in range(spf)))
    comp = b'\x01\0\0\0' if rle else b'CRAM'
    bih = struct.pack('<IiiHH4sIiiII', 40, W, H, 1, 8, comp, W * H, 0, 0, 256, 0)
    bih += b''.join(bytes([b, g, r, 0]) for r, g, b in pal)
    maxv = max(len(d) for d, k in frames)
    vstrh = struct.pack('<4s4sIHHIIIIIIIIhhhh', b'vids', b'mrle' if rle else b'msvc', 0, 0, 0, 0,
                        1, FPS, 0, NF, maxv, 0xFFFFFFFF, 0, 0, 0, W, H)
    astrh = struct.pack('<4s4sIHHIIIIIIIIhhhh', b'auds', b'\0\0\0\0', 0, 0, 0, 0,
                        1, RATE, 0, spf * NF, RATE, 0xFFFFFFFF, 1, 0, 0, 0, 0)
    wf = struct.pack('<HHIIHH', 1, 1, RATE, RATE, 1, 8)
    avih = struct.pack('<IIIIIIIIII16x', 1000000 // FPS, 0, 0, 0x10, NF, 0, 2, 0, W, H)
    hdrl = lst(b'hdrl', chunk(b'avih', avih) +
               lst(b'strl', chunk(b'strh', vstrh) + chunk(b'strf', bih)) +
               lst(b'strl', chunk(b'strh', astrh) + chunk(b'strf', wf)))
    movi = bytearray()
    idx = bytearray()
    for n in range(NF):
        for fcc, data, fl in ((b'01wb', audio[n], 0x10), (b'00dc', frames[n][0], 0x10 if frames[n][1] else 0)):
            idx.extend(struct.pack('<4sIII', fcc, fl, 4 + len(movi), len(data)))
            movi.extend(chunk(fcc, data))
    body = b'AVI ' + hdrl + lst(b'movi', bytes(movi)) + chunk(b'idx1', bytes(idx))
    open(a[0], 'wb').write(b'RIFF' + struct.pack('<I', len(body)) + body)


if __name__ == '__main__':
    main()
