#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
hpfsck.py - HPFS-Datentraeger pruefen (Tests fuer HPFS.IFS, AT-DOS 6.6)

  hpfsck.py ABBILD [--offset S] [--list]

Prueft, ohne zu schreiben: Super-/Spareblock, Dnode-Baeume (Magie, self,
up, Wurzel-Kennung, Laengen, Sortierung ohne Gross/Klein, Schluss-
eintraege, Zeiger nach unten), Fnodes (Magie, up, Name, B+-Baum mit
Anodes, Bereiche lueckenlos, Groesse im Eintrag = Groesse im Fnode) und
die Bitmaps: jeder benutzte Sektor muss belegt sein, jeder belegte
benutzt (sonst "verloren"). Rueckgabe 0 = sauber, 1 = Fehler.
Eigener Code, Aufbau wie in tools/mkhpfs.py.
"""
import struct, sys, argparse

BAND = 0x4000


class Err(Exception):
    pass


class Check:
    def __init__(self, f, off):
        self.f, self.off = f, off
        self.errors, self.warn = [], []
        self.used = {}                  # Sektor -> wofuer
        self.nfiles = self.ndirs = 0
        self.up = None

    def sec(self, s, n=1):
        self.f.seek((self.off + s) * 512)
        d = self.f.read(512 * n)
        if len(d) != 512 * n:
            raise Err('Sektor %d nicht lesbar' % s)
        return d

    def err(self, m):
        self.errors.append(m)

    def use(self, s, n, what):
        for x in range(s, s + n):
            if x in self.used:
                self.err('Sektor %d doppelt: %s und %s' % (x, self.used[x], what))
            self.used[x] = what

    def upc(self, c):
        if c < 128 or c == 255:
            return c - 32 if 97 <= c <= 122 else c
        return self.up[c - 128]

    def key(self, n):
        return [self.upc(c) for c in n]

    # ---- Struktur ---------------------------------------------------------
    def run(self, listing):
        sb = self.sec(16)
        if struct.unpack_from('<I', sb)[0] != 0xF995E849:
            raise Err('kein HPFS-Superblock')
        self.root, self.n = struct.unpack_from('<II', sb, 12)
        self.bmpdir, = struct.unpack_from('<I', sb, 24)
        self.badlist, = struct.unpack_from('<I', sb, 32)
        dbn, self.dbs, self.dbe, self.dbbmp = struct.unpack_from('<IIII', sb, 48)
        sp = self.sec(17)
        if struct.unpack_from('<I', sp)[0] != 0xF9911849:
            raise Err('kein Spareblock')
        self.dirty = sp[8] & 1
        hotfix, _, nhot, nspd, _, cpdir, ncp = struct.unpack_from('<IIIIIII', sp, 12)
        self.use(0, 0x18, 'Boot/Super/Spare')
        nb = (self.n + BAND - 1) // BAND
        nbd = (nb + 511) // 512 * 4     # ab 4 GB mehr als vier Sektoren
        self.use(self.bmpdir, nbd, 'Bitmap-Verzeichnis')
        bd = self.sec(self.bmpdir, nbd)
        self.bmlocs = [struct.unpack_from('<I', bd, 4 * b)[0] for b in range(nb)]
        for b, l in enumerate(self.bmlocs):
            self.use(l, 4, 'Bitmap %d' % b)
        self.use(hotfix, 4, 'Hotfix')
        hf = self.sec(hotfix, 4)
        for i in range(nhot):
            self.use(struct.unpack_from('<I', hf, 64 + 4 * i)[0], 1, 'Ersatzsektor')
        l = self.badlist                # Kette: naechster Block, 511 Sektoren
        nbad = 0
        for i in range(4096):
            self.use(l, 4, 'Schadliste')
            bl = struct.unpack('<512I', self.sec(l, 4))
            for x in bl[1:]:
                if x:
                    self.use(x, 1, 'fehlerhafter Sektor')
                    nbad += 1
            l = bl[0]
            if not l:
                break
        if nbad != struct.unpack_from('<I', sb, 20)[0]:
            self.err('Anzahl fehlerhafter Sektoren im Superblock')
        for i in range(nspd):
            self.use(struct.unpack_from('<I', sp, 0x68 + 4 * i)[0], 4, 'Reserve-Dnode')
        self.up = list(range(0x80, 0x100))
        if cpdir and ncp:
            self.use(cpdir, 1, 'Codepage-Verzeichnis')
            cd = self.sec(cpdir)
            cps, = struct.unpack_from('<I', cd, 24)
            self.use(cps, 1, 'Codepage-Daten')
            cdat = self.sec(cps)
            o, = struct.unpack_from('<H', cdat, 20)
            self.up = list(cdat[o + 6:o + 6 + 128])
            ps = 0                      # sonst verwirft CHKDSK von NT alles
            for x in cdat[o:o + 136]:
                ps = (ps + x) & 0xFFFFFFFF
                ps = (ps << 7 | ps >> 25) & 0xFFFFFFFF
            if not ps == struct.unpack_from('<I', cd, 20)[0] == struct.unpack_from('<I', cdat, 8)[0]:
                self.err('Pruefsumme der Codepage-Tabelle')
        uid, = struct.unpack_from('<I', sb, 96)
        if not uid:                     # Abbilder von mkhpfs vor dem 09.12.2026
            uid, = struct.unpack_from('<I', sb, 104)
        if uid:
            self.use(uid, 8, 'Benutzertabelle')
        # Verzeichnisband
        self.use(self.dbs, self.dbe - self.dbs + 1, 'Verzeichnisband')
        self.use(self.dbbmp, 4, 'Band-Bitmap')
        self.dbmap = self.sec(self.dbbmp, 4)
        self.dn_used = set()
        self.dir(self.root, self.root, b'', listing)
        self.bitmaps()

    def dir(self, fno, parent, path, listing, depth=0):
        if depth > 40:
            self.err('Verzeichnisse zu tief: %r' % path)
            return
        fn = self.fnode(fno, parent, True, path)
        if fn is None:
            return
        self.ndirs += 1
        droot, = struct.unpack_from('<I', fn, 64 + 8)
        ents = []
        self.dnode(droot, fno, True, fno, ents, path, [None, None])
        for de in ents:
            ln, fl, at, fnode, mt, size = struct.unpack_from('<HBBIII', de)
            nm = de[31:31 + de[30]]
            if fl & 1:
                if fnode != fno:
                    self.err('%r: ^A^A zeigt auf %d' % (path, fnode))
                continue
            p = path + b'\\' + nm
            if listing:
                print(p.decode('cp437'), size if not at & 0x10 else '<DIR>')
            if at & 0x10:
                self.dir(fnode, fno, p, listing, depth + 1)
            else:
                self.nfiles += 1
                f = self.fnode(fnode, fno, False, p)
                if f is not None:
                    fs, = struct.unpack_from('<I', f, 160)
                    if fs != size:
                        self.err('%r: Groesse Eintrag %d, Fnode %d' % (p, size, fs))
                    self.extents(fnode, f, fs, p)

    def fnode(self, fno, parent, isdir, path):
        if not 0 < fno < self.n:
            self.err('%r: Fnode %d ausserhalb' % (path, fno))
            return None
        self.use(fno, 1, 'Fnode %r' % path)
        f = self.sec(fno)
        if struct.unpack_from('<I', f)[0] != 0xF7E40AAE:
            self.err('%r: Fnode %d ohne Magie' % (path, fno))
            return None
        if fno != self.root:
            up, = struct.unpack_from('<I', f, 28)
            if up != parent:
                self.err('%r: Fnode up %d statt %d' % (path, up, parent))
            nm = path.rsplit(b'\\', 1)[-1]
            if f[12] != len(nm) or f[13:13 + min(15, len(nm))] != nm[:15]:
                self.err('%r: Name im Fnode %r' % (path, f[13:13 + min(15, f[12])]))
        fl, = struct.unpack_from('<H', f, 54)
        if bool(fl & 0x100) != isdir:
            self.err('%r: Verzeichnis-Kennung im Fnode falsch' % path)
        el, es = struct.unpack_from('<II', f, 44)
        if el and es:
            if fl & 2:
                self.warn.append('%r: EAs in Anode (nicht geprueft)' % path)
            else:
                self.use(es, (el + 511) // 512, 'EA %r' % path)
        return f

    def extents(self, fno, f, size, path):
        runs = []
        self.btree(f, 56, 64, 8, 12, fno, True, runs, path, 0)
        pos = 0
        for fs, ln, dk in runs:
            if fs != pos:
                self.err('%r: Bereich bei %d statt %d' % (path, fs, pos))
            if ln == 0:
                self.err('%r: Bereich der Laenge 0' % path)
            self.use(dk, ln, 'Daten %r' % path)
            pos = fs + ln
        if pos != (size + 511) // 512:
            self.err('%r: %d Sektoren belegt, Groesse %d' % (path, pos, size))

    def btree(self, buf, ho, eo, lcap, icap, me, isf, runs, path, depth):
        fl, nfree, nused, ff = buf[ho], buf[ho + 4], buf[ho + 5], struct.unpack_from('<H', buf, ho + 6)[0]
        if depth > 8:
            self.err('%r: Bereichsbaum zu tief' % path)
            return
        if fl & 0x80:
            if nfree + nused != icap or ff != 8 + 8 * nused:
                self.err('%r: innerer Knoten %d: %d/%d/%d' % (path, me, nfree, nused, ff))
            for i in range(nused):
                fsn, a = struct.unpack_from('<II', buf, eo + 8 * i)
                if i == nused - 1 and fsn != 0xFFFFFFFF:
                    self.err('%r: letzter innerer Eintrag %08x' % (path, fsn))
                self.use(a, 1, 'Anode %r' % path)
                an = self.sec(a)
                m, self_, up = struct.unpack_from('<III', an)
                if m != 0x37E40AAE or self_ != a or up != me:
                    self.err('%r: Anode %d: Magie/self/up %08x/%d/%d' % (path, a, m, self_, up))
                    continue
                n0 = len(runs)
                self.btree(an, 12, 20, 40, 60, a, False, runs, path, depth + 1)
                if fsn != 0xFFFFFFFF and runs and runs[-1][0] + runs[-1][1] != fsn:
                    self.err('%r: Anode %d endet nicht bei %d' % (path, a, fsn))
        else:
            if nfree + nused != lcap or ff != 8 + 12 * nused:
                self.err('%r: Blatt %d: %d/%d/%d' % (path, me, nfree, nused, ff))
            for i in range(nused):
                runs.append(struct.unpack_from('<III', buf, eo + 12 * i))

    def dnode(self, d, up, isroot, dirfn, ents, path, bounds, depth=0):
        if depth > 30:
            self.err('%r: Dnode-Baum zu tief' % path)
            return
        if d % 4:
            self.err('%r: Dnode %d nicht durch 4 teilbar' % (path, d))
            return
        if self.dbs <= d <= self.dbe:
            i = (d - self.dbs) // 4
            if self.dbmap[i >> 3] & (1 << (i & 7)):
                self.err('%r: Dnode %d im Band als frei markiert' % (path, d))
            if d in self.dn_used:
                self.err('Dnode %d doppelt' % d)
            self.dn_used.add(d)
        else:
            self.use(d, 4, 'Dnode %r' % path)
        b = self.sec(d, 4)
        m, ff = struct.unpack_from('<II', b)
        r = b[8] & 1
        u, s = struct.unpack_from('<II', b, 12)
        if m != 0x77E40AAE or s != d:
            self.err('%r: Dnode %d Magie/self' % (path, d))
            return
        if u != up:
            self.err('%r: Dnode %d up %d statt %d' % (path, d, u, up))
        if r != (1 if isroot else 0):
            self.err('%r: Dnode %d Wurzel-Kennung %d' % (path, d, r))
        if not 52 <= ff <= 2048:
            self.err('%r: Dnode %d first_free %d' % (path, d, ff))
            return
        o, downs, cnt = 20, None, 0
        while o < ff:
            ln, fl = struct.unpack_from('<HB', b, o)
            nl = b[o + 30]
            dn = 1 if fl & 4 else 0
            if ln != ((31 + nl + 4 * dn + 3) & ~3) or o + ln > ff:
                self.err('%r: Dnode %d Eintrag bei %d Laenge %d' % (path, d, o, ln))
                return
            if downs is None:
                downs = dn
            elif downs != dn:
                self.err('%r: Dnode %d Zeiger nach unten gemischt' % (path, d))
            if dn:
                self.dnode(struct.unpack_from('<I', b, o + ln - 4)[0], d, False, dirfn, ents,
                           path, bounds, depth + 1)
            if fl & 8:
                if o + ln != ff:
                    self.err('%r: Dnode %d Schlusseintrag nicht am Ende' % (path, d))
                if not isroot and cnt == 0 and not dn:
                    self.err('%r: Dnode %d leer' % (path, d))
                break
            e = b[o:o + ln]
            if not fl & 1:
                k = self.key(e[31:31 + nl])
                if bounds[0] is not None and k <= bounds[0]:
                    self.err('%r: Reihenfolge %r nach %r' % (path, e[31:31 + nl], bounds[1]))
                bounds[0], bounds[1] = k, e[31:31 + nl]
            ents.append(e)
            cnt += 1
            o += ln
        else:
            self.err('%r: Dnode %d ohne Schlusseintrag' % (path, d))

    def bitmaps(self):
        free = 0
        for b, l in enumerate(self.bmlocs):
            bm = self.sec(l, 4)
            for i in range(BAND):
                s = b * BAND + i
                if s >= self.n:
                    break
                isfree = bm[i >> 3] & (1 << (i & 7))
                if isfree:
                    free += 1
                    if s in self.used:
                        self.err('Sektor %d benutzt (%s), aber frei markiert' % (s, self.used[s]))
                elif s not in self.used and s != self.n - 1:   # Reserve (FORMAT)
                    self.err('Sektor %d belegt, aber unbenutzt (verloren)' % s)
        self.free = free
        nd = (self.dbe - self.dbs + 1) // 4
        for i in range(nd):
            if not self.dbmap[i >> 3] & (1 << (i & 7)) and self.dbs + 4 * i not in self.dn_used:
                self.err('Band-Dnode %d belegt, aber unbenutzt (verloren)' % (self.dbs + 4 * i))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('image')
    ap.add_argument('--offset', type=int, default=0)
    ap.add_argument('--list', action='store_true')
    a = ap.parse_args()
    with open(a.image, 'rb') as f:
        c = Check(f, a.offset)
        try:
            c.run(a.list)
        except Err as e:
            print('hpfsck:', e)
            sys.exit(1)
    for w in c.warn:
        print('Hinweis:', w)
    for e in c.errors[:50]:
        print('FEHLER:', e)
    print('%d Verzeichnisse, %d Dateien, %d Sektoren frei, %s, %d Fehler' %
          (c.ndirs, c.nfiles, c.free, 'nicht sauber' if c.dirty else 'sauber', len(c.errors)))
    sys.exit(1 if c.errors else 0)


if __name__ == '__main__':
    main()
