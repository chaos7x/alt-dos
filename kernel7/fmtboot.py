#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""FORMAT, LABEL und SYS im laufenden System (QEMU): eine zweite Platte mit
leeren Partitionen einrichten, danach allein von ihr starten.

  fmtboot.py bauverzeichnis [qemu-Schalter]"""
import atexit, os, re, shutil, struct, subprocess, sys
from qemutty import Maschine, anschluss

bau, rest = sys.argv[1], sys.argv[2:]
ort = anschluss(rest)
P = r'[A-Z]:\\>$'
J = r'\(J/N\)\? '
env = dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C.UTF-8')
v = Maschine()
atexit.register(lambda: v.q.poll() is None and v.q.kill())
C, D = v.T + '/c.img', v.T + '/d.img'
MB = 2048
# D: FAT16 mit altem Inhalt, startfaehig; E: FAT32; F: FAT12; fremd: NTFS-Art
TEILE = [(6, 40 * MB), (0x0C, 70 * MB), (1, 8 * MB), (7, 4 * MB)]


def platte():
    b = bytearray(open(bau + '/mbr.bin', 'rb').read()[:446].ljust(512, b'\0'))
    at = 63
    lage = []
    for i, (typ, n) in enumerate(TEILE):
        n -= n % 63
        struct.pack_into('<B3sB3sII', b, 446 + 16 * i, 0x80 * (not i), b'\1\1\0', typ,
                         bytes([15, 63, 0]), at, n)
        lage.append((at, n))
        at += n
    b[510:] = b'\x55\xaa'
    with open(D, 'wb') as f:
        f.write(b)
        f.seek(63 * 512)
        f.write(os.urandom(300000))
        f.seek(lage[3][0] * 512)
        f.write(b'\xebR\x90NTFS    '.ljust(510, b'\0') + b'\x55\xaa')
        f.truncate((at + 100) // 1008 * 1008 * 512 + 1008 * 512)
    return lage


def teil(img, a, n):
    p = v.T + '/p'
    with open(img, 'rb') as f, open(p, 'wb') as g:
        f.seek(a * 512)
        g.write(f.read(n * 512))
    return p


def sauber(img, a, n, label, bits):
    p = teil(img, a, n)
    r = subprocess.run(['fsck.fat', '-n', '-v', p], capture_output=True, text=True, errors='replace', env=env)
    # fsck.fat haelt jede Bezeichnung mit Umlaut fuer falsch (char mit Vorzeichen)
    laut = [z for z in r.stdout.splitlines() if ' is not valid.' in z or 'Auto-removing label' in z]
    if r.returncode and not (len(laut) == 2 and label in laut[0] and not label.isascii()):
        v.fehler(f'{label}: {r.stdout[:900]}')
    b = open(p, 'rb').read(512)
    if 'its backup' in r.stdout:
        v.fehler(f'{label}: Kopie des Bootsektors')
    if f'FAT{bits}'.encode() not in b or int.from_bytes(b[28:32], 'little') != a:
        v.fehler(f'{label}: Bootsektor')
    m = subprocess.run(['mlabel', '-s', '-i', p, '::'], capture_output=True, text=True, env=env).stdout
    if (label or 'has no label') not in m:
        v.fehler(f'Bezeichnung: soll "{label}", ist {m}')
    return p


def an(platten, *mehr, bis='AT-DOS'):
    k = []
    for i, p in enumerate(platten):
        a, b = ort(i)
        k += ['-drive', f'file={p},{a},format=raw', *b]
    v.at = 0
    for f in 'mon', 'log':
        if os.path.exists(f'{v.T}/{f}'):
            os.remove(f'{v.T}/{f}')
    v.start(*k, *mehr, *rest, bis=bis)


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


shutil.copy(bau + '/atdos7-hd.img', C)
lage = platte()
an([C, D], bis=r'D: nicht formatiert, 39 MB(.|\n)*E: nicht formatiert(.|\n)*F: nicht formatiert')
if re.search(r'^G: (?!CD )', v.text(), re.M):      # G: ist das leere CD-Laufwerk von QEMU
    v.fehler('die fremde Partition hat einen Buchstaben')
v.wait(P, 'Start', 40)
cmd('dir d:', r'nicht formatiert[^>]*\n' + P)
cmd('vol d:', r'nicht formatiert[^>]*\n' + P)
cmd('label d:x', r'Ungültiges Laufwerk[^>]*\n' + P)
cmd('chkdsk d:', r'RAW[^>]*\n' + P)
cmd('format', r'Laufwerksangabe fehlt[^>]*\n' + P)
cmd('format c: /q', r'Startlaufwerk kann nicht[^>]*\n' + P)
cmd('format h:', r'Ungültiges Laufwerk[^>]*\n' + P)
cmd('format d: /fs:exfat', r'FORMAT kennt FAT[^>]*\n' + P)
cmd('format d: /fs:fat12', r'Formatierung durchführen ' + J)
v.keys('n')
v.wait(P, 'FORMAT: nein')
cmd('format d: /v:start_7 /s', r'LAUFWERK D: GEHEN(.|\n)*?' + J)
v.keys('j')
v.wait(r'100 Prozent geprüft\n(.|\n)*?\(FAT16\)(.|\n)*?System übertragen[^>]*\n' + P, 'FORMAT /S', 60)
cmd('vol d:', r'D ist START_7[^>]*\n' + P)
cmd('dir d:', r'CMD\.EXE[^>]*\n' + P)
cmd('fc /b c:\\dos\\system\\conhost.exe d:\\dos\\system\\conhost.exe', r'[Kk]eine Unterschiede[^>]*\n' + P)
cmd('format e: /q', J)
v.keys('j')
v.wait(r'\(FAT32\)(.|\n)*?für keine\)\? ', 'FORMAT E:', 30)
cmd('a*b', r'Ungültige Zeichen(.|\n)*?für keine\)\? ')
cmd('mit leer', P)
cmd('vol e:', r'E ist MIT LEER[^>]*\n' + P)
cmd('format f: /v:klein', J)
v.keys('j')
v.wait(r'\(FAT12\)[^>]*\n' + P, 'FORMAT F:', 30)
cmd('chkdsk f: /f', r'Keine Fehler[^>]*\n' + P)
# LABEL: aendern, loeschen, auf C: im laufenden Betrieb
cmd('label c:neu im betrieb', r'höchstens 11[^>]*\n' + P)
cmd('label c:läuft', P)
cmd('vol c:', r'C ist LÄUFT[^>]*\n' + P)
cmd('label f:', r'EINGABETASTE für keine\)\? ')
v.keys('ret')
v.wait(J, 'LABEL löscht')
v.keys('j')
v.wait(P, 'LABEL löscht')
cmd('vol f:', r'F hat keine Bezeichnung[^>]*\n' + P)
cmd('copy c:\\ptest.exe e:\\probe.exe', r'1 Datei[^>]*\n' + P)
cmd('label e:zwei', P)
cmd('dir e:', r'E ist ZWEI(.|\n)*?probe\.exe[^>]*\n' + P)
# was offen ist, laesst sich nicht formatieren
v.type('start e:\\probe L')
v.keys('ret')
v.sieht(r'Sitzung 2 ', 'PROBE')
v.keys('alt-esc')
v.sieht(r'Sitzung 1 ', 'zurück')
cmd('format e: /q', J)
v.keys('j')
v.wait(r'nicht gesperrt werden[^>]*\n' + P, 'E: ist offen', 40)
cmd('kill probe', P)
if '-uefi' not in rest:                 # FAT32 startet auch; D: hat den MBR
    cmd('sys e:', r'System übertragen[^>]*\n' + P, 40)
aus()
for (a, n), l, b in zip(lage, ('START_7', 'ZWEI', ''), (16, 32, 12)):
    sauber(D, a, n, l, b)
a, n = struct.unpack_from('<II', open(C, 'rb').read(512), 0x1C6)
sauber(C, a, n, 'LÄUFT', 16)

# von der neuen allein; dann die FAT32 aktiv
for k in range(1 if '-uefi' in rest else 2):
    with open(D, 'r+b') as f:
        for i in range(4):
            f.seek(446 + 16 * i)
            f.write(b'\x80' if i == k else b'\0')
    an([D], bis=r'C: FAT%d, \d+ MB[^\n]*%s' % ((16, 'START_7'), (32, 'ZWEI'))[k])
    v.wait(P, 'Start', 40)
    cmd('vol', r'C ist %s(.*\n)*' % ('START_7', 'ZWEI')[k] + P)
    cmd('chkdsk', r'Keine Fehler[^>]*\n' + P)
    aus()
    sauber(D, *lage[k], ('START_7', 'ZWEI')[k], (16, 32)[k])
sys.exit(v.ende('FORMAT'))
