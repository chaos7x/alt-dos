#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""CFDISK in QEMU: cfdisktest.py BUILD [weitere QEMU-Schalter]

Teilt eine leere Platte mit MBR auf (primaer und logisch), formatiert ohne
Neustart, loescht wieder; dann eine zweite mit GPT. Die Tabellen liest danach
der Baurechner, verworfene Aenderungen duerfen nicht auf der Platte stehen."""
import os, shutil, struct, subprocess, sys, tempfile, zlib
from qemutty import Maschine

build, *opt = sys.argv[1:]
P = r'\n[A-Z]:\\>'
MB = 2048
T = tempfile.mkdtemp()
C, D, E = (T + '/' + n for n in 'cde')
shutil.copy(build + '/atdos7-hd.img', C)
for f in D, E:
    with open(f, 'wb') as h:
        h.truncate(700 << 20)
v = Maschine()
k = []
for i, f in enumerate((C, D, E)):
    k += ['-drive', f'file={f},if=ide,index={i},format=raw']
v.start(*k, *opt, bis=r'C: FAT16')
v.wait(P, 'Start', 40)


def cmd(line, want, sek=60):
    v.type(line)
    v.keys('ret')
    return v.wait(want, line, sek)


def geh(*schritte):
    """(Tasten oder Text, erwartetes Bild) der Reihe nach"""
    for was, bild in schritte:
        v.keys(*was) if isinstance(was, tuple) else v.type(was)
        if bild:
            v.sieht(bild, f'CFDISK {was}')
            if v.bad > 2:               # der Rest waeren nur Folgen
                sys.exit(v.ende('CFDISK'))


def start():
    v.type('cfdisk')
    v.keys('ret')
    v.sieht(r'Festplatte 1 (.|\n)*C: (.|\n)*Festplatte 3 ', 'CFDISK')


def neu(art, fs, mb):
    """im letzten freien Platz; art None = keine Frage"""
    geh(('n', None))
    if art is not None:
        geh(((), 'Art der Partition'), (('down',) * art + ('ret',), None))
    geh(((), r'FAT32 (.|\n)*oder NTFS(.|\n)*ext4'), (('home',) + ('down',) * fs + ('ret',), 'Prozent'),
        (str(mb) + '%' * (mb == 50), None), (('ret',), None))


def schreib(was):
    geh(('s', 'Zum Schreiben JA'), ('ja', None), (('ret',), was))
    v.keys('ret')


# --- MBR: Zeile des freien Platzes auf Platte 2 ---
start()
geh((('home', 'down', 'down', 'down'), r'>> +63 '))
neu(0, 1, 200)                          # primaer FAT32
geh(((), r'>> +1 +63 +\d+ +20\d MB +FAT32'), (('down',), r'>> .*Freier Platz'))
neu(1, 2, 100)                          # logisch HPFS
geh(((), r'>> +5 .*10\d MB +HPFS'), (('down',), r'>> .*Freier Platz'))
neu(None, 3, 50)                           # ext2, die Haelfte vom Rest
geh(((), r'>> +6 .*MB +Linux'))
# erst verwerfen: danach ist die Platte noch leer
geh(('e', 'noch nicht geschrieben'), ('j', r'C:\\>'))
v.wait(P, 'verworfen')
start()
geh((('home', 'down', 'down', 'down'), r'>> +63 .*Freier Platz'))
neu(0, 1, 200)
geh((('down',), r'>> .*Freier Platz'))
neu(1, 2, 100)
geh((('down',), r'>> .*Freier Platz'))
neu(None, 3, 50)
geh((('up', 'up', 'up', 'a'), r'>> +1 +A +63 '))         # aktiv
schreib('gilt sofort')
geh((('esc',), None))
v.wait(P, 'Ende')
v.type('fdisk /status')
v.keys('ret')
v.wait(P, 'fdisk /status')
for lw, art, sieht in (('d', '/fs:fat32', 'FAT32'), ('e', '/fs:hpfs', 'HPFS'), ('f', '/fs:ext4', '')):
    cmd(f'format {lw}: /q {art} /v:teil{lw}', r'\(J/N\)\? ')
    v.keys('j')
    v.wait(P, 'FORMAT ' + lw, 60)
    cmd(f'copy c:\\config.sys {lw}:\\', r'1 Datei[^>]*' + P)
    cmd(f'chkdsk {lw}:', r'Keine Fehler[^>]*' + P)

# --- das HPFS-Laufwerk wieder weg, die anderen behalten ihre Daten ---
start()
geh((('home', 'down', 'down', 'down', 'down', 'down'), r'>> +5 .*HPFS'), ('l', None),
    (('up', 'up', 'down', 'down'), None))
schreib('Geschrieben')
geh((('esc',), None))
v.wait(P, 'Ende')
cmd('dir d:\\config.sys', r'(?i)config\.sys[^>]*' + P)

# --- Platte 3 mit GPT ---
start()
geh((('end', 'up'), r'>> Festplatte 3'), ('t', 'Partitionstabelle'), (('down', 'ret'), 'GPT'),
    (('end',), r'>> .*Freier Platz'))
for fs, mb in (1, 150), (2, 100), (3, 50):
    neu(None, fs, mb)
    geh((('end',), r'>> .*Freier Platz'))
schreib('gilt sofort')
geh((('esc',), None))
v.wait(P, 'Ende')
cmd('fdisk /status', r'\n +3 (.|\n)*' + P)
v.type('shutdown')
v.keys('ret', 'j')
v.aus([C, D], 'Ausschalten')


def ok(gut, was):
    if not gut:
        v.fehler(was)


def eintrag(f, i, s=0):
    f.seek(s * 512 + 446 + 16 * i)
    b = f.read(16)
    return b[0], b[4], *struct.unpack_from('<II', b, 8)


with open(D, 'rb') as f:
    b, typ, a, n = eintrag(f, 0)
    ok((b, a) == (0x80, 63) and typ in (0x0B, 0x0C) and 199 * MB < n < 210 * MB, f'primaer {b, typ, a, n}')
    _, typ, x, n = eintrag(f, 1)
    ok(typ in (5, 15) and x + n <= 700 * MB, f'erweitert {typ, x, n}')
    log, e = [], x
    while len(log) < 9:
        _, typ, a, n = eintrag(f, 0, e)
        if typ:
            log.append((typ, e + a, n))
        _, typ, a, n = eintrag(f, 1, e)
        if not typ:
            break
        e = x + a
    ok([t for t, _, _ in log] == [0x83], f'logische {log}')
    f.seek(log[0][1] * 512 + 1024 + 56 if log else 0)
    ok(f.read(2) == b'\x53\xEF', 'ext4 ist weg')
with open(E, 'rb') as f:
    f.seek(512)
    h = f.read(512)
    sig, size, crc, me, alt, a, z = struct.unpack_from('<8s4xII4xQQQQ', h)
    ok(sig == b'EFI PART' and crc == zlib.crc32(h[:16] + bytes(4) + h[20:size]), 'GPT: Kopf')
    lba, zahl, gr, crc = struct.unpack_from('<QIII', h, 72)
    f.seek(lba * 512)
    t = f.read(zahl * gr)
    ok(crc == zlib.crc32(t), 'GPT: Tabelle')
    p = [struct.unpack_from('<QQ', t, i * gr + 32) for i in range(zahl) if t[i * gr:i * gr + 16] != bytes(16)]
    ok(len(p) == 3 and all(a <= x < y <= z for x, y in p) and
       all(q[1] < r[0] for q, r in zip(p, p[1:])), f'GPT: {p}')
    f.seek(alt * 512)
    ok(alt == 700 * MB - 1 and f.read(8) == b'EFI PART', 'GPT: Kopie am Ende')
b, typ, a, n = eintrag(open(E, 'rb'), 0)
ok(typ == 0xEE, f'GPT: Schutzeintrag {typ:02X}')
shutil.rmtree(T)
sys.exit(v.ende('CFDISK'))
