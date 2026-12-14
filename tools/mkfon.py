#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# mkfon.py: eigene Rasterschrift R_TEST.FON fuer die Win16-Testreihe
# (R_TXT, docs/WIN16-TEST.md). Windows 3.1 und AT-DOS zeichnen damit
# dieselben Zeichenbilder, Text laesst sich also punktgenau vergleichen.
# Die Zeichen sind keine Buchstaben, sondern Muster aus dem Zeichencode
# (Rahmen, Stamm links, Bitmuster) - jedes Zeichen anders, Breiten
# verschieden. Format: NE-Bibliothek ohne Segmente mit FONTDIR und FONT
# (Windows 3.x .FNT Version 2.00), wie im Windows-3.1-SDK beschrieben.
#
# Aufruf: python3 tools/mkfon.py ziel.fon
import struct, sys

FIRST, LAST = 32, 255


class Font:
    def __init__(self, face, h, asc, ilead, elead, weight, fixed, wfun, bold=0, italic=0):
        self.face, self.h, self.asc, self.ilead, self.elead = face, h, asc, ilead, elead
        self.weight, self.fixed, self.wfun, self.bold, self.italic = weight, fixed, wfun, bold, italic

    def width(self, c):
        return self.wfun(c)

    def pixel(self, c, x, y):
        """Muster des Zeichens c: Stamm links, Grundlinie, Bits des Codes"""
        w = self.width(c)
        if c == 32 or c == 160:
            return 0
        top = self.ilead
        base = self.asc - 1                     # letzte Zeile ueber der Grundlinie
        if y < top or x >= w - 1:
            return 0                            # Abstand rechts, Akzentraum oben
        if x == 0 or (self.bold and x == 1):
            return 1 if y <= base + (c & 1) * (self.h - self.asc) else 0
        if y == base:
            return 1
        if y == top:
            return 1 if (c >> 1) & 1 else 0
        if y > base:                            # Unterlaenge bei ungeraden Codes
            return 1 if (c & 1) and x == w - 2 else 0
        k = (x + (y - top) * 3 + c) % 7
        return 1 if (c >> (k % 8)) & 1 and k < 4 else 0

    def fnt(self):
        n = LAST - FIRST + 1
        ws = [self.width(c) for c in range(FIRST, LAST + 1)]
        hdr = 118
        tab = (n + 1) * 4
        bits = bytearray()
        offs = []
        start = hdr + tab
        for i, c in enumerate(range(FIRST, LAST + 1)):
            w = ws[i]
            offs.append(start + len(bits))
            for col in range((w + 7) // 8):
                for y in range(self.h):
                    b = 0
                    for bx in range(8):
                        x = col * 8 + bx
                        if x < w and self.pixel(c, x, y):
                            b |= 0x80 >> bx
                    bits.append(b)
        offs.append(offs[0])                    # Schlusseintrag (Leerzeichen)
        ws.append(ws[0])
        face = self.face.encode() + b"\0"
        face_off = start + len(bits)
        size = face_off + len(face)
        avg = self.width(ord('x'))
        mx = max(ws)
        wbytes = sum((w + 7) // 8 for w in ws)
        wbytes += wbytes & 1
        cr = b"AT-DOS Testschrift (GPL-2.0-or-later)".ljust(60, b"\0")
        pts = round((self.h - self.ilead) * 72 / 96)
        pf = 0x30 if self.fixed else 0x21
        h = struct.pack("<HI60sHHHHHHHBBBHBHHBHHBBBBHIIIIB",
                        0x200, size, cr, 0, pts, 96, 96, self.asc, self.ilead, self.elead,
                        self.italic, 0, 0, self.weight, 0,
                        ws[0] if self.fixed else 0, self.h, pf, avg, mx,
                        FIRST, LAST, ord('?') - FIRST, 0, wbytes, 0, face_off, 0, start, 0)
        assert len(h) == hdr, len(h)
        t = b"".join(struct.pack("<HH", w, o) for w, o in zip(ws, offs))
        return h + t + bytes(bits) + face


def prop10(c):
    return 3 if c in (32, 160) else 2 + (c * 5) % 7


def prop16(c):
    return 4 if c in (32, 160) else 3 + (c * 5) % 9


FONTS = [
    Font("RTProp", 10, 8, 2, 1, 400, 0, prop10),
    Font("RTProp", 16, 13, 3, 1, 400, 0, prop16),
    Font("RTProp", 10, 8, 2, 1, 700, 0, lambda c: prop10(c) + 1, bold=1),
    Font("RTFix", 12, 10, 1, 0, 400, 1, lambda c: 7),
]


def fon(path):
    fnts = [f.fnt() for f in FONTS]
    # FONTDIR: Zahl, je Schrift Ordinal + FONTDIRENTRY (Kopf bis dfFace,
    # dfReserved) + Geraet + Gesicht
    fd = bytearray(struct.pack("<H", len(fnts)))
    for i, (f, b) in enumerate(zip(FONTS, fnts)):
        e = bytearray(b[:113])
        e[109:113] = b"\0\0\0\0"
        fd += struct.pack("<H", i + 1) + e + b"\0" + f.face.encode() + b"\0"
    sh = 4
    al = lambda x: (x + 15) & ~15
    ne = 0x80
    # NE-Tabellen
    rt = bytearray(struct.pack("<H", sh))
    nres = 2 + 1                                # Typen
    rt_len = 2 + 8 + 12 + 8 + 12 * len(fnts) + 2 + 8 + 1
    tabs_end = ne + 0x40 + rt_len
    resn = b"\x05RTEST\0\0\0"
    imp = b"\0"
    ent = b"\0\0"
    nrn_txt = b"FONTRES 100,96,96 : RTProp, RTFix"
    nrn = bytes([len(nrn_txt)]) + nrn_txt + b"\0\0\0"
    data_at = al(tabs_end + len(resn) + len(imp) + len(ent) + len(nrn) + 16)
    pos = data_at
    fd_pos = pos
    pos = al(pos + len(fd))
    f_pos = []
    for b in fnts:
        f_pos.append(pos)
        pos = al(pos + len(b))
    rt += struct.pack("<HHI", 0x8007, 1, 0)
    name_off = 2 + 8 + 12 + 8 + 12 * len(fnts) + 2
    rt += struct.pack("<HHHHI", fd_pos >> sh, al(len(fd)) >> sh, 0x0C50, name_off, 0)
    rt += struct.pack("<HHI", 0x8008, len(fnts), 0)
    for i, b in enumerate(fnts):
        rt += struct.pack("<HHHHI", f_pos[i] >> sh, al(len(b)) >> sh, 0x1C30, 0x8001 + i, 0)
    rt += b"\0\0"
    assert len(rt) == name_off
    rt += b"\x07FONTDIR" + b"\0"
    assert len(rt) == rt_len
    o = ne + 0x40 + len(rt)
    res_o = o; o += len(resn)
    mod_o = o
    imp_o = o; o += len(imp)
    ent_o = o; o += len(ent)
    nrn_o = o; o += len(nrn)
    hdr = bytearray(0x40)
    hdr[0:2] = b"NE"; hdr[2] = 5; hdr[3] = 10
    struct.pack_into("<HH", hdr, 4, ent_o - ne, len(ent))
    struct.pack_into("<H", hdr, 0x0C, 0x8000)
    struct.pack_into("<H", hdr, 0x20, len(nrn))
    struct.pack_into("<HHHHH", hdr, 0x22, 0x40, 0x40, res_o - ne, mod_o - ne, imp_o - ne)
    struct.pack_into("<I", hdr, 0x2C, nrn_o)
    struct.pack_into("<HH", hdr, 0x32, sh, 0)
    hdr[0x36] = 2
    struct.pack_into("<H", hdr, 0x3E, 0x030A)
    mz = bytearray(ne)
    mz[0:2] = b"MZ"
    struct.pack_into("<HHHHHHHH", mz, 2, ne % 512, 1, 0, 4, 0, 0xFFFF, 0, 0xB8)
    struct.pack_into("<H", mz, 0x18, 0x40)
    struct.pack_into("<I", mz, 0x3C, ne)
    out = bytearray(mz + hdr + rt + resn + imp + ent + nrn)
    out += b"\0" * (fd_pos - len(out)) + fd
    for p, b in zip(f_pos, fnts):
        out += b"\0" * (p - len(out)) + b
    out += b"\0" * (al(len(out)) - len(out))
    open(path, "wb").write(out)


if __name__ == "__main__":
    fon(sys.argv[1] if len(sys.argv) > 1 else "R_TEST.FON")
