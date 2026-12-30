#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
mkhpfs.py - HPFS-Datentraeger fuer Abbilder anlegen (AT-DOS 6.6)

Linux hat kein mkfs.hpfs; zum Bauen der Abbilder und fuer Tests legt
dieses Werkzeug ein HPFS an (Aufbau wie OS/2 1.2: Bootblock 0-15,
Superblock 16, Spareblock 17, Bitmaps je 8-MB-Band, Verzeichnisband,
Codepage 437) und kopiert auf Wunsch einen Verzeichnisbaum hinein.
Eigener Code; Aufbau nachgelesen in "Inside the HPFS" (MSJ 9/1989)
und im Header fs/hpfs/hpfs.h von Linux (nur als Nachschlagewerk).

  mkhpfs.py ABBILD --sectors N [--offset S] [--label NAME] [--serial X]
            [--boot BOOTBLOCK.BIN] [--add VERZEICHNIS] [--geometry H,S]

--offset: Startsektor der Partition im Abbild (Partitionstabelle legt
der Aufrufer an); das Abbild wird bei Bedarf verlaengert.
--boot: bis 8 KB Bootcode; der BPB (Byte 3-61) bleibt der eigene.
"""
import os, struct, sys, time, argparse

SB_MAGIC, SB_MAGIC1 = 0xF995E849, 0xFA53E9C5
SP_MAGIC, SP_MAGIC1 = 0xF9911849, 0xFA5229C5
DNODE_MAGIC, FNODE_MAGIC = 0x77E40AAE, 0xF7E40AAE
CP_DIR_MAGIC, CP_DATA_MAGIC = 0x494521F7, 0x894521F7
BAND = 0x4000

# Grossschreibung 80h-FFh fuer Codepage 437 (wie COUNTRY.SYS von MS-DOS)
UP437 = list(range(0x80, 0x100))
for a, b in {0x81: 0x9A, 0x82: 0x45, 0x83: 0x41, 0x84: 0x8E, 0x85: 0x41,
             0x86: 0x8F, 0x87: 0x80, 0x88: 0x45, 0x89: 0x45, 0x8A: 0x45,
             0x8B: 0x49, 0x8C: 0x49, 0x8D: 0x49, 0x91: 0x92, 0x93: 0x4F,
             0x94: 0x99, 0x95: 0x4F, 0x96: 0x55, 0x97: 0x55, 0x98: 0x59,
             0xA0: 0x41, 0xA1: 0x49, 0xA2: 0x4F, 0xA3: 0x55, 0xA4: 0xA5}.items():
    UP437[a - 0x80] = b


def upc(c):
    if c < 128 or c == 255:
        return c - 32 if 97 <= c <= 122 else c
    return UP437[c - 128]


def name_key(n):
    return [upc(c) for c in n]


def is_long(n):
    s = n.decode('latin-1')
    base, dot, ext = s.partition('.')
    bad = set(' "*+,/:;<=>?[\\]|')
    if not base or len(base) > 8 or '.' in ext or len(ext) > 3:
        return 1
    return 1 if any(ch in bad for ch in s.replace('.', '', 1)) else 0


def bitmap_loc(band, n):
    """Sektor der 4-Sektor-Bitmap von Band 'band' (wie OS/2)"""
    if band == 0:
        return 0x18
    if band & 1:
        return min((band + 1) * BAND, n) - 4
    return band * BAND


class HPFS:
    def __init__(self, n, label=b'', serial=0, geometry=(16, 63), hidden=0):
        self.n = n
        self.img = {}                  # Sektor -> bytes(512)
        self.free = bytearray([1]) * n
        self.now = int(time.time())
        self.label, self.serial, self.geom, self.hidden = label, serial, geometry, hidden
        nb = (n + BAND - 1) // BAND
        self.nbands = nb
        for s in range(0, 0x18):
            self.free[s] = 0
        self.free[n - 1] = 0           # wie UHPFS /FORMAT: Linux liest sonst
                                       # hinter einer Datei bis zum Ende eine
                                       # Bitmap zu viel
        for b in range(nb):
            loc = bitmap_loc(b, n)
            for s in range(loc, loc + 4):
                self.free[s] = 0
        self.bmpdir = self.alloc(4, near=0x14, align=4)
        self.hotfix = self.alloc(4, near=0x1C, align=4)
        self.spares = self.alloc(16, near=0x1C)
        self.badlist = self.alloc(4, near=0x1C, align=4)
        self.cpdir = self.alloc(1, near=0x1C)
        self.cpdata = self.alloc(1, near=0x1C)
        self.uidtab = self.alloc(8, near=0x1C)
        # Verzeichnisband in der Mitte, ~2 % (hoechstens 4096 Dnodes = 16384
        # Sektoren, mehr lehnt Linux ab)
        nd = max(8, min(n // 50 // 4, 0x1000)) * 4
        mid = (n // 2) & ~3
        self.dbstart = self.alloc(nd, near=mid, align=4)
        self.dbn = nd
        self.dbfree = bytearray([1]) * (nd // 4)
        self.dbbmp = self.alloc(4, near=mid, align=4)
        self.nspd = 8                  # Reserve-Dnodes (Spareblock)
        self.spare_dn = [self.alloc(4, near=mid, align=4) for _ in range(self.nspd)]
        # Stammverzeichnis: Fnode vor dem Band, Dnode im Band
        self.root = self.alloc(1, near=self.dbstart - 8)
        self.dirs = {}                 # fnode -> [Eintraege]
        self.dirs[self.root] = []
        self.fnodes = {}               # fnode -> (name, up, isdir, size, runs)
        self.fnodes[self.root] = (b'', self.root, True, 0, [])

    # ---- Belegung ------------------------------------------------------
    def alloc(self, cnt, near=0, align=1):
        n = self.n
        for start in list(range(near, n)) + list(range(0, near)):
            if start % align or start + cnt > n:
                continue
            if all(self.free[start:start + cnt]):
                for s in range(start, start + cnt):
                    self.free[s] = 0
                return start
        raise SystemExit('mkhpfs: Datentraeger voll')

    def alloc_run(self, cnt, near):
        """bis zu 8 Bereiche fuer cnt Sektoren -> [(Laenge, Sektor)]"""
        runs, left, pos = [], cnt, near
        while left:
            s = pos
            while s < self.n and not self.free[s]:
                s += 1
            if s >= self.n:
                if pos == 0:
                    raise SystemExit('mkhpfs: Datentraeger voll')
                pos = 0
                continue
            e = s
            while e < self.n and self.free[e] and e - s < left:
                e += 1
            for x in range(s, e):
                self.free[x] = 0
            runs.append((e - s, s))
            left -= e - s
            pos = e
            if len(runs) > 8:
                raise SystemExit('mkhpfs: Datei zu zerstueckelt')
        return runs

    def alloc_dnode(self):
        for i, f in enumerate(self.dbfree):
            if f:
                self.dbfree[i] = 0
                return self.dbstart + 4 * i
        return self.alloc(4, align=4)

    def put(self, sec, data):
        assert len(data) % 512 == 0
        for i in range(len(data) // 512):
            self.img[sec + i] = bytes(data[i * 512:(i + 1) * 512])

    # ---- Dateien ---------------------------------------------------------
    def add_file(self, dirfn, name, data, attr=0x20, mtime=None):
        cnt = (len(data) + 511) // 512
        runs = self.alloc_run(cnt, near=dirfn + 1) if cnt else []
        fno = self.alloc(1, near=runs[0][1] - 1 if runs else dirfn)
        pos = 0
        for ln, s in runs:
            chunk = data[pos * 512:(pos + ln) * 512]
            chunk += b'\0' * (ln * 512 - len(chunk))
            self.put(s, chunk)
            pos += ln
        self.fnodes[fno] = (name, dirfn, False, len(data), runs)
        self.dirs[dirfn].append((name, fno, attr, len(data), mtime or self.now, False))
        return fno

    def add_dir(self, dirfn, name, mtime=None):
        fno = self.alloc(1, near=self.dbstart - 8)
        self.fnodes[fno] = (name, dirfn, True, 0, [])
        self.dirs[fno] = []
        self.dirs[dirfn].append((name, fno, 0x10, 0, mtime or self.now, True))
        return fno

    def add_tree(self, dirfn, host):
        for e in sorted(os.listdir(host)):
            p = os.path.join(host, e)
            nm = e.encode('cp437', 'replace')
            mt = int(os.path.getmtime(p))
            if os.path.isdir(p):
                self.add_tree(self.add_dir(dirfn, nm, mt), p)
            else:
                with open(p, 'rb') as f:
                    self.add_file(dirfn, nm, f.read(), mtime=mt)

    # ---- Schreiben -------------------------------------------------------
    def dirent(self, name, fno, attr, size, t, isdir, first=False, last=False, down=0):
        ln = ((31 + len(name) + 3) & ~3) + (4 if down else 0)
        fl = (1 if first else 0) | (4 if down else 0) | (8 if last else 0)
        at = attr & 0x37
        if not first and not last and is_long(name):
            at |= 0x40
        e = struct.pack('<HBBIIIIIIBBB', ln, fl, at, fno, t, size, t, t, 0, 0, 0, len(name)) + name
        e += b'\0' * (ln - len(e))
        if down:
            e = e[:-4] + struct.pack('<I', down)
        return e

    def write_dir(self, fno):
        ents = sorted(self.dirs[fno], key=lambda e: name_key(e[0]))
        recs = [self.dirent(b'\1\1', fno, 0x10, 0, self.now, True, first=True)]
        recs += [self.dirent(*e) for e in ents]
        root = self.build_tree(recs, fno)
        return root

    def build_tree(self, recs, fno):
        """Dnode-B-Baum von unten nach oben aus sortierten Eintraegen:
        Gruppen je Dnode, die Trenner dazwischen wandern eine Ebene hoeher
        und zeigen dort auf die Gruppe links von ihnen; die Gruppe rechts
        vom letzten Trenner haengt am Schluss-Eintrag des Elternknotens."""
        CAP = 2048 - 20 - 36
        tail = None
        while True:
            groups, seps, cur, used = [], [], [], 0
            for r in recs:
                if used + len(r) > CAP and cur:
                    groups.append(cur)
                    seps.append(r)
                    cur, used = [], 0
                    continue
                cur.append(r)
                used += len(r)
            if not cur and len(groups[-1]) > 1:
                # letzter Eintrag wurde Trenner: rechte Gruppe waere leer
                # (Dnode nur mit Schluss-Eintrag, hpfsck "Dnode leer") -
                # der vorletzte Eintrag wird Trenner, der alte rechts allein
                cur = [seps.pop()]
                seps.append(groups[-1].pop())
            groups.append(cur)
            tails = [self.down_of(sp) if sp[2] & 4 else None for sp in seps] + [tail]
            nodes = [self.alloc_dnode() for _ in groups]
            root = len(groups) == 1
            for i, g in enumerate(groups):
                self.pending.append([nodes[i], g, tails[i], fno if root else None])
            if root:
                return nodes[0]
            recs = [self.with_down(self.strip_down(sp) if sp[2] & 4 else sp, nodes[i])
                    for i, sp in enumerate(seps)]
            tail = nodes[-1]

    @staticmethod
    def with_down(r, d):
        ln = struct.unpack_from('<H', r)[0] + 4
        b = bytearray(r) + b'\0' * 4
        struct.pack_into('<H', b, 0, ln)
        b[2] |= 4
        struct.pack_into('<I', b, ln - 4, d)
        return bytes(b)

    @staticmethod
    def down_of(r):
        return struct.unpack_from('<I', r, len(r) - 4)[0]

    @staticmethod
    def strip_down(r):
        ln = struct.unpack_from('<H', r)[0] - 4
        b = bytearray(r[:ln])
        struct.pack_into('<H', b, 0, ln)
        b[2] &= ~4
        return bytes(b)

    def flush_dnodes(self):
        # Eltern ermitteln (up): Kinder ueber die Zeiger
        parent = {}
        for dn, ents, tail, rootfn in self.pending:
            for r in ents:
                if r[2] & 4:
                    parent[self.down_of(r)] = dn
            if tail:
                parent[tail] = dn
        for dn, ents, tail, rootfn in self.pending:
            end = self.dirent(b'\xff', 0, 0, 0, 0, False, last=True, down=tail or 0)
            body = b''.join(ents) + end
            d = bytearray(2048)
            struct.pack_into('<II', d, 0, DNODE_MAGIC, 20 + len(body))
            d[8] = 1 if rootfn is not None else 0
            struct.pack_into('<II', d, 12, rootfn if rootfn is not None else parent[dn], dn)
            d[20:20 + len(body)] = body
            self.put(dn, d)

    def fnode(self, fno):
        name, up, isdir, size, runs = self.fnodes[fno]
        f = bytearray(512)
        struct.pack_into('<I', f, 0, FNODE_MAGIC)
        f[12] = len(name)
        f[13:13 + min(15, len(name))] = name[:15]
        struct.pack_into('<I', f, 28, up)
        if isdir:
            struct.pack_into('<H', f, 54, 0x100)
            f[56:64] = struct.pack('<BBBBBBH', 0, 0, 0, 0, 7, 1, 0x14)
            struct.pack_into('<III', f, 64, 0xFFFFFFFF, 0, self.dirroot[fno])
        else:
            f[56:64] = struct.pack('<BBBBBBH', 0, 0, 0, 0, 8 - len(runs), len(runs), 8 + 12 * len(runs))
            fs = 0
            for i, (ln, s) in enumerate(runs):
                struct.pack_into('<III', f, 64 + 12 * i, fs, ln, s)
                fs += ln
            struct.pack_into('<I', f, 160, size)
        struct.pack_into('<H', f, 184, 0xC4)
        self.put(fno, f)

    def finish(self, boot=None):
        n = self.n
        self.dirroot = {}
        self.pending = []
        for fno in self.dirs:
            self.dirroot[fno] = self.write_dir(fno)
        self.flush_dnodes()
        for fno in self.fnodes:
            self.fnode(fno)
        # Bootsektor (BPB wie FAT, Kennung 28h und "HPFS    ")
        b = bytearray(512 * 16)
        if boot:
            b[:len(boot)] = boot
        b[0:3] = b[0:3] if boot else b'\xEB\x3C\x90'
        b[3:11] = os.environ.get('ATDOS_OEM', 'ATDOS').encode()[:8].ljust(8)  # build.sh, aus VERSION
        struct.pack_into('<HBHBHHBHHHII', b, 11, 512, 1, 1, 0, 0, n if n < 65536 else 0,
                         0xF8, 0, self.geom[1], self.geom[0], self.hidden, n if n >= 65536 else n)
        b[36], b[37], b[38] = 0x80, 0, 0x28
        struct.pack_into('<I', b, 39, self.serial)
        b[43:54] = (self.label[:11] + b' ' * 11)[:11]
        b[54:62] = b'HPFS    '
        b[510], b[511] = 0x55, 0xAA
        self.put(0, b)
        # Superblock
        s = bytearray(512)
        self.free[0x12] = self.free[0x13] = 0
        struct.pack_into('<IIBBHIIIIIIIIIIIII', s, 0, SB_MAGIC, SB_MAGIC1, 2, 2, 0, self.root, n, 0,
                         self.bmpdir, 0, self.badlist, 0, 0, 0, self.dbn, self.dbstart,
                         self.dbstart + self.dbn - 1, self.dbbmp)
        s[64:64 + 32] = (self.label[:32] + b'\0' * 32)[:32]
        struct.pack_into('<I', s, 96, self.uidtab)
        self.put(16, s)
        # Spareblock
        p = bytearray(512)
        struct.pack_into('<II', p, 0, SP_MAGIC, SP_MAGIC1)
        p[8] = 0                       # sauber
        struct.pack_into('<IIIIIII', p, 12, self.hotfix, 0, 16, self.nspd, self.nspd, self.cpdir, 1)
        for i, d in enumerate(self.spare_dn):
            struct.pack_into('<I', p, 0x68 + 4 * i, d)
        self.put(17, p)
        # Hotfix-Liste: from[16] (leer), to[16] = Ersatzsektoren
        h = bytearray(2048)
        for i in range(16):
            struct.pack_into('<I', h, 64 + 4 * i, self.spares + i)
        self.put(self.hotfix, h)
        self.put(self.badlist, bytes(2048))
        self.put(self.uidtab, bytes(4096))
        # Codepage 437; Pruefsumme ueber den Eintrag (136 Byte), sonst
        # verwirft CHKDSK von NT 3.51 jede Datei
        e = struct.pack('<HHH', 0, 437, 0) + bytes(UP437) + b'\0\0'
        ps = 0
        for x in e:
            ps = (ps + x) & 0xFFFFFFFF
            ps = (ps << 7 | ps >> 25) & 0xFFFFFFFF
        c = bytearray(512)
        struct.pack_into('<IIII', c, 0, CP_DIR_MAGIC, 1, 0, 0)
        struct.pack_into('<HHIIHH', c, 16, 0, 437, ps, self.cpdata, 0, 0)
        self.put(self.cpdir, c)
        c = bytearray(512)
        struct.pack_into('<II', c, 0, CP_DATA_MAGIC, 1)
        struct.pack_into('<I', c, 8, ps)
        struct.pack_into('<HHH', c, 20, 26, 0, 0)
        c[26:162] = e
        self.put(self.cpdata, c)
        # Verzeichnisband-Bitmap (1 = frei)
        db = bytearray(2048)
        for i, f in enumerate(self.dbfree):
            if f:
                db[i >> 3] |= 1 << (i & 7)
        self.put(self.dbbmp, db)
        # Bitmaps je Band und Verzeichnis der Bitmaps
        bd = bytearray(2048)
        for band in range(self.nbands):
            bm = bytearray(2048)
            for i in range(BAND):
                s_ = band * BAND + i
                if s_ < n and self.free[s_]:
                    bm[i >> 3] |= 1 << (i & 7)
            loc = bitmap_loc(band, n)
            self.put(loc, bm)
            struct.pack_into('<I', bd, 4 * band, loc)
        self.put(self.bmpdir, bd)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('image')
    ap.add_argument('--sectors', type=int, required=True)
    ap.add_argument('--offset', type=int, default=0)
    ap.add_argument('--label', default='ATDOS')
    ap.add_argument('--serial', type=lambda x: int(x, 0), default=None)
    ap.add_argument('--boot')
    ap.add_argument('--add')
    ap.add_argument('--geometry', default='16,63')
    a = ap.parse_args()
    if a.sectors > 0x7FFFFF00:
        sys.exit('mkhpfs: zu gross')
    h, s = (int(x) for x in a.geometry.split(','))
    serial = a.serial if a.serial is not None else (int(time.time()) * 2654435761) & 0xFFFFFFFF
    fs = HPFS(a.sectors, a.label.upper().encode('cp437'), serial, (h, s), a.offset)
    if a.add:
        fs.add_tree(fs.root, a.add)
    boot = open(a.boot, 'rb').read() if a.boot else None
    if boot and len(boot) > 8192:
        sys.exit('mkhpfs: Bootcode ueber 8 KB')
    fs.finish(boot)
    mode = 'r+b' if os.path.exists(a.image) else 'w+b'
    with open(a.image, mode) as f:
        f.seek(0, 2)
        need = (a.offset + a.sectors) * 512
        if f.tell() < need:
            f.truncate(need)
        for sec in sorted(fs.img):
            f.seek((a.offset + sec) * 512)
            f.write(fs.img[sec])


if __name__ == '__main__':
    main()
