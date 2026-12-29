#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""SETUP und FDISK im laufenden System (QEMU): eine leere und eine belegte
Platte, danach allein von der eingerichteten starten.

  setuptest.py bauverzeichnis [qemu-Schalter]"""
import atexit, os, shutil, struct, subprocess, sys
from qemutty import Maschine, anschluss

bau, rest = sys.argv[1], sys.argv[2:]
ort = anschluss(rest)
P = r'[A-Z]:\\>$'
uefi = '-uefi' in rest
env = dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C.UTF-8')
v = Maschine()
atexit.register(lambda: v.q.poll() is None and v.q.kill())
C, D, E = (f'{v.T}/{x}.img' for x in 'cde')
ZYL = 16 * 63                           # QEMU meldet kleine Platten so
MB = 2048


def eintrag(img, i, sek=0):
    with open(img, 'rb') as f:
        f.seek(sek * 512 + 446 + 16 * i)
        b = f.read(16)
    return b[0], b[4], *struct.unpack_from('<II', b, 8)


def belegt():
    """E: primaer 20 MB, erweitert mit zwei logischen, dazu fremder Startcode"""
    p, x = (63, 40 * ZYL - 63), (40 * ZYL, 120 * ZYL)
    log = [(x[0] + 63, 40 * ZYL - 63), (x[0] + 40 * ZYL + 63, 60 * ZYL - 63)]
    ent = lambda boot, typ, a, n: struct.pack('<B3sB3sII', boot, b'\1\1\0', typ, bytes([15, 63, 0]), a, n)
    with open(E, 'wb') as f:
        f.truncate(200 * ZYL * 512)
        f.write((b'\xeb\xfeFREMD'.ljust(446, b'\0') + ent(0, 6, *p) + ent(0, 5, *x)).ljust(510, b'\0') + b'\x55\xaa')
        f.seek(x[0] * 512)
        f.write((bytes(446) + ent(0, 6, 63, log[0][1]) + ent(0, 5, 40 * ZYL, 60 * ZYL)).ljust(510, b'\0') + b'\x55\xaa')
        f.seek((x[0] + 40 * ZYL) * 512)
        f.write((bytes(446) + ent(0, 6, 63, log[1][1])).ljust(510, b'\0') + b'\x55\xaa')
    for (a, n), name in zip([p, *log], ('PRIM', 'LOG1', 'LOG2')):
        subprocess.run(['mformat', '-i', f'{E}@@{a * 512}', '-T', str(n), '-h', '16', '-s', '63',
                        '-H', str(a), '-v', name, '::'], check=True, env=env)


def fsck(img, was):
    _, typ, a, n = eintrag(img, 0)
    p = v.T + '/p'
    subprocess.run(['dd', f'if={img}', f'of={p}', 'bs=512', f'skip={a}', f'count={n}', 'conv=sparse',
                    'status=none'], check=True)
    r = subprocess.run(['fsck.fat', '-n', p], capture_output=True, text=True, errors='replace', env=env)
    if r.returncode:
        v.fehler(f'{was}: {r.stdout[:900]}')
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
        v.q.wait(30)
    except subprocess.TimeoutExpired:
        v.fehler('endet nicht')
        v.q.kill()
        v.q.wait()


def cmd(line, want, sek=30):
    v.type(line)
    v.keys('ret')
    return v.wait(want, line, sek)


def pruefe(was, ist, soll):
    if ist != soll:
        v.fehler(f'{was}: ist {ist}, soll {soll}')


def fdisk(*schritte):
    """(Tasten, erwartetes Bild) der Reihe nach"""
    for tasten, bild in schritte:
        v.keys(*tasten)
        if bild:
            v.sieht(bild, f'FDISK {tasten}')


gross = 600 if '-bus=ahci' not in sys.argv else 100         # FAT32 und FAT16
shutil.copy(bau + '/atdos7-hd.img', C)
with open(D, 'wb') as f:
    f.truncate(gross * MB * 512)
belegt()
vorher = open(E, 'rb').read()
an([C, D, E], bis=r'D: FAT16[^\n]*PRIM(.|\n)*E: FAT16[^\n]*LOG1(.|\n)*F: FAT16[^\n]*LOG2')

# --- SETUP ---
cmd('setup /?', r'SETUP\n[^>]*' + P)
cmd('setup', r'1 .*Startplatte\n +2 .*leer\n +3 .*belegt, Laufwerke: D: FAT, E: FAT, F: FAT\n[^?]*Ende\)\? ')
v.keys('1', 'esc')                      # die Startplatte nimmt es nicht an
v.wait(P, 'SETUP: Esc')
cmd('setup', r'Ende\)\? ')
v.keys('3')
v.wait(r'ACHTUNG: ALLE DATEN AUF Festplatte 3(.|\n)*?EINGABETASTE = FAT, Esc = Ende\? ', 'SETUP 3')
v.keys('9', '2', '1')                   # FAT32 bietet es hier nicht an
v.wait(r'^FAT\n(.|\n)*?\(J/N\)\? ', 'SETUP 3')
v.keys('n')
v.wait(r'nichts geändert[^>]*' + P, 'SETUP: nein')
# offen auf dem zweiten logischen: nichts darf sich aendern
cmd('copy c:\\ptest.exe f:\\probe.exe', r'1 Datei[^>]*\n' + P)
v.type('start f:\\probe L')
v.keys('ret')
v.sieht(r'Sitzung 2 ', 'PROBE')
v.keys('alt-esc')
v.sieht(r'Sitzung 1 ', 'zurück')
cmd('setup', r'Ende\)\? ')
v.keys('3')
v.wait(r'Ende\? ', 'SETUP 3')
v.keys('ret')
v.wait(r'\(J/N\)\? ', 'SETUP 3')
v.keys('j')
v.wait(r'F: wird gerade benutzt\. Es wurde nichts geändert[^>]*' + P, 'SETUP: offen')
cmd('kill probe', P)
cmd('setup', r'Ende\)\? ')
v.keys('2')
v.wait(r'Festplatte 2 wird ganz(.|\n)*?EINGABETASTE = %s, Esc = Ende\? ' % ('FAT32' if gross == 600 else 'FAT'), 'SETUP 2')
v.keys('ret')
v.wait(r'\(J/N\)\? ', 'SETUP 2')
v.keys('j')
v.wait(r'Partition ist Laufwerk G:(.|\n)*?System übertragen(.|\n)*?Fertig\.(.|\n)*?neu starten \(J/N\)\? ', 'SETUP', 90)
v.keys('n')
v.wait(P, 'SETUP fertig')
cmd('vol g:', r'G ist ATDOS7[^>]*\n' + P)
cmd('fc /b c:\\dos\\setup.exe g:\\dos\\setup.exe', r'[Kk]eine Unterschiede[^>]*\n' + P)
cmd('dir d:', r'D ist PRIM[^>]*\n' + P)
m = open(D, 'rb').read(512)
pruefe('Startcode', m[:446] == open(bau + '/mbr.bin', 'rb').read()[:446], True)
b, typ, a, n = eintrag(D, 0)
pruefe('Partition', (b, typ, a), (0x80, 0x0B if gross == 600 else 6, 63))
if n < gross * MB - 63 - 2 * 16065:
    v.fehler(f'Partition zu klein: {n}')
if m[462:510] != bytes(48):
    v.fehler('weitere Partitionen')

# --- FDISK auf der belegten Platte ---
cmd('fdisk /status', r'\n +1 (.|\n)*C:(.|\n)*\n +2 (.|\n)*G:(.|\n)*\n +3 (.|\n)*D:(.|\n)*E:(.|\n)*F:(.|\n)*' + P)
v.type('fdisk')
v.keys('ret')
fdisk(((), r'Optionen(.|\n)*Aktuelle Festplatte: 1(.|\n)*\[1\]'),
      (('3', 'ret'), 'einer Nicht-DOS'), (('1', 'ret'), r'Welche primäre'),
      (('1', 'ret'), 'Startlaufwerk kann nicht'), (('esc',), 'Optionen'),
      (('5', 'ret'), 'Wechseln der'), (('3', 'ret'), 'Aktuelle Festplatte: 3'),
      # E: weg, dafuer etwas Kleineres
      (('3', 'ret'), 'einer Nicht-DOS'), (('3', 'ret'), r'E: +LOG1(.|\n)*F: +LOG2'),
      (('e', 'ret'), 'Datenträgerbezeichnung ein'), (('l', 'o', 'g', '1', 'ret'), 'Sind Sie sicher'),
      (('j', 'ret'), 'Laufwerk gelöscht'), (('esc',), 'Optionen'),
      (('1', 'ret'), 'erweiterten DOS-Laufwerk|3. Erstellen'), (('3', 'ret'), r'Welches Dateisystem(.|\n)*\[1\]'))
if 'HPFS' not in v.bild():
    v.fehler('FDISK bietet HPFS nicht an')
fdisk((('1', 'ret'), 'Größe des logischen'), (('1', '0', 'ret'), r'1\. (.|\n)*Welches Datei|Welches Datei'),
      (('esc',), 'Optionen'),
      # die primaere aktiv
      (('2', 'ret'), 'Nummer'), (('1', 'ret'), 'Partition 1 wurde aktiviert'), (('esc',), 'Optionen'),
      (('4', 'ret'), r'D: +1 +A +PRI DOS +PRIM(.|\n)*\[J\]'), (('j', 'ret'), r'E: [^\n]* 10  (.|\n)*F: +LOG2'),
      (('esc',), 'Optionen'), (('esc',), 'Änderungen sind wirksam'), (('esc',), None))
v.wait(P, 'FDISK Ende')
cmd('dir e:', r'nicht formatiert[^>]*\n' + P)
cmd('format e: /q /v:neu', r'\(J/N\)\? ')
v.keys('j')
v.wait(r'\(FAT(12|16)\)[^>]*\n' + P, 'FORMAT E:')
cmd('dir f:', r'F ist LOG2(.|\n)*probe\.exe[^>]*\n' + P)
aus()

nach = open(E, 'rb').read(200 * ZYL * 512)
pruefe('fremder Startcode', nach[:440], vorher[:440])
pruefe('primär', eintrag(E, 0), (0x80, 6, 63, 40 * ZYL - 63))
pruefe('primär unberührt', nach[63 * 512 + 512 * 40:40 * ZYL * 512],
       vorher[63 * 512 + 512 * 40:40 * ZYL * 512])
x = 40 * ZYL
kette, e = [], x                        # EBRs: (Typ, erster Sektor, Sektoren)
while len(kette) < 9:
    _, typ, a, n = eintrag(E, 0, e)
    kette.append((typ, e + a, n))
    _, typ, a, n = eintrag(E, 1, e)
    if not typ:
        break
    e = x + a
pruefe('erweitert', eintrag(E, 1)[1:], (5, x, 120 * ZYL))
pruefe('Kette', (len(kette), kette[0][1], kette[-1]), (2, x + 63, (6, x + 40 * ZYL + 63, 60 * ZYL - 63)))
if not 9 * MB < kette[0][2] <= 11 * MB:
    v.fehler(f'neues Laufwerk: {kette}')
fsck(E, 'E')
fsck(D, 'D')
fsck(C, 'C')

# --- allein von der neuen ---
an([D], bis=r'C: FAT%d, \d+ MB[^\n]*ATDOS7' % (32 if gross == 600 else 16))
cmd('vol', r'C ist ATDOS7[^>]*\n' + P)
cmd('chkdsk', r'Keine Fehler[^>]*\n' + P)
cmd('setup', r'braucht eine zweite Festplatte[^>]*\n' + P)
aus()
fsck(D, 'D nach dem Start')
sys.exit(v.ende('SETUP und FDISK'))
