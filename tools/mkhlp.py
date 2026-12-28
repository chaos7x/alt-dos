#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
mkhlp.py - Hilfedatei von Windows 3.1 (.HLP) aus Texten bauen
(docs/WINHELP.md "Eigene Hilfe")

Aufruf: mkhlp.py [--linie 7] AUS.HLP TITEL include/athelp.h DATEI.txt ...

Eigener Compiler, Format wie apps/hlpfile.c es liest (Version 3.1, |TOPIC
mit LZ77, keine Phrasen). Das erste Thema der ersten Datei ist der Inhalt.
Texte in UTF-8, in der Datei Windows-1252:

    # Bemerkung
    @thema NAME Titel des Themas    NAME: Ziel fuer Verweise; steht in
                                    athelp.h HLP_NAME, bekommt das Thema
                                    diese Kontextnummer (fuer WinHelp)
    @stichwort Wort; noch ein Wort  fuer "Suchen"; der Titel zaehlt mit
    == Zwischentitel
    Absatz, bis zur naechsten Leerzeile
    * Aufzaehlung
    Begriff :: Erklaerung           zwei Spalten
    [[NAME|Text]] Sprung, {{NAME|Text}} Popup, **fett**
    @nur 6                          bis @alle nur fuer AT-DOS 5.x/6.x, mit
    @nur 7                          7 nur fuer 7.x (--linie 7); auch ganze
    @alle                           Themen. Verweise darauf gehoeren mit
                                    hinein, sonst bricht der Bau ab.

Die Themen einer Datei blaettern mit << und >>.
"""
import re
import struct
import sys

BLK = 4096                      # gepackter Block in |TOPIC
NONE = 0xFFFFFFFF
F_TEXT, F_BOLD, F_TITLE, F_HEAD = range(4)


def fehler(s):
    sys.exit('mkhlp: ' + s)


def enc(s):
    try:
        return s.encode('cp1252')
    except UnicodeEncodeError as e:
        fehler('Zeichen nicht in Windows-1252: %r' % e)


# ---- Texte lesen ------------------------------------------------------------
class Thema:
    def __init__(self, name, titel, grp, wo):
        self.name, self.titel, self.grp, self.wo = name, titel, grp, wo
        self.kw, self.abs = [titel], []         # abs: (Art, Text[, Text])


def lies(namen, linie, weg):    # weg: Themen, die es in dieser Linie nicht gibt
    th = []
    for g, dn in enumerate(namen):
        t, par, art, nur = None, [], 'p', linie

        def ende():
            nonlocal par, art
            if par:
                t.abs.append((art, ' '.join(par)))
            par, art = [], 'p'
        for nr, z in enumerate(open(dn, encoding='utf-8'), 1):
            z = z.rstrip()
            wo = '%s:%d' % (dn, nr)
            if z.startswith('#'):
                continue
            if z in ('@nur 6', '@nur 7', '@alle'):
                nur = z[5:] or linie
                continue
            if nur != linie:
                if z.startswith('@thema '):
                    weg.add(z.split()[1])
                continue
            if z.startswith('@thema '):
                if t:
                    ende()
                w = z.split(None, 2)
                if len(w) < 3:
                    fehler(wo + ': @thema NAME Titel')
                t = Thema(w[1], w[2], g, wo)
                th.append(t)
            elif not t:
                if z:
                    fehler(wo + ': Text vor dem ersten @thema')
            elif z.startswith('@stichwort '):
                t.kw += [k.strip() for k in z[11:].split(';') if k.strip()]
            elif re.match(r'@\w', z):
                fehler(wo + ': unbekannt: ' + z)
            elif not z:
                ende()
            elif z.startswith('== '):
                ende()
                t.abs.append(('h', z[3:]))
            elif z.startswith('* '):
                ende()
                par, art = [z[2:]], 'b'
            elif ' :: ' in z:
                ende()
                par, art = [z], 'd'
            else:
                par.append(z.strip())
        if nur != linie:
            fehler(dn + ': @alle fehlt')
        if t:
            ende()
    return th


# ---- Absatz -> LinkData1 (Befehle) und LinkData2 (Texte) ----------------------
def hash_(s):
    h = 0
    for c in s:
        if c.isalpha():
            x = ord(c.lower()) - 97 + 17
        elif c == '0':
            x = 10
        elif c.isdigit():
            x = int(c)
        else:
            x = {'.': 12, '_': 13}[c]
        h = (h * 43 + x) & 0xFFFFFFFF
    return h


def u15(n):                     # gepackte Zahl ohne Vorzeichen
    return bytes([n << 1]) if n < 0x80 else struct.pack('<H', n << 1 | 1)


def s15(n):
    return bytes([(n + 0x40) << 1]) if -0x40 <= n < 0x40 else struct.pack('<H', (n + 0x4000) << 1 | 1)


def s31(n):
    return struct.pack('<H', (n + 0x4000) << 1) if -0x4000 <= n < 0x4000 else \
        struct.pack('<I', ((n + 0x40000000) << 1 | 1) & 0xFFFFFFFF)


TEIL = re.compile(r'\[\[(\w+)\|(.+?)\]\]|\{\{(\w+)\|(.+?)\}\}|\*\*(.+?)\*\*')


class Satz:
    def __init__(self):
        self.cmd, self.txt, self.offen = b'', b'', b''

    def text(self, s):
        self.offen += enc(s)

    def befehl(self, b):        # Text davor abschliessen
        self.txt += self.offen + b'\0'
        self.offen = b''
        self.cmd += b


def reich(z, s, ziele, wo, grund=F_TEXT):
    p = 0
    for m in TEIL.finditer(s):
        z.text(s[p:m.start()])
        p = m.end()
        nm = m.group(1) or m.group(3)
        if nm:
            if nm not in ziele:
                fehler('%s: Verweis auf unbekanntes Thema %s' % (wo, nm))
            z.befehl(struct.pack('<BI', 0xE3 if m.group(1) else 0xE2, hash_(nm)))
            z.text(m.group(2) or m.group(4))
            z.befehl(b'\x89')
        else:
            z.befehl(struct.pack('<BH', 0x80, F_BOLD))
            z.text(m.group(5))
            z.befehl(struct.pack('<BH', 0x80, grund))
    z.text(s[p:])


def absatz(art, s, spalte, ziele, wo, erster=0):
    sb, li, fi, tab, font = 8, 0, 0, 0, F_TEXT
    if art == 't':
        sb, font = 4, F_TITLE
    elif art == 'h':
        sb, font = 16, F_HEAD
    elif art == 'b':
        sb, li, fi, tab = 4, 24, -16, 24
    elif art == 'd':
        sb, li, fi, tab = 4, spalte, -spalte, spalte
    if erster:                  # Liste vom Text davor absetzen
        sb += 6
    bits = 0x0002 | (0x10 if li else 0) | (0x40 if fi else 0) | (0x200 if tab else 0)
    kopf = b'\0\x80\0\0' + struct.pack('<H', bits) + s15(sb)
    if li:
        kopf += s15(li)
    if fi:
        kopf += s15(fi)
    if tab:
        kopf += s15(1) + u15(tab)
    z = Satz()
    z.befehl(struct.pack('<BH', 0x80, font))
    if art == 'b':
        z.text('\u2022')
        z.befehl(b'\x83')
    if art == 'd':
        a, b = s.split(' :: ', 1)
        z.befehl(struct.pack('<BH', 0x80, F_BOLD))
        reich(z, a, ziele, wo, F_BOLD)
        z.befehl(b'\x83')
        z.befehl(struct.pack('<BH', 0x80, F_TEXT))
        s = b
    reich(z, s, ziele, wo, font)
    z.befehl(b'\x82')
    z.befehl(b'\xFF')
    n = len(z.txt)
    return s31(len(kopf) + len(z.cmd)) + u15(n) + kopf + z.cmd, z.txt, n


def breite(s):                  # grob, fette Schrift 10 Punkt, halbe Punkte
    s = TEIL.sub(lambda m: m.group(2) or m.group(4) or m.group(5), s)
    return sum(7 if c in "iIljt.,:;'|()[] " else 17 if c in 'mwMW' else 12 for c in s)


# ---- LZ77 satzweise (Abstand 12 Bit, Laenge 3-18) -------------------------------
class LZ:
    def __init__(self):
        self.roh, self.aus, self.bit, self.k, self.tab = bytearray(), bytearray(), 8, 0, {}

    def groesse(self):
        return len(self.aus)

    def gib(self, d, treffer):
        if self.bit == 8:
            self.k = len(self.aus)
            self.aus.append(0)
            self.bit = 0
        if treffer:
            self.aus[self.k] |= 1 << self.bit
        self.aus += d
        self.bit += 1

    def dazu(self, d):
        r, p = self.roh, len(self.roh)
        r += d
        while p < len(r):
            best, wo, k3 = 0, 0, bytes(r[p:p + 3])
            for q in reversed(self.tab.get(k3, ())[-24:]) if len(k3) == 3 else ():
                if p - q > 4096:
                    break
                n = 3
                while n < 18 and p + n < len(r) and r[q + n] == r[p + n]:
                    n += 1
                if n > best:
                    best, wo = n, q
            n = best or 1
            if best:
                self.gib(struct.pack('<H', (best - 3) << 12 | (p - wo - 1)), 1)
            else:
                self.gib(r[p:p + 1], 0)
            for i in range(p, min(p + n, len(r) - 2)):
                self.tab.setdefault(bytes(r[i:i + 3]), []).append(i)
            p += n


# ---- |TOPIC ------------------------------------------------------------------
class Verweis:                  # TOPICLINK
    def __init__(self, typ, d1, d2, chars, thema):
        self.typ, self.d1, self.d2, self.chars, self.thema = typ, d1, d2, chars, thema
        self.pos = self.off = 0


def topic(th):
    ziele = {t.name for t in th}
    vs = []
    for t in th:
        t.v = Verweis(2, None, enc(t.titel) + b'\0', 0, t)
        vs.append(t.v)
        t.ns = len(vs)
        d1, d2, n = absatz('t', t.titel, 0, ziele, t.wo)
        vs.append(Verweis(0x20, d1, d2, n, t))
        t.sc = len(vs)
        i = 0
        while i < len(t.abs):
            j = i
            while j < len(t.abs) and t.abs[j][0] == 'd':
                j += 1
            sp = 0
            if j > i:
                sp = min(320, max(80, max(breite(a[1].split(' :: ')[0]) for a in t.abs[i:j]) + 30))
            for k, a in enumerate(t.abs[i:max(j, i + 1)], i):
                vor = t.abs[k - 1][0] if k else 'h'
                d1, d2, n = absatz(a[0], a[1], sp, ziele, t.wo, a[0] != vor and 'h' not in (vor, a[0]))
                vs.append(Verweis(0x20, d1, d2, n, t))
            i = max(j, i + 1)

    def daten(i, echt):
        v = vs[i]
        prev = vs[i - 1].pos if i else NONE
        nxt = vs[i + 1].pos if i + 1 < len(vs) else NONE
        d1 = v.d1
        if v.typ == 2:
            k = th.index(v.thema)
            t = v.thema
            nach = th[k + 1] if k + 1 < len(th) else None
            vor = th[k - 1] if k else None
            gr = sum(21 + len(w.d1 or bytes(28)) + len(w.d2) for w in vs if w.thema is t)
            d1 = struct.pack('<7I', gr,
                             vor.v.off if vor and vor.grp == t.grp else NONE,
                             nach.v.off if nach and nach.grp == t.grp else NONE,
                             k, vs[t.ns].pos, vs[t.sc].pos if t.sc < len(vs) and vs[t.sc].thema is t else NONE,
                             nach.v.pos if nach else NONE)
        r = struct.pack('<5IB', 21 + len(d1) + len(v.d2), len(v.d2), prev, nxt, 21 + len(d1), v.typ) + d1 + v.d2
        return r if echt else bytes((b * 7 + i * 13 + n * 5) & 255 if n < 49 and v.typ == 2 or n < 20 else b
                                    for n, b in enumerate(r))     # vorher: schlecht packbar

    bl, lz, o, ch = [[]], LZ(), 0, 0            # Bloecke: Nummern der Verweise
    for i, v in enumerate(vs):
        d = daten(i, 0)
        alt = len(lz.aus)
        lz.dazu(d)
        if bl[-1] and (len(lz.aus) > BLK - 12 - 40 or len(lz.roh) > 16000 or ch + v.chars > 0x7000):
            bl.append([])
            lz, o, ch = LZ(), 0, 0
            lz.dazu(d)
        if len(lz.aus) > BLK - 12 - 40:
            fehler('Absatz zu lang (%s)' % v.thema.wo)
        v.pos = (len(bl) - 1 << 14) + o + 12
        v.off = (len(bl) - 1 << 15) + ch
        bl[-1].append(i)
        o += len(d)
        ch += v.chars
    aus = b''
    letzter, kopf = NONE, NONE
    for b in bl:
        lz = LZ()
        for i in b:
            lz.dazu(daten(i, 1))
        if len(lz.aus) > BLK - 12:
            fehler('Block zu gross')
        ks = [vs[i].pos for i in b if vs[i].typ == 2]
        kopf_davor, kopf = kopf, ks[-1] if ks else kopf
        # wie WinHelp: letzter Verweis davor, erster hier, letzter Kopf davor
        aus = aus + struct.pack('<3I', letzter, vs[b[0]].pos, kopf_davor if kopf_davor != NONE else vs[0].pos)
        aus += bytes(lz.aus)
        if b is not bl[-1]:
            aus += bytes(-len(aus) % BLK)
        letzter = vs[b[-1]].pos
    return aus


# ---- B+-Baum ---------------------------------------------------------------------
def baum(eintr, art, seite):    # eintr: (Schluessel als Bytes, Rest), sortiert
    seiten, erste = [], []
    cur, n, k0 = b'', 0, b''
    for k, r in eintr:
        if n and 8 + len(cur) + len(k) + len(r) > seite:
            seiten.append((cur, n))
            erste.append(k0)
            cur, n = b'', 0
        if not n:
            k0 = k
        cur += k + r
        n += 1
    seiten.append((cur, n))
    erste.append(k0)
    nb = len(seiten)
    roh = []
    for i, (c, n) in enumerate(seiten):
        h = struct.pack('<4H', seite - 8 - len(c), n, i - 1 & 0xFFFF, i + 1 if i + 1 < nb else 0xFFFF)
        roh.append((h + c).ljust(seite, b'\0'))
    eb, stufen = list(enumerate(erste)), 1
    while len(eb) > 1:
        neu, i = [], 0
        while i < len(eb):
            p0, k0 = eb[i]
            c, n, i = b'', 0, i + 1
            while i < len(eb) and 6 + len(c) + len(eb[i][1]) + 2 <= seite:
                c += eb[i][1] + struct.pack('<H', eb[i][0])
                n += 1
                i += 1
            neu.append((len(roh), k0))
            roh.append((struct.pack('<3H', seite - 6 - len(c), n, p0) + c).ljust(seite, b'\0'))
        eb = neu
        stufen += 1
    kopf = struct.pack('<HHH16sHHHHHHI', 0x293B, 2, seite, art, 0, 0, eb[0][0], 0xFFFF, len(roh), stufen, len(eintr))
    return kopf + b''.join(roh), [n for c, n in seiten]


GRUND = str.maketrans('äöüéèàáßÄÖÜ', 'aoueeaasAOU')


def main():
    arg, linie, weg = sys.argv[1:], '6', set()
    if arg[0] == '--linie':
        linie, arg = arg[1], arg[2:]
    aus, titel, hdr, texte = arg[0], arg[1], arg[2], arg[3:]
    th = lies(texte, linie, weg)
    nr = {}
    for z in open(hdr, encoding='latin-1'):
        m = re.match(r'#define\s+HLP_(\w+)\s+(\d+)', z)
        if m:
            nr[m.group(1)] = int(m.group(2))
    namen = [t.name for t in th]
    nr = {n: k for n, k in nr.items() if n in namen or n not in weg}
    if len(set(namen)) != len(namen) or len({hash_(n) for n in namen}) != len(namen):
        fehler('Themenname doppelt')
    for n in nr:
        if n not in namen:
            fehler('HLP_%s steht in %s, aber in keinem Text' % (n, hdr))
    t_topic = topic(th)
    kw = {}
    for t in th:
        for k in dict.fromkeys(t.kw):
            kw.setdefault(k, []).append(t.v.off)
    kwd, kwe = b'', []
    for k in sorted(kw, key=lambda s: (s.translate(GRUND).lower(), s)):
        kwe.append((enc(k) + b'\0', struct.pack('<HI', len(kw[k]), len(kwd))))
        kwd += struct.pack('<%dI' % len(kw[k]), *kw[k])
    kwbt, blatt = baum(kwe, b'F24', 2048)
    kwmap, s = struct.pack('<H', len(blatt)), 0
    for i, n in enumerate(blatt):
        kwmap += struct.pack('<IH', s, i)
        s += n

    def sgn(h):
        return h - (1 << 32) if h >> 31 else h
    ctx = baum([(struct.pack('<I', hash_(t.name)), struct.pack('<I', t.v.off))
                for t in sorted(th, key=lambda t: sgn(hash_(t.name)))], b'L4', 2048)[0]
    ttl = baum([(struct.pack('<I', t.v.off), enc(t.titel) + b'\0') for t in th], b'Lz', 2048)[0]
    omap = struct.pack('<H', len(nr)) + b''.join(
        struct.pack('<II', nr[t.name], t.v.off) for t in sorted((t for t in th if t.name in nr), key=lambda t: nr[t.name]))
    face = b''.join(f.ljust(20, b'\0') for f in (b'MS Sans Serif',))
    # Reihenfolge F_*: Merkmale (1 fett), halbe Punkte
    dscr = b''.join(struct.pack('<BBBH3B3B', a, hp, 3, 0, *fg, 255, 255, 255)
                    for a, hp, fg in ((0, 20, (0, 0, 0)), (1, 20, (0, 0, 0)), (1, 28, (0, 0, 128)), (1, 22, (0, 0, 128))))
    font = struct.pack('<4H', 1, 4, 8, 8 + len(face)) + face + dscr

    def rec(t, d):
        return struct.pack('<HH', t, len(d)) + d
    system = struct.pack('<HHHIH', 0x036C, 21, 1, 0, 4) + rec(1, enc(titel) + b'\0') + \
        rec(2, b'AT-DOS, GPL-2.0-or-later\0') + rec(3, struct.pack('<I', th[0].v.off)) + rec(4, b'BrowseButtons()\0')
    ein = {'|SYSTEM': system, '|TOPIC': t_topic, '|FONT': font, '|CONTEXT': ctx, '|CTXOMAP': omap,
           '|KWBTREE': kwbt, '|KWDATA': kwd, '|KWMAP': kwmap, '|TTLBTREE': ttl}
    d, wo = b'', {}
    for n in ein:
        wo[n] = 16 + len(d)
        d += struct.pack('<IIB', len(ein[n]) + 9, len(ein[n]), 0) + ein[n]
    verz = baum([(n.encode() + b'\0', struct.pack('<I', wo[n])) for n in sorted(ein)], b'z4', 1024)[0]
    ges = 16 + len(d) + 9 + len(verz)
    d = struct.pack('<IIII', 0x00035F3F, 16 + len(d), NONE, ges) + d + struct.pack('<IIB', len(verz) + 9, len(verz), 4) + verz
    open(aus, 'wb').write(d)
    print('%s: %d Themen, %d Stichwoerter, %d Byte' % (aus, len(th), len(kw), len(d)))


if __name__ == '__main__':
    main()
