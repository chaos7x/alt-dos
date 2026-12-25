#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""WIN16.DLL aus GUI.EXE herausteilen (docs/GUI-WIN16.md "WIN16.DLL")

    w16split.py class DATEI.o ...       ferne Daten in die Klasse W16_DATA
    w16split.py split BUILD ERLAUBT     BUILD/gui.exe teilen -> BUILD/win16.dll

GUI.EXE und die Win16-Schicht werden in einem Lauf gelinkt (gemeinsame
DGROUP, direkte Aufrufe, Quellen bleiben, wo sie sind). `split` nimmt danach
die Segmente der Klassen W16CODE und W16_DATA heraus: in GUI.EXE bleiben
leere Plaetze (keine Dateistelle, 1 Byte), WIN16.DLL ist eine NE-Datei mit
derselben Segmenttabelle und Inhalt nur in diesen Segmenten. gui/w16ldr.c
(w16_need) fuellt die Plaetze beim ersten Win16-Programm. Beide Dateien
bekommen dieselbe Kennung (CRC-32 des ungeteilten Programms) im NE-Kopf + 8.

Geprueft wird die Grenze: aus den Segmenten von GUI.EXE duerfen Relokationen
nur auf die Funktionen in ERLAUBT (gui/win16.txt) zeigen, auf ferne Daten von
WIN16.DLL gar nicht.
"""
import re
import struct
import sys
import zlib

NL_POS = 0x34           # wie tools/nls.py


def klasse(files):
    """OMF: Klassenname FAR_DATA -> W16_DATA in den LNAMES (gleich lang;
    -nc= von wcc nennt nur die Klasse des Codes um)"""
    for f in files:
        d, p, n = bytearray(open(f, 'rb').read()), 0, 0
        while p < len(d):
            t, l = d[p], struct.unpack_from('<H', d, p + 1)[0]
            if t in (0x96, 0x97):
                q, e = p + 3, p + 2 + l
                while q < e:
                    if d[q + 1:q + 1 + d[q]] == b'FAR_DATA':
                        d[q + 1:q + 9] = b'W16_DATA'
                        n += 1
                    q += 1 + d[q]
                d[e] = -sum(d[p:e]) & 0xFF              # Pruefsumme
            p += 3 + l
        open(f, 'wb').write(d)


def karte(mapfile):
    """-> {Segment: Klasse}, {(Segment, Stelle): Name}"""
    seg, sym = {}, {}
    for l in open(mapfile, errors='replace'):
        m = re.match(r'(\S+)\s+(\S+)\s+(\S+)\s+([0-9a-f]{4}):([0-9a-f]{4})\s+([0-9a-f]{8})\s*$', l)
        if m:
            seg.setdefault(int(m[4], 16), set()).add(m[2])
            continue
        m = re.match(r'([0-9a-f]{4}):([0-9a-f]{4})[*+s]?\s+(\S+)\s*$', l)
        if m:
            sym.setdefault((int(m[1], 16), int(m[2], 16)), m[3])
    return seg, sym


def texte(d):
    """Sprachteile (nls.py ne) -> [(Kuerzel, [(Segment, Eintrag)])]"""
    if d[NL_POS:NL_POS + 2] != b'NL':
        return []
    n, pos = struct.unpack_from('<HI', d, NL_POS + 2)
    out = []
    for i in range(n):
        lang, l, p = struct.unpack_from('<2sHI', d, pos + 8 * i)
        e, ent = p + l, []
        while True:
            s, off, k = struct.unpack_from('<HHH', d, p) if p + 6 <= e else (0, 0, 0)
            if not s:
                break
            ent.append((s, bytes(d[p:p + 6 + k])))
            p += 6 + k
        out.append((lang, ent))
    return out


def texte_an(d, teile):
    if not teile:
        return d
    d += bytes(-len(d) % 16)
    pos = len(d) + 8 * len(teile)
    struct.pack_into('<2sHI', d, NL_POS, b'NL', len(teile), len(d))
    body = b''
    for lang, ent in teile:
        t = b''.join(b for _, b in ent) + b'\0\0'
        if len(t) > 0xFFF0:
            sys.exit('w16split.py: Sprachteil ueber 64 KB')
        d += struct.pack('<2sHI', lang, len(t), pos + len(body))
        body += t
    return d + body


def teilen(build, erlaubt):
    d = open(build + '/gui.exe', 'rb').read()
    klassen, sym = karte(build + '/gui.map')
    ne = struct.unpack_from('<I', d, 0x3C)[0]
    n, tab, al = (struct.unpack_from('<H', d, ne + o)[0] for o in (0x1C, 0x22, 0x32))
    al = al or 9
    segs = []
    for i in range(n):
        so, l, fl, mn = struct.unpack_from('<HHHH', d, ne + tab + 8 * i)
        p, l = so << al, (l or 65536) if so else 0
        rel = b''
        if so and fl & 0x100:
            rel = d[p + l:p + l + 2 + 8 * struct.unpack_from('<H', d, p + l)[0]]
        segs.append((d[p:p + l], rel, fl, mn))
    w16 = {s for s, k in klassen.items() if k <= {'W16CODE', 'W16_DATA'}}
    for s, k in klassen.items():
        if s not in w16 and k & {'W16CODE', 'W16_DATA'}:
            sys.exit('w16split.py: Segment %d mischt %s' % (s, ', '.join(sorted(k))))
    if not w16:
        sys.exit('w16split.py: keine Segmente der Klasse W16CODE')

    # Grenze pruefen
    frei = {l.split('#')[0].strip() for l in open(erlaubt, encoding='latin-1')} - {''}
    bad, used = {}, set()
    for i, (_, rel, fl, _) in enumerate(segs):
        if i + 1 in w16:
            continue
        for k in range(2, len(rel), 8):
            src, rf, off, a, b = struct.unpack_from('<BBHHH', rel, k)
            if rf & 3 or (a & 0xFF) not in w16:
                continue
            nm = sym.get((a & 0xFF, b), '%04x:%04x' % (a & 0xFF, b))
            if segs[(a & 0xFF) - 1][2] & 1:
                nm += ' (Daten)'
            used.add(nm)
            if nm not in frei:
                bad.setdefault(nm, set()).add(i + 1)
    if bad:
        sys.exit('w16split.py: GUI.EXE greift in WIN16.DLL (nicht in %s):\n  ' % erlaubt + '\n  '.join(
            '%s aus Segment %s' % (nm, ', '.join(map(str, sorted(s)))) for nm, s in sorted(bad.items())))
    if frei - used:
        sys.exit('w16split.py: %s nennt Unbenutztes: %s' % (erlaubt, ', '.join(sorted(frei - used))))

    kenn = zlib.crc32(d)
    nl = texte(d)
    kopf_ende = min(struct.unpack_from('<H', d, ne + tab + 8 * i)[0] << al
                    for i in range(n) if struct.unpack_from('<H', d, ne + tab + 8 * i)[0])

    def bauen(kopf, npos, tpos, wer):
        """Datei aus Kopf und den Segmenten in `wer`"""
        o = bytearray(kopf)
        for i, (inh, rel, fl, mn) in enumerate(segs):
            if i + 1 in wer and inh:
                o += bytes(-len(o) % (1 << al))
                if len(o) >> al > 0xFFFF or len(inh) > 0xFFF0:
                    sys.exit('w16split.py: Segment %d passt nicht' % (i + 1))
                e = (len(o) >> al, len(inh), fl, mn)
                o += inh + rel
            elif i + 1 in wer:
                e = (0, 0, fl, mn)
            else:
                e = (0, 0, fl & ~0x100, 1)
            struct.pack_into('<HHHH', o, tpos + 8 * i, *e)
        struct.pack_into('<I', o, npos + 8, kenn)
        return texte_an(o, [(l, [x for x in t if x[0] in wer]) for l, t in nl])

    alle = set(range(1, n + 1))
    exe = bytearray(d[:kopf_ende])
    exe[NL_POS:NL_POS + 8] = bytes(8)
    exe = bauen(exe, ne, ne + tab, alle - w16)

    # WIN16.DLL: MZ-Kopf und Stub wie GUI.EXE, NE-Kopf neu (Bibliothek ohne
    # Datensegment, ohne Eintraege, Modulname WIN16)
    name = b'\x05WIN16\0\0\0'
    t = 0x40 + 8 * n
    h = bytearray(0x40)
    h[0:4] = d[ne:ne + 4]
    for off, v in ((0x04, t + len(name) + 1), (0x06, 2), (0x0C, 0x8000), (0x1C, n), (0x22, 0x40),
                   (0x24, t), (0x26, t), (0x28, t + len(name)), (0x2A, t + len(name)), (0x32, al)):
        struct.pack_into('<H', h, off, v)
    h[0x36] = d[ne + 0x36]
    h[0x3E:0x40] = d[ne + 0x3E:ne + 0x40]
    mz = bytearray(d[:ne])
    mz[NL_POS:NL_POS + 8] = bytes(8)
    dll = bauen(mz + h + bytes(8 * n) + name + b'\0' + b'\0\0', ne, ne + 0x40, w16)
    open(build + '/gui.exe', 'wb').write(exe)
    open(build + '/win16.dll', 'wb').write(dll)
    print('  GUI.EXE %d Byte, WIN16.DLL %d Byte (%d Segmente), Kennung %08X, %d Aufrufe hinein'
          % (len(exe), len(dll), len(w16), kenn, len(used)))


if len(sys.argv) > 2 and sys.argv[1] == 'class':
    klasse(sys.argv[2:])
elif len(sys.argv) == 4 and sys.argv[1] == 'split':
    teilen(sys.argv[2], sys.argv[3])
else:
    sys.exit(__doc__)
