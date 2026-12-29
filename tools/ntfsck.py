#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
ntfsck.py - NTFS-Datentraeger pruefen (Tests fuer AT-DOS 7.x)

  ntfsck.py ABBILD [--offset SEKTOR] [--dirty]

Prueft, ohne zu schreiben: Saetze (Pruefnummern, Reihenfolge und Nummern der Attribute,
Groessen), $ATTRIBUTE_LIST, Stuecke (lueckenlos, im Laufwerk, keines doppelt), belegte und
wirkliche Laenge, $Bitmap und die Bitmap von $MFT in beide Richtungen, $MFTMirr, die
Verzeichnisbaeume (Bloecke, Reihenfolge, gleiche Tiefe, Bitmap) und ihre Eintraege gegen
$FILE_NAME, Zahl der Namen, $ObjId/$O und $Reparse/$R. --dirty: das Kennzeichen "in
Benutzung" ist in Ordnung. Rueckgabe 0 = sauber, 1 = Fehler. Eigener Code; Aufbau
nachgelesen in ntfs-3g (GPLv2+) und Microsofts Doku.
"""
import struct, sys, argparse

def u16(b, o): return struct.unpack_from('<H', b, o)[0]
def u32(b, o): return struct.unpack_from('<I', b, o)[0]
def u64(b, o): return struct.unpack_from('<Q', b, o)[0]


class Bad(Exception):
    pass


class Attr:
    pass


class Vol:
    def __init__(self, path, off=0):
        self.f = open(path, 'rb')
        self.off = off * 512
        self.err = []
        b = self.rd(0, 512)
        if b[3:7] != b'NTFS':
            raise Bad('kein NTFS')
        bps = u16(b, 11)
        spc = b[13] if b[13] <= 128 else 1 << (256 - b[13])
        self.cs = bps * spc
        self.nclus = u64(b, 0x28) // spc
        self.mft = u64(b, 0x30)
        self.mirr = u64(b, 0x38)
        def sz(x): return x * self.cs if x < 128 else 1 << (256 - x)
        self.rs, self.isz = sz(b[0x40]), sz(b[0x44])
        self.used = {}
        self.recs = {}
        self.pieces = None
        r0 = self.parse(self.rd(self.mft * self.cs, self.rs), 0)
        self.pieces = [p for a in r0.attrs if a.type == 0x80 for p in a.runs]
        self.load_mft(r0)

    def e(self, s):
        self.err.append(s)

    def rd(self, o, n):
        self.f.seek(self.off + o)
        return self.f.read(n)

    def fix(self, b, magic, was):
        b = bytearray(b)
        if b[:4] != magic:
            raise Bad('%s: Kennung %r' % (was, bytes(b[:4])))
        o, n = u16(b, 4), u16(b, 6)
        if n != len(b) // 512 + 1 or o + 2 * n > 510:
            raise Bad('%s: Pruefnummern' % was)
        for i in range(1, n):
            if b[i * 512 - 2:i * 512] != b[o:o + 2]:
                raise Bad('%s: Pruefnummer in Sektor %d' % (was, i - 1))
            b[i * 512 - 2:i * 512] = b[o + 2 * i:o + 2 * i + 2]
        return bytes(b), o + 2 * n

    def runs(self, b, o, end, vcn):
        out, lcn = [], 0
        while o < end and b[o]:
            l, k = b[o] & 15, b[o] >> 4
            if not l or o + 1 + l + k > end:
                raise Bad('Stueckliste')
            n = int.from_bytes(b[o + 1:o + 1 + l], 'little', signed=True)
            if n <= 0:
                raise Bad('Stueck mit %d Clustern' % n)
            if k:
                lcn += int.from_bytes(b[o + 1 + l:o + 1 + l + k], 'little', signed=True)
                if lcn == -1:           # so schreibt NT 3.51 eine Luecke
                    k = 0
                elif lcn < 0 or lcn + n > self.nclus:
                    raise Bad('Stueck ausserhalb: %d + %d' % (lcn, n))
            out.append((vcn, lcn if k else None, n))
            vcn += n
            o += 1 + l + k
        if o >= end:
            raise Bad('Stueckliste ohne Ende')
        return out

    def parse(self, raw, no):
        b, e = self.fix(raw, b'FILE', 'Satz %d' % no)
        r = Attr()
        r.no, r.b = no, b
        r.seq, r.links, first, r.flags = u16(b, 16), u16(b, 18), u16(b, 20), u16(b, 22)
        r.used, r.alloc = u32(b, 24), u32(b, 28)
        r.base, r.bseq, r.next = u32(b, 32), u16(b, 38), u16(b, 40)
        r.attrs = []
        if not r.flags & 1:
            return r
        if r.alloc != self.rs or r.used > self.rs or first < e or first & 7:
            raise Bad('Satz %d: Groessen %d %d %d' % (no, r.alloc, r.used, first))
        o, ids, last = first, set(), 0
        while u32(b, o) != 0xFFFFFFFF:
            a = Attr()
            a.type, a.len = u32(b, o), u32(b, o + 4)
            if a.len < 24 or a.len & 7 or o + a.len > r.used - 8:
                raise Bad('Satz %d: Attribut %x Laenge %d bei %d von %d' % (no, a.type, a.len, o, r.used))
            if a.type < last:
                self.e('Satz %d: Attribut %x hinter %x' % (no, a.type, last))
            last = a.type
            a.nonres, nl, a.flags, a.inst = b[o + 8], b[o + 9], u16(b, o + 12), u16(b, o + 14)
            a.name = b[o + u16(b, o + 10):][:2 * nl].decode('utf-16le')
            if a.inst in ids or a.inst >= r.next:
                self.e('Satz %d: Attribut %x hat Nummer %d (naechste %d)' % (no, a.type, a.inst, r.next))
            ids.add(a.inst)
            a.rec, a.low = no, 0
            if a.nonres:
                a.low, a.high = u64(b, o + 16), struct.unpack_from('<q', b, o + 24)[0]
                a.runs = self.runs(b, o + u16(b, o + 32), o + a.len, a.low)
                a.cu = b[o + 34]
                if (a.runs[-1][0] + a.runs[-1][2] if a.runs else a.low) != a.high + 1:
                    raise Bad('Satz %d: Attribut %x endet bei %d, nicht %d' % (no, a.type,
                              a.runs[-1][0] + a.runs[-1][2] - 1 if a.runs else -1, a.high))
                a.alloc, a.size, a.init = (u64(b, o + 40), u64(b, o + 48), u64(b, o + 56)) \
                    if not a.low else (None, None, None)
                a.comp = u64(b, o + 64) if not a.low and a.flags & 0x80FF and u16(b, o + 32) >= 72 else None
            else:
                n, v = u32(b, o + 16), u16(b, o + 20)
                if v + n > a.len:
                    raise Bad('Satz %d: Attribut %x Inhalt %d + %d > %d' % (no, a.type, v, n, a.len))
                a.val = b[o + v:o + v + n]
                a.size = n
            r.attrs.append(a)
            o += a.len
        if o + 8 != r.used:
            self.e('Satz %d: benutzt %d, Ende bei %d' % (no, r.used, o + 8))
        return r

    def rec_rd(self, no):
        """liegt vielleicht in zwei Stuecken"""
        b = b''
        while len(b) < self.rs:
            o = no * self.rs + len(b)
            for v, l, n in self.pieces:
                if v * self.cs <= o < (v + n) * self.cs:
                    b += self.rd(l * self.cs + o - v * self.cs, min(self.rs - len(b), (v + n) * self.cs - o))
                    break
            else:
                raise Bad('Satz %d liegt nirgends' % no)
        return b

    def load_mft(self, r0):
        self.recs[0] = r0
        # weitere Teile von $MFT stehen in Saetzen, die man schon lesen kann
        for a in self.listed(r0):
            pass
        self.pieces = sorted({p for r in self.recs.values() for a in r.attrs
                              if a.type == 0x80 and not a.name for p in a.runs})
        x = next(a for a in r0.attrs if a.type == 0x80)
        self.nrec = x.init // self.rs
        if x.size % self.rs or x.init > x.size:
            self.e('$MFT: Groesse %d, gueltig %d' % (x.size, x.init))
        for i in range(self.nrec):
            if i in self.recs:
                continue
            try:
                self.recs[i] = self.parse(self.rec_rd(i), i)
            except Bad as x:
                self.recs[i] = None
                self.badrec = str(x)

    def listed(self, r):
        """$ATTRIBUTE_LIST eines Satzes: (Art, Beginn, Satz, Ausgabe, Nummer, Name)"""
        l = [a for a in r.attrs if a.type == 0x20]
        if not l:
            return []
        b = l[0].val if not l[0].nonres else self.data(l[0].runs, l[0].size)
        o, out = 0, []
        while o < len(b):
            n = u16(b, o + 4)
            if n < 26 or n & 7 or o + n > len(b):
                raise Bad('Satz %d: Attributliste bei %d' % (r.no, o))
            t = (u32(b, o), u64(b, o + 8), u32(b, o + 16), u16(b, o + 22), u16(b, o + 24),
                 b[o + b[o + 7]:][:2 * b[o + 6]].decode('utf-16le'))
            out.append(t)
            if t[2] not in self.recs:
                self.recs[t[2]] = self.parse(self.rec_rd(t[2]), t[2])
                self.pieces += [p for a in self.recs[t[2]].attrs
                                if a.type == 0x80 and r.no == 0 for p in a.runs]
            o += n
        return out

    def data(self, runs, size):
        return b''.join(self.rd(l * self.cs, n * self.cs) if l is not None else bytes(n * self.cs)
                        for v, l, n in runs)[:size]

    def whole(self, parts):
        return self.data([p for a in parts for p in a.runs], parts[0].size) if parts[0].nonres else parts[0].val

    # ---- alles pruefen
    def check(self, dirty=False):
        files, ext = {}, {}
        for no, r in self.recs.items():
            if r is None or not r.flags & 1:
                continue
            (ext if r.base or r.bseq else files)[no] = r
        benutzt = set()
        self.files = {}
        for no, r in sorted(files.items()):
            try:
                self.one(no, r, benutzt)
            except (Bad, struct.error, IndexError) as x:
                self.e('Datei %d: %s' % (no, x))
        for no in ext:
            if no not in benutzt:
                self.e('Satz %d gehoert zu %d, dort steht er nicht' % (no, ext[no].base))
        # Bitmaps
        bm = self.whole(self.files[6].get((0x80, '')))
        for c in range(self.nclus):
            ist, soll = bm[c >> 3] >> (c & 7) & 1, c in self.used
            if ist != soll:
                self.e('Cluster %d ist %s' % (c, 'verloren' if ist else 'als frei gefuehrt, gehoert %r' % (self.used[c],)))
                if len(self.err) > 40:
                    break
        if any(not (bm[c >> 3] >> (c & 7) & 1) for c in range(self.nclus, len(bm) * 8)):
            self.e('$Bitmap: hinter dem Ende nicht belegt')
        self.free = self.nclus - len(self.used)
        mb = self.whole(self.files[0][(0xB0, '')])
        for i in range(max(len(mb) * 8, self.nrec)):
            ist = i >> 3 < len(mb) and mb[i >> 3] >> (i & 7) & 1
            soll = i < self.nrec and self.recs[i] is not None and self.recs[i].flags & 1
            if i < self.nrec and self.recs[i] is None and i >= 24 and ist:
                self.e('Satz %d belegt, aber unlesbar' % i)
            elif bool(ist) != bool(soll) and not (i < 24 and ist):
                self.e('Satz %d: Bitmap %d, Satz %d' % (i, ist, bool(soll)))
        m = self.files[1][(0x80, '')]
        b = self.whole(m)
        if m[0].runs[0][1] != self.mirr:
            self.e('$MFTMirr liegt woanders')
        for i in range(len(b) // self.rs):
            if b[i * self.rs:(i + 1) * self.rs] != self.rec_rd(i):
                self.e('$MFTMirr: Satz %d weicht ab' % i)
        # Verzeichnisse
        up = self.whole(self.files[10][(0x80, '')])
        self.up = struct.unpack('<65536H', up)
        self.names = {}
        self.paths = {5: ''}
        for no in list(self.files):
            if self.recs[no].flags & 2:
                try:
                    self.tree(no)
                except (Bad, struct.error, IndexError) as x:
                    self.e('Verzeichnis %d: %s' % (no, x))
        for no, f in self.files.items():
            fn = {(u32(a.val, 0), a.val[65], a.val[66:66 + 2 * a.val[64]]): a.val for a in f.get((0x30, ''), [])}
            r = self.recs[no]
            if len(fn) != r.links:
                self.e('Datei %d: %d Namen, Zaehler %d' % (no, len(fn), r.links))
            ix = self.names.pop(no, {})
            for k in fn.keys() | ix.keys():
                if k not in fn or k not in ix:
                    self.e('Datei %d: Name %r nur %s' % (no, k, 'im Verzeichnis' if k in ix else 'im Satz'))
                    continue
                p = self.recs.get(k[0])
                if not p or u16(fn[k], 6) != p.seq:
                    self.e('Datei %d: Verzeichnis %d hat andere Ausgabe' % (no, k[0]))
                if ix[k][0] != r.seq:
                    self.e('Datei %d: Ausgabe %d, im Verzeichnis %d' % (no, r.seq, ix[k][0]))
                v = ix[k][1]
                d = f.get((0x80, ''))
                if d and no >= 24 and not dirty:
                    al = d[0].comp if d[0].nonres and d[0].comp is not None else d[0].alloc if d[0].nonres else None
                    if u64(v, 48) != d[0].size or (al is not None and u64(v, 40) != al):
                        self.e('Datei %d: Groesse %d/%d, im Verzeichnis %d/%d' % (no, d[0].size, al or 0, u64(v, 48), u64(v, 40)))
                if bool(u32(v, 56) & 0x10000000) != bool(r.flags & 2):
                    self.e('Datei %d: im Verzeichnis falsche Art' % no)
            if not fn and no >= 24:
                self.e('Datei %d hat keinen Namen' % no)
        for no in self.names:
            self.e('Verzeichniseintraege fuer Satz %d, den es nicht gibt: %r' % (no, list(self.names[no])[:2]))
        self.extend()
        vi = self.files[3][(0x70, '')][0].val
        self.flags = u16(vi, 10)
        if self.flags & 1 and not dirty:
            self.e('Kennzeichen: in Benutzung')
        lg = self.whole(self.files[2][(0x80, '')])
        self.logleer = lg.count(b'\xff') == len(lg)
        if not dirty and not self.logleer and lg[:4] != b'RSTR':
            self.e('$LogFile weder leer noch von Windows')
        return self.err

    def one(self, no, r, benutzt):
        alle = list(r.attrs)
        l = self.listed(r)
        if l:
            alle = [a for a in alle if a.type == 0x20]
            seen = set()
            if [t[0] for t in l] != sorted(t[0] for t in l):
                self.e('Datei %d: Attributliste nicht sortiert' % no)
            for t, low, ref, seq, inst, name in l:
                x = self.recs.get(ref)
                if not x or not x.flags & 1 or x.seq != seq or (ref != no and (x.base != no or x.bseq != r.seq)):
                    raise Bad('Attributliste: Satz %d passt nicht' % ref)
                a = [a for a in x.attrs if a.inst == inst]
                if not a or a[0].type != t or a[0].name != name or a[0].low != low:
                    raise Bad('Attributliste: %x/%d nicht in Satz %d' % (t, inst, ref))
                alle.append(a[0])
                seen.add((ref, inst))
                if ref != no:
                    benutzt.add(ref)
            for ref in {t[2] for t in l} | {no}:
                for a in self.recs[ref].attrs:
                    if (ref, a.inst) not in seen and a.type != 0x20:
                        raise Bad('Attribut %x in Satz %d fehlt in der Liste' % (a.type, ref))
        f = {}
        for a in alle:
            f.setdefault((a.type, a.name), []).append(a)
        for k, v in f.items():
            if not v[0].nonres:
                if len(v) > 1 and k[0] != 0x30:
                    self.e('Datei %d: Attribut %x doppelt' % (no, k[0]))
                continue
            vcn = real = 0
            for a in v:
                if a.low != vcn:
                    raise Bad('Attribut %x: Teil beginnt bei %d statt %d' % (k[0], a.low, vcn))
                vcn = a.high + 1
                for x, lcn, n in a.runs:
                    if lcn is None:
                        continue
                    real += n
                    for c in range(lcn, lcn + n):
                        if c in self.used:
                            self.e('Cluster %d gehoert %r und %r' % (c, self.used[c], (no, k[0])))
                        self.used[c] = (no, k[0])
            h = v[0]
            if no == 8:
                continue
            if h.alloc != vcn * self.cs or not h.init <= h.size <= h.alloc:
                self.e('Datei %d, Attribut %x: belegt %d (%d Cluster), Groesse %d, gueltig %d' % (no, k[0], h.alloc, vcn, h.size, h.init))
            if h.comp is not None and h.comp != real * self.cs:
                self.e('Datei %d, Attribut %x: wirklich belegt %d, angegeben %d' % (no, k[0], real * self.cs, h.comp))
            if not h.flags & 0x80FF and real != vcn:
                self.e('Datei %d, Attribut %x: Luecke ohne Kennzeichen' % (no, k[0]))
        self.files[no] = f

    def tree(self, no, name='$I30'):
        f = self.files[no]
        root = f.get((0x90, name))
        if not root:
            if name == '$I30':
                self.e('Verzeichnis %d ohne $INDEX_ROOT' % no)
            return []
        v = root[0].val
        if u32(v, 8) != self.isz:
            self.e('Verzeichnis %d: Blockgroesse %d' % (no, u32(v, 8)))
        unit = self.cs if self.cs <= self.isz else 512
        al, bm = f.get((0xA0, name)), f.get((0xB0, name))
        alloc = self.whole(al) if al else b''
        bits = self.whole(bm) if bm else b''
        seen, keys, tiefen = set(), [], set()

        def knoten(b, h, tiefe):
            lo, end, al_, fl = u32(b, h), u32(b, h + 4), u32(b, h + 8), b[h + 12]
            if end > al_ or h + al_ > len(b) or lo & 7 or end & 7:
                raise Bad('Block: %d %d %d in %d' % (lo, end, al_, len(b)))
            o, n = h + lo, 0
            while True:
                l, kl, ef = u16(b, o + 8), u16(b, o + 10), b[o + 12]
                if l < 16 or l & 7 or o + l > h + end:
                    raise Bad('Eintrag bei %d' % o)
                if bool(ef & 1) != bool(fl & 1):
                    raise Bad('Eintrag mit falschem Kennzeichen')
                if ef & 1:
                    vcn = u64(b, o + l - 8)
                    if vcn in seen:
                        raise Bad('Block %d zweimal' % vcn)
                    seen.add(vcn)
                    x = vcn * unit
                    d, _ = self.fix(alloc[x:x + self.isz], b'INDX', 'Block %d' % vcn)
                    if u64(d, 16) != vcn:
                        raise Bad('Block %d haelt sich fuer %d' % (vcn, u64(d, 16)))
                    i = x // self.isz
                    if not bits[i >> 3] >> (i & 7) & 1:
                        self.e('Verzeichnis %d: Block %d nicht belegt' % (no, vcn))
                    knoten(d, 24, tiefe + 1)
                else:
                    tiefen.add(tiefe)
                if ef & 2:
                    if o + l != h + end:
                        raise Bad('hinter dem Ende geht es weiter')
                    break
                if 16 + kl > l - (8 if ef & 1 else 0):
                    raise Bad('Schluessel laenger als Eintrag')
                keys.append((b[o + 16:o + 16 + kl], u32(b, o), u16(b, o + 6), bytes(b[o:o + l])))
                n += 1
                o += l
            if not n and tiefe and not ef & 1:
                self.e('Verzeichnis %d: leeres Blatt' % no)
        knoten(v, 16, 0)
        if len(tiefen) > 1:
            self.e('Verzeichnis %d: Blaetter in Tiefe %s' % (no, tiefen))
        n = sum(bin(x).count('1') for x in bits)
        if n != len(seen):
            self.e('Verzeichnis %d: %d Bloecke belegt, %d benutzt' % (no, n, len(seen)))
        if name != '$I30':
            return keys
        last = None
        for k, ref, seq, _ in keys:
            nm = struct.unpack('<%dH' % k[64], k[66:66 + 2 * k[64]])
            s = (tuple(self.up[c] for c in nm), nm)
            if last and last >= s:
                self.e('Verzeichnis %d: %r steht falsch' % (no, k[66:].decode('utf-16le', 'replace')))
            last = s
            if u32(k, 0) != no:
                self.e('Verzeichnis %d: Eintrag gehoert nach %d' % (no, u32(k, 0)))
            d = self.names.setdefault(ref, {})
            key = (no, k[65], k[66:66 + 2 * k[64]])
            if key in d:
                self.e('Verzeichnis %d: Eintrag doppelt' % no)
            d[key] = (seq, k)
        return keys

    def extend(self):
        """$ObjId und $Reparse gegen die Dateien"""
        for name, ix, typ in (('$ObjId', '$O', 0x40), ('$Reparse', '$R', 0xC0)):
            t = [no for no, f in self.files.items() for a in f.get((0x30, ''), [])
                 if a.val[66:].decode('utf-16le', 'replace') == name and u32(a.val, 0) == 11]
            if not t:
                continue
            soll = set()
            for no, f in self.files.items():
                a = f.get((typ, ''))
                if not a or a[0].nonres:
                    continue
                if typ == 0x40:
                    soll.add(a[0].val[:16])
                else:
                    soll.add(a[0].val[:4] + struct.pack('<IHH', no, 0, self.recs[no].seq))
            ist = {k[0] for k in self.tree(t[0], ix)}
            if ist - soll:
                self.e('%s: %d Eintraege ohne Datei' % (name, len(ist - soll)))


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('abbild')
    p.add_argument('--offset', type=int, default=0)
    p.add_argument('--dirty', action='store_true')
    a = p.parse_args()
    try:
        v = Vol(a.abbild, a.offset)
        e = v.check(a.dirty)
    except Bad as x:
        print('FEHLER', x)
        sys.exit(1)
    for x in e[:40]:
        print(x)
    print('%d Dateien, %d Cluster zu %d frei, %d Fehler' % (len(v.files), v.free, v.cs, len(e)))
    sys.exit(bool(e))
