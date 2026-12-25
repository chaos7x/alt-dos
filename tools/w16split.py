#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""WIN16.DLL und WIN32S.DLL aus GUI.EXE herausteilen (docs/GUI-WIN16.md
"WIN16.DLL", docs/WIN32S.md)

    w16split.py class W16_DATA DATEI.o ...   ferne Daten in diese Klasse
    w16split.py split BUILD ERLAUBT16 ERLAUBT32
                    BUILD/gui.exe teilen -> BUILD/win16.dll, BUILD/win32s.dll

GUI.EXE und beide Schichten werden in einem Lauf gelinkt (gemeinsame
DGROUP, direkte Aufrufe, Quellen bleiben, wo sie sind). `split` nimmt danach
die Segmente der Klassen W16CODE und W16_DATA (WIN16.DLL) bzw. W32CODE und
W32_DATA (WIN32S.DLL) heraus: in GUI.EXE bleiben leere Plaetze (keine
Dateistelle, 1 Byte fuer WIN16.DLL, 2 Byte fuer WIN32S.DLL), die DLLs sind
NE-Dateien mit derselben Segmenttabelle und Inhalt nur in ihren Segmenten.
gui/w16ldr.c (w16_need, w32_need) fuellt die Plaetze beim ersten Win16- bzw.
Win32-Programm. Alle Dateien bekommen dieselbe Kennung (CRC-32 des
ungeteilten Programms) im NE-Kopf + 8.

Geprueft wird die Grenze: aus den Segmenten von GUI.EXE duerfen Relokationen
nur auf die Funktionen in ERLAUBT16 (gui/win16.txt) zeigen, aus GUI.EXE und
WIN16.DLL nur auf die in ERLAUBT32 (gui/win32s.txt), auf ferne Daten der
DLLs gar nicht.
"""
import re
import struct
import sys
import zlib

NL_POS = 0x34           # wie tools/nls.py


def klasse(name, files):
    """OMF: Klassenname FAR_DATA -> name in den LNAMES (gleich lang;
    -nc= von wcc nennt nur die Klasse des Codes um)"""
    for f in files:
        d, p, n = bytearray(open(f, 'rb').read()), 0, 0
        while p < len(d):
            t, l = d[p], struct.unpack_from('<H', d, p + 1)[0]
            if t in (0x96, 0x97):
                q, e = p + 3, p + 2 + l
                while q < e:
                    if d[q + 1:q + 1 + d[q]] == b'FAR_DATA':
                        d[q + 1:q + 9] = name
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


# Datei, Modulname, Klassen, Byte je leerem Platz in GUI.EXE (w16_stubs)
DLLS = (('win16.dll', 'WIN16', {'W16CODE', 'W16_DATA'}, 1),
        ('win32s.dll', 'WIN32S', {'W32CODE', 'W32_DATA'}, 2))


def grenze(segs, sym, von, nach, erlaubt, wer):
    """aus den Segmenten `von` nur Erlaubtes in `nach` -> Zahl der Namen"""
    frei = {l.split('#')[0].strip() for l in open(erlaubt, encoding='latin-1')} - {''}
    bad, used = {}, set()
    for s in von:
        _, rel, fl, _ = segs[s - 1]
        for k in range(2, len(rel), 8):
            src, rf, off, a, b = struct.unpack_from('<BBHHH', rel, k)
            if rf & 3 or (a & 0xFF) not in nach:
                continue
            nm = sym.get((a & 0xFF, b), '%04x:%04x' % (a & 0xFF, b))
            if segs[(a & 0xFF) - 1][2] & 1:
                nm += ' (Daten)'
            used.add(nm)
            if nm not in frei:
                bad.setdefault(nm, set()).add(s)
    if bad:
        sys.exit('w16split.py: Zugriff auf %s, der nicht in %s steht:\n  ' % (wer, erlaubt) + '\n  '.join(
            '%s aus Segment %s' % (nm, ', '.join(map(str, sorted(s)))) for nm, s in sorted(bad.items())))
    if frei - used:
        sys.exit('w16split.py: %s nennt Unbenutztes: %s' % (erlaubt, ', '.join(sorted(frei - used))))
    return len(used)


def teilen(build, *erlaubt):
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
    alle = set(range(1, n + 1))
    teile, rest = [], set(alle)
    for (datei, modul, kl, leer), erl in zip(DLLS, erlaubt):
        wer = {s for s, k in klassen.items() if k <= kl}
        for s, k in klassen.items():
            if s not in wer and k & kl:
                sys.exit('w16split.py: Segment %d mischt %s' % (s, ', '.join(sorted(k))))
        if not wer:
            sys.exit('w16split.py: keine Segmente fuer ' + datei)
        rest -= wer
        teile.append((datei, modul, wer, leer, erl))
    platz = {s: t[3] for t in teile for s in t[2]}

    # Grenzen pruefen
    von, rufe = set(rest), []
    for datei, modul, wer, leer, erl in teile:
        rufe.append(grenze(segs, sym, sorted(von), wer, erl, datei.upper()))
        von |= wer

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
                e = (0, 0, fl & ~0x100, platz.get(i + 1, 1))
            struct.pack_into('<HHHH', o, tpos + 8 * i, *e)
        struct.pack_into('<I', o, npos + 8, kenn)
        return texte_an(o, [(l, [x for x in t if x[0] in wer]) for l, t in nl])

    exe = bytearray(d[:kopf_ende])
    exe[NL_POS:NL_POS + 8] = bytes(8)
    exe = bauen(exe, ne, ne + tab, rest)

    # DLLs: MZ-Kopf und Stub wie GUI.EXE, NE-Kopf neu (Bibliothek ohne
    # Datensegment, ohne Eintraege)
    txt = ''
    for (datei, modul, wer, leer, erl), nr in zip(teile, rufe):
        name = bytes((len(modul),)) + modul.encode() + b'\0\0\0'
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
        dll = bauen(mz + h + bytes(8 * n) + name + b'\0' + b'\0\0', ne, ne + 0x40, wer)
        open(build + '/' + datei, 'wb').write(dll)
        txt += ', %s %d Byte (%d Segmente, %d Aufrufe hinein)' % (datei.upper(), len(dll), len(wer), nr)
    open(build + '/gui.exe', 'wb').write(exe)
    print('  GUI.EXE %d Byte%s, Kennung %08X' % (len(exe), txt, kenn))


if len(sys.argv) > 3 and sys.argv[1] == 'class':
    klasse(sys.argv[2].encode(), sys.argv[3:])
elif len(sys.argv) == 5 and sys.argv[1] == 'split':
    teilen(*sys.argv[2:])
else:
    sys.exit(__doc__)
