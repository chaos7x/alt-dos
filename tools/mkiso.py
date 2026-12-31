#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
mkiso.py - startfaehige Setup-CD fuer AT-DOS (6.6, wie Windows NT/2000)

Legt ein ISO-9660-Abbild (Stufe 1: Namen 8.3, Verzeichnisse bis 8
Zeichen; laengere Namen bekommen dort STAMM~n.EXT) mit Joliet-Baum (lange
Namen wie auf den Disketten, ISO9660.IFS nimmt ihn) aus einem
Verzeichnisbaum an und macht es per El Torito ohne
Emulation startfaehig: das BIOS laedt die ersten 2 KB des Startblocks
(boot/cdboot.asm) nach 0000:7C00. Eigener Code statt genisoimage/xorriso,
damit die CI kein weiteres Paket braucht (wie mkhpfs.py, mkvhd.py).
Aufbau nach ECMA-119 (ISO 9660) und der El-Torito-Spezifikation 1.0
(Phoenix/IBM, 1995).

  mkiso.py ABBILD --tree VERZEICHNIS [--boot CDBOOT.BIN] [--label NAME]
           [--efi FAT-ABBILD]

--efi (7.x): zweiter Eintrag im Boot-Katalog fuer UEFI, ein FAT12-Abbild mit
EFI\BOOT\BOOTX64.EFI. Es bekommt als Seriennummer die Kennung der CD
(Uhrzeit XOR Groesse), daran erkennt der Kernel das Startlaufwerk.

Ohne --boot entsteht eine reine Daten-CD (tools/mkzusatz.py).

Der Startblock und der Boot-Katalog stehen in keinem Verzeichnis. Datum
aller Eintraege: Aenderungszeit der Datei (fuer reproduzierbare Abbilder
mit SOURCE_DATE_EPOCH als Erstellungszeit des Datentraegers).
"""
import argparse
import os
import struct
import sys
import time

BS = 2048
AUSLAUF = 150                           # Bloecke, 300 KB


def both16(v):
    return struct.pack('<H', v) + struct.pack('>H', v)


def both32(v):
    return struct.pack('<I', v) + struct.pack('>I', v)


def dirdate(t):
    g = time.gmtime(t)
    return bytes([g.tm_year - 1900, g.tm_mon, g.tm_mday, g.tm_hour, g.tm_min, g.tm_sec, 0])


def voldate(t):
    g = time.gmtime(t)
    return time.strftime('%Y%m%d%H%M%S', g).encode() + b'00' + b'\0'


OK83 = set('ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_')


def is83(name, isdir):
    base, dot, ext = name.partition('.')
    if isdir:
        good = not dot and 1 <= len(base) <= 8
    else:
        good = 1 <= len(base) <= 8 and len(ext) <= 3 and '.' not in ext
    return good and set(base + ext) <= OK83


def alias83(name, isdir, taken):
    """Name fuer den ISO-9660-Baum (Stufe 1): STAMM~n.EXT wie Windows 95"""
    if is83(name, isdir):
        return name
    base, _, ext = name.rpartition('.') if not isdir and '.' in name else (name, '', '')
    clean = lambda t: ''.join(c if c in OK83 else '_' for c in t)
    base, ext = clean(base), clean(ext)[:3]
    for n in range(1, 100000):
        sfx = '~%d' % n
        a = base[:8 - len(sfx)] + sfx + ('.' + ext if ext else '')
        if a not in taken:
            return a
    sys.exit('mkiso.py: kein Ersatzname fuer %s' % name)


class Node:
    def __init__(self, path, name, parent):
        self.path, self.name, self.parent = path, name, parent
        self.jname = name               # Name im Joliet-Baum
        self.jlba = self.jsize = 0
        self.isdir = os.path.isdir(path)
        self.kids = []
        self.lba = 0
        self.size = 0
        self.mtime = os.stat(path).st_mtime
        self.num = 0                    # Nummer in der Pfadtabelle

    def ident(self, j=False):
        n = self.jname if j else self.name
        if not self.isdir:
            n += ';1'
        return n.encode('utf-16-be') if j else n.encode()


def scan(path, name, parent, depth):
    n = Node(path, name, parent)
    if n.isdir:
        if depth > 7:
            sys.exit('mkiso.py: Verzeichnisse zu tief: %s' % path)
        ents = sorted(os.listdir(path), key=lambda e: (not is83(e.upper(),
                      os.path.isdir(os.path.join(path, e))), e.upper()))
        taken = set()
        for e in ents:
            up = e.upper()
            if len(up) > 64:
                sys.exit('mkiso.py: Name laenger als 64 Zeichen: %s' % e)
            isd = os.path.isdir(os.path.join(path, e))
            a = alias83(up, isd, taken)
            if a in taken:
                sys.exit('mkiso.py: doppelte Namen in %s: %s' % (path, up))
            taken.add(a)
            k = scan(os.path.join(path, e), a, n, depth + 1)
            k.jname = up
            n.kids.append(k)
        n.kids.sort(key=lambda k: k.ident())
    else:
        n.size = os.path.getsize(path)
    return n


def record(lba, size, t, flags, ident):
    ln = 33 + len(ident)
    ln += ln & 1
    r = bytes([ln, 0]) + both32(lba) + both32(size) + dirdate(t) + \
        bytes([flags, 0, 0]) + both16(1) + bytes([len(ident)]) + ident
    return r + b'\0' * (ln - len(r))


def dir_records(d, j):
    L = (lambda x: (x.jlba, x.jsize)) if j else (lambda x: (x.lba, x.size))
    recs = [record(*L(d), d.mtime, 2, b'\0'),
            record(*L(d.parent), d.parent.mtime, 2, b'\1')]
    for k in sorted(d.kids, key=lambda k: k.ident(j)):
        lba, size = L(k) if k.isdir else (k.lba, k.size)
        recs.append(record(lba, size, k.mtime, 2 if k.isdir else 0, k.ident(j)))
    return recs


def dir_bytes(d, j=False):
    out = bytearray()
    for r in dir_records(d, j):
        if len(out) % BS + len(r) > BS:     # Eintraege nie ueber die Blockgrenze
            out += b'\0' * (BS - len(out) % BS)
        out += r
    out += b'\0' * (-len(out) % BS)
    return bytes(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('image')
    ap.add_argument('--tree', required=True)
    ap.add_argument('--boot')
    ap.add_argument('--label', default='ATDOS')
    ap.add_argument('--efi')
    a = ap.parse_args()

    boot = open(a.boot, 'rb').read() if a.boot else b''
    if len(boot) > 4 * 512:
        sys.exit('mkiso.py: Startblock groesser als 2 KB')
    boot += b'\0' * (-len(boot) % BS)
    label = a.label.upper().replace(' ', '_').replace('-', '_').replace('.', '_')[:32]
    now = int(os.environ.get('SOURCE_DATE_EPOCH', time.time()))

    root = scan(a.tree, '', None, 0)
    root.parent = root
    dirs = []                           # Reihenfolge der Pfadtabelle
    q = [root]
    while q:
        d = q.pop(0)
        dirs.append(d)
        d.num = len(dirs)
        q += [k for k in d.kids if k.isdir]
    # Pfadtabelle: nach Tiefe, Elternnummer, Name (Breitensuche ergibt das)
    def ptable(be, j=False):
        out = bytearray()
        for d in dirs:
            ident = b'\0' if d is root else (d.jname.encode('utf-16-be') if j
                                              else d.name.encode())
            out += bytes([len(ident), 0])
            out += struct.pack('>I' if be else '<I', d.jlba if j else d.lba)
            out += struct.pack('>H' if be else '<H', d.parent.num)
            out += ident + (b'\0' if len(ident) & 1 else b'')
        return bytes(out)

    # Joliet-Pfadtabelle in Breitensuche nach Joliet-Namen: Reihenfolge
    # der Kinder dort nach UCS-2 - hier gleich, da beide Baeume gross sind
    pt_size = len(ptable(False))
    jpt_size = len(ptable(False, True))
    pt_blocks = (pt_size + BS - 1) // BS
    jpt_blocks = (jpt_size + BS - 1) // BS
    lba = 16 + 4                        # PVD, Boot-Record, SVD, Abschluss
    cat_lba = lba
    lba += 1
    lpt_lba = lba
    lba += pt_blocks
    mpt_lba = lba
    lba += pt_blocks
    jlpt_lba = lba
    lba += jpt_blocks
    jmpt_lba = lba
    lba += jpt_blocks
    for d in dirs:                      # Groessen stehen erst nach den LBAs
        d.size = len(dir_bytes(d))      # fest - Laenge haengt nicht davon ab
        d.lba = lba
        lba += d.size // BS
    for d in dirs:
        d.jsize = len(dir_bytes(d, True))
        d.jlba = lba
        lba += d.jsize // BS
    boot_lba = lba
    lba += len(boot) // BS
    efi = bytearray(open(a.efi, 'rb').read() if a.efi else b'')
    efi_lba = lba
    lba += (len(efi) + BS - 1) // BS
    files = []

    def collect(d):
        for k in d.kids:
            if k.isdir:
                collect(k)
            else:
                files.append(k)
    collect(root)
    for f in files:
        f.lba = lba
        lba += (f.size + BS - 1) // BS
    total = lba

    # Auslauf hinter den Daten wie bei mkisofs -pad: wer beim Vorauslesen
    # zu weit greift (BIOS, aeltere AT-DOS-Fassungen), liest Nullen statt
    # hinter das Ende des Abbilds, sonst warnt VMware (31.12.2026). Die
    # Groesse im PVD bleibt ohne Auslauf.
    img = bytearray((total + AUSLAUF) * BS)

    def put(blk, data):
        img[blk * BS:blk * BS + len(data)] = data

    # Primary Volume Descriptor
    pvd = bytearray(BS)
    pvd[0:7] = b'\1CD001\1'
    pvd[8:40] = b'AT-DOS'.ljust(32)
    pvd[40:72] = label.encode().ljust(32)
    pvd[80:88] = both32(total)
    pvd[120:124] = both16(1)
    pvd[124:128] = both16(1)
    pvd[128:132] = both16(BS)
    pvd[132:140] = both32(pt_size)
    pvd[140:144] = struct.pack('<I', lpt_lba)
    pvd[148:152] = struct.pack('>I', mpt_lba)
    pvd[156:190] = record(root.lba, root.size, root.mtime, 2, b'\0')
    pvd[190:318] = b' ' * 128
    pvd[318:446] = b'AT-DOS'.ljust(128)
    pvd[446:574] = b'MKISO.PY'.ljust(128)
    pvd[574:702] = b'AT-DOS SETUP'.ljust(128)
    pvd[702:813] = b' ' * 111
    pvd[813:830] = voldate(now)
    pvd[830:847] = voldate(now)
    pvd[847:864] = b'0' * 16 + b'\0'
    pvd[864:881] = voldate(now)
    pvd[881] = 1
    put(16, pvd)
    # Boot Record (El Torito)
    br = bytearray(BS)
    br[0:7] = b'\0CD001\1'
    br[7:39] = b'EL TORITO SPECIFICATION'.ljust(32, b'\0')
    br[71:75] = struct.pack('<I', cat_lba)
    if a.boot:
        put(17, br)
    # Supplementary Volume Descriptor (Joliet, UCS-2 Stufe 3)
    svd = bytearray(pvd)
    svd[0] = 2
    svd[8:40] = 'AT-DOS'.ljust(16).encode('utf-16-be')
    svd[40:72] = label.ljust(16)[:16].encode('utf-16-be')
    svd[88:91] = b'%/E'
    svd[132:140] = both32(jpt_size)
    svd[140:144] = struct.pack('<I', jlpt_lba)
    svd[148:152] = struct.pack('>I', jmpt_lba)
    svd[156:190] = record(root.jlba, root.jsize, root.mtime, 2, b'\0')
    for o, n in ((190, 128), (318, 128), (446, 128), (574, 128), (702, 37),
                 (739, 37), (776, 37)):
        svd[o:o + n] = (' ' * (n // 2)).encode('utf-16-be') + b'\0' * (n & 1)
    put(18 if a.boot else 17, svd)
    put(19 if a.boot else 18, b'\xffCD001\1')
    # Boot-Katalog: Pruefeintrag + Starteintrag (ohne Emulation, 4 Sektoren)
    val = bytearray(32)
    val[0] = 1                          # Kopf, Plattform 0 = x86
    val[4:28] = b'AT-DOS'.ljust(24, b'\0')
    val[30], val[31] = 0x55, 0xAA
    s = sum(struct.unpack('<16H', bytes(val))) & 0xFFFF
    val[28:30] = struct.pack('<H', (-s) & 0xFFFF)
    ent = struct.pack('<BBHBBHI', 0x88, 0, 0, 0, 0, 4, boot_lba) + bytes(20)
    if efi:                             # Abschnitt fuer Plattform EFh = UEFI
        ent += struct.pack('<BBH', 0x91, 0xEF, 1) + bytes(28)
        ent += struct.pack('<BBHBBHI', 0x88, 0, 0, 0, 0,
                           len(efi) // 512, efi_lba) + bytes(20)
        efi[39:43] = bytes(x ^ y for x, y in zip(pvd[821:825], pvd[80:84]))
        put(efi_lba, efi)
    if a.boot:
        put(cat_lba, bytes(val) + ent)
    put(lpt_lba, ptable(False))
    put(mpt_lba, ptable(True))
    put(jlpt_lba, ptable(False, True))
    put(jmpt_lba, ptable(True, True))
    for d in dirs:
        put(d.lba, dir_bytes(d))
        put(d.jlba, dir_bytes(d, True))
    put(boot_lba, boot)
    for f in files:
        put(f.lba, open(f.path, 'rb').read())
    with open(a.image, 'wb') as fh:
        fh.write(img)
    print('  %s: %d KB, %d Dateien, %d Verzeichnisse, Start ab Block %d' %
          (os.path.basename(a.image), (total + AUSLAUF) * 2, len(files), len(dirs), boot_lba))


if __name__ == '__main__':
    main()
