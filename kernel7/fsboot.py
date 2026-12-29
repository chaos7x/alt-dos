#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""HPFS, NTFS und ext2 bis ext4 anlegen und davon starten (QEMU). SETUP richtet eine leere
Platte damit ein, sie startet allein; FORMAT und SYS machen dasselbe mit den
leeren Partitionen einer dritten. Mit -uefi legt SETUP eine EFI-Partition dazu.

  fsboot.py bauverzeichnis hpfs|ntfs|ext2|ext3|ext4 [-gross[=MB]] [qemu-Schalter]"""
import atexit, os, shutil, struct, subprocess, sys
from qemutty import Maschine, anschluss

bau, art, rest = sys.argv[1], sys.argv[2], sys.argv[3:]
ort = anschluss(rest)
uefi = '-uefi' in rest
gross = ([2600 if x == '-gross' else int(x[7:]) for x in rest if x.startswith('-gross')] or [0])[0]
                                        # MB fuer SETUP; ab 2600: 4-KB-Cluster
rest = [x for x in rest if not x.startswith('-gross')]
P = r'[A-Z]:\\>$'
J = r'\(J/N\)\? '
MB = 2048
FS = art.upper()
WIN = art in ('hpfs', 'ntfs')            # Partitionstyp 07h
TYP = 7 if WIN else 0x83
hier = os.path.dirname(os.path.abspath(__file__))
v = Maschine()
atexit.register(lambda: v.q.poll() is None and v.q.kill())
C, D, E = (f'{v.T}/{x}.img' for x in 'cde')


def teile(img):
    b = open(img, 'rb').read(512)
    return [(b[k], b[k + 4], *struct.unpack_from('<II', b, k + 8)) for k in range(446, 510, 16) if b[k + 4]]


def sauber(img, i, was, start=True, soll=art):
    _, typ, a, n = teile(img)[i]
    if typ != TYP:
        v.fehler(f'{was}: Partitionstyp {typ:X}h')
    p = v.T + '/p'
    if WIN:
        subprocess.run(['dd', f'if={img}', f'of={p}', 'bs=512', f'skip={a}', f'count={n}', 'conv=sparse',
                        'status=none'], check=True)
        r = ['python3', f'{hier}/../tools/{soll}ck.py', p]
    else:                               # ohne Kopie, das Laufwerk darf sehr gross sein
        r = ['e2fsck', '-fn', f'{img}?offset={a * 512}']
    r = subprocess.run(r, capture_output=True, text=True, errors='replace')
    if r.returncode:
        v.fehler(f'{was}: {(r.stdout + r.stderr)[-900:]}')
    with open(img, 'rb') as f:
        f.seek(a * 512)
        b = f.read(2048)
    if start and int.from_bytes(b[28:32], 'little') != a:
        v.fehler(f'{was}: Partitionsanfang im Bootsektor')
    if not WIN and bool(b[1024 + 92] & 4) != (soll in ('ext3', 'ext4')):
        v.fehler(f'{was}: Journal')
    if WIN:
        os.remove(p)


def an(platten, bis):
    k = []
    for i, p in enumerate(platten):
        a, b = ort(i)
        k += ['-drive', f'file={p},{a},format=raw', *b]
    v.at = 0
    for f in 'mon', 'log':
        if os.path.exists(f'{v.T}/{f}'):
            os.remove(f'{v.T}/{f}')
    v.start(*k, *rest, bis=bis)
    v.wait(P, 'Start', 40)


def aus():
    v.type('shutdown')
    v.keys('ret', 'j')
    try:
        v.q.wait(40)
    except subprocess.TimeoutExpired:
        v.fehler('endet nicht')
        v.q.kill()
        v.q.wait()


def cmd(line, want, sek=30):
    v.type(line)
    v.keys('ret')
    return v.wait(want, line, sek)


shutil.copy(bau + '/atdos7-hd.img', C)
with open(D, 'wb') as f:
    f.truncate((gross or 200) * MB * 512)
# E: zwei leere Partitionen, wie FDISK sie anlegt
with open(E, 'wb') as f:
    b = bytearray(open(bau + '/mbr.bin', 'rb').read()[:446].ljust(512, b'\0'))
    for i, t in enumerate((TYP, TYP)):
        struct.pack_into('<B3sB3sII', b, 446 + 16 * i, 0x80 * i, b'\1\1\0', t, bytes([15, 63, 0]),
                         63 + i * 40 * MB, 40 * MB)
    b[510:] = b'\x55\xaa'
    f.write(b)
    f.truncate(90 * MB * 512)

an([C, D, E], r'D: nicht formatiert, 40 MB(.|\n)*E: nicht formatiert, 40 MB')
# ohne /FS nimmt FORMAT, wofuer die Partition angelegt ist
cmd('format d: /q', J)
v.keys('j')
v.wait(r'\(\d+ Zeichen, EINGABETASTE für keine\)\? ', 'FORMAT D:')
cmd('Daten 1', r'Formatier(?:en beendet|ung abgeschlossen)[^>]*\n' + P)
cmd('vol d:', r'(?i)D ist DATEN 1[^>]*\n' + P)
cmd('dir d:', r'Bytes frei[^>]*\n' + P)
cmd(f'format e: /fs:{art} /v:start /s', J)
v.keys('j')
v.wait(r'100 Prozent geprüft\n(.|\n)*?Formatier(?:en beendet|ung abgeschlossen)(.|\n)*?System übertragen[^>]*\n' + P, 'FORMAT /S', 60)
cmd('chkdsk e: /f', r'(?i)keine Fehler[^>]*\n' + P)

cmd('setup', r'Ende\)\? ')
v.keys('2')
v.wait(r'Welches Dateisystem\?\n( +1 +FAT )?(.|\n)*(3 +HPFS +(.|\n)*4 +NTFS(.|\n)*6 +EXT3 +(.|\n)*)?7 +EXT4(.|\n)*EINGABETASTE = FAT(32)?, Esc = Ende\? ', 'SETUP')
v.keys({'hpfs': '3', 'ntfs': '4', 'ext2': '5', 'ext3': '6', 'ext4': '7'}[art])
v.wait(FS + r'\n(.|\n)*?' + J, 'SETUP: Dateisystem')
v.keys('j')
v.wait(r'Partition ist Laufwerk F:(.|\n)*?System übertragen(.|\n)*?Fertig\.(.|\n)*?neu starten ' + J, 'SETUP', 400 if gross else 90)
v.keys('n')
v.wait(P, 'SETUP fertig')
cmd('fc /b c:\\dos\\setup.exe f:\\dos\\setup.exe', r'[Kk]eine Unterschiede[^>]*\n' + P)
aus()
t = teile(D)
if t[0][0] != 0x80 or [x[1] for x in t] != [TYP] + [0xEF] * uefi:
    v.fehler(f'Partitionen: {t}')
sauber(D, 0, 'SETUP')
sauber(E, 0, 'FORMAT', WIN, 'hpfs' if WIN else 'ext2')
sauber(E, 1, 'FORMAT /S')

for img, i, name in (D, 0, 'ATDOS7'), (E, 1, 'START'):
    if uefi and img == E:               # ohne EFI-Partition kennt sie die Firmware nicht
        break
    an([img], rf'C: {FS}, \d+ MB[^\n]*(?i:{name})')
    cmd('vol', rf'(?i)C ist {name}[^>]*\n' + P)
    if uefi:
        cmd('vol d:', r'keine CD[^>]*\n' + P)
    cmd('copy c:\\dos\\system\\conhost.exe c:\\neu.exe', r'1 Datei[^>]*\n' + P)
    if img == E:                        # SYS ohne /A: nur, was der Start braucht
        cmd('del c:\\neu.exe', P)
        cmd('chkdsk', r'(?i)keine Fehler[^>]*\n' + P)
        aus()
        sauber(img, i, name)
        continue
    cmd('fc /b c:\\dos\\system\\conhost.exe c:\\neu.exe', r'[Kk]eine Unterschiede[^>]*\n' + P)
    cmd('chkdsk', r'(?i)keine Fehler[^>]*\n' + P)
    aus()
    sauber(img, i, name)
    # Strom weg beim Schreiben: AUTOCHK prueft vor dem naechsten Start
    an([img], rf'C: {FS}, ')
    v.type('xcopy c:\\dos c:\\kopie /s /i')
    v.keys('ret')
    v.wait(r'(?i)\\dos\\[a-z]', 'XCOPY')
    v.q.kill()
    v.q.wait()
    an([img], rf'C: {FS}, ')
    cmd('chkdsk', r'(?i)keine Fehler[^>]*\n' + P)
    aus()
    sauber(img, i, name + ' nach dem Absturz')
    if art != 'ntfs' or gross:
        continue
    # NTFS prueft AUTOCHK nur auf Wunsch: Bitmap und das letzte Verzeichnis (in KOPIE)
    sys.path.insert(0, hier + '/../tools')
    import ntfsck
    a = teile(img)[i][2] * 512
    n = ntfsck.Vol(img, a // 512)
    n.check()
    bm = [x for x in n.recs[6].attrs if x.type == 0x80][0]
    ix = next(x for q in range(n.nrec - 1, 24, -1) if n.recs[q] and n.recs[q].flags & 3 == 3
              for x in n.recs[q].attrs if x.type == 0xA0)
    with open(img, 'r+b') as f:
        f.seek(a + bm.runs[0][1] * n.cs + 100)
        f.write(bytes(400))
        f.seek(a + ix.runs[0][1] * n.cs + 30)
        f.write(b'Schaden' * 60)
    an([img], rf'C: {FS}, ')
    cmd('chkdsk', r'Parameter F wurde nicht[^>]*\n' + P)
    cmd('chkdsk /f', J)
    v.keys('j')
    v.wait(r'beim nächsten Neustart geprüft[^>]*\n' + P, 'CHKDSK /F')
    aus()
    an([img], r'Prüfung beim Start: Laufwerk C:(.|\n)*neu aufgebaut')
    cmd('chkdsk', r'(?i)keine Fehler[^>]*\n' + P)
    aus()
    sauber(img, i, name + ' nach AUTOCHK')
sys.exit(v.ende('Start von ' + FS + (' mit UEFI' if uefi else '')))
