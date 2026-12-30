#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Platten mit Sektoren zu 4 KB (4Kn) in QEMU: FDISK, FORMAT, Kopieren und
CHKDSK auf FAT, NTFS und ext4, geprueft mit den Werkzeugen von Linux.

  sectest.py bauverzeichnis [-gpt] [-bus=blk|scsi|nvme|usb] [-sek=4096] [qemu-Schalter]
  sectest.py bauverzeichnis -start=fat32|ntfs|ext4 -bus=... -uefi    SETUP, dann allein"""
import atexit, os, random, shutil, struct, subprocess, sys, uuid, zlib
from qemutty import Maschine, anschluss

bau, rest = sys.argv[1], sys.argv[2:]
SEK, start = 4096, ''
gpt = '-gpt' in rest
for x in list(rest):
    if x.startswith('-sek='):
        SEK = int(x[5:])
    if x.startswith('-start='):
        start = x[7:]
    if x == '-gpt' or x.startswith(('-sek=', '-start=')):
        rest.remove(x)
usb = '-bus=usb' in rest
if usb:
    rest.remove('-bus=usb')
ort = anschluss(rest)
if not usb and not ort(1)[1]:
    sys.exit('an IDE und SATA kennt QEMU keine solchen Platten')
P = r'[A-Z]:\\>$'
SS = SEK // 512
env = dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C.UTF-8')
v = Maschine()
atexit.register(lambda: v.q.poll() is None and v.q.kill())
C, D = v.T + '/c.img', v.T + '/d.img'
MB = 2048
GROSS = 1200 * MB
probe = random.Random(7).randbytes((3 << 20) + 1234)


def an(bis, nur=False):
    # die Startplatte an IDE, die andere mit grossen Sektoren
    k = [] if nur else ['-drive', f'file={C},if=ide,index=0,format=raw']
    lbs = f',logical_block_size={SEK},physical_block_size={SEK}'
    if usb:
        k += ['-drive', f'if=none,id=u,file={D},format=raw', '-device', 'usb-ehci,id=e',
              '-device', 'usb-bot,id=b,bus=e.0', '-device', 'scsi-hd,drive=u,bus=b.0,lun=0' + lbs]
    else:
        a, b = ort(0)
        b[-1] = b[-1].split(',bootindex')[0] + lbs
        k += ['-drive', f'file={D},{a},format=raw', *b]
    v.at = 0
    for f in 'mon', 'log':
        if os.path.exists(f'{v.T}/{f}'):
            os.remove(f'{v.T}/{f}')
    v.start(*k, *rest, bis=bis)
    v.wait(P, 'Start', 60)


def aus():
    v.type('shutdown')
    v.keys('ret', 'j')
    try:
        v.q.wait(60)
    except subprocess.TimeoutExpired:
        v.fehler('endet nicht')
        v.q.kill()
        v.q.wait()


def cmd(line, want, sek=60):
    v.type(line)
    v.keys('ret')
    return v.wait(want, line, sek)


def fdisk(*schritte):
    for tasten, bild in schritte:
        v.keys(*tasten)
        if bild:
            v.sieht(bild, f'FDISK {tasten}')


def tabelle():
    """(Anfang, Laenge, Typ) in Sektoren zu 512"""
    f = open(D, 'rb')
    r = []

    def lies(s):
        f.seek(s * 512)
        b = f.read(512)
        if b[510:] != b'\x55\xaa':
            v.fehler(f'keine Tabelle in Sektor {s}')
        return [(b[450 + 16 * i], *(x * SS for x in struct.unpack_from('<II', b, 454 + 16 * i))) for i in range(4)]
    for t, a, n in lies(0):
        if t in (5, 15):
            e = a
            while e is not None:
                z = lies(e)
                r.append((e + z[0][1], z[0][2], z[0][0]))
                e = a + z[1][1] if z[1][0] else None
        elif t:
            r.append((a, n, t))
    return r


def teil(a, n):
    p = v.T + '/p'
    with open(D, 'rb') as f, open(p, 'wb') as g:
        g.truncate(n * 512)
        f.seek(a * 512)
        for i in range(0, n * 512, 1 << 20):
            b = f.read(min(1 << 20, n * 512 - i))
            if b.count(0) != len(b):
                g.seek(i)
                g.write(b)
    return p


def pruefe(a, n, art):
    p = teil(a, n)
    c = {'fat': ['fsck.fat', '-n', p], 'ext4': ['e2fsck', '-fn', p],
         'ntfs': [sys.executable, os.path.dirname(os.path.abspath(__file__)) + '/../tools/ntfsck.py', p]}
    r = subprocess.run(c[art[:3] if art.startswith('fat') else art], capture_output=True, text=True, errors='replace', env=env)
    if r.returncode:
        v.fehler(f'{art}: {(r.stdout + r.stderr)[:900]}')
    if art != 'ext4':
        with open(p, 'rb') as f:
            b = f.read(512)
        s, h = struct.unpack_from('<H', b, 11)[0], struct.unpack_from('<I', b, 28)[0]
        if (s, h * SS) != (SEK, a):
            v.fehler(f'{art}: Sektorgroesse {s}, davor {h}, soll {SEK}, {a // SS}')
    return p


def inhalt(p, art, name):
    if art.startswith('fat'):
        return subprocess.run(['mtype', '-i', p, '::' + name], capture_output=True, env=env).stdout
    if art == 'ext4':
        return subprocess.run(['debugfs', '-R', f'cat /{name}', p], capture_output=True, env=env).stdout
    return subprocess.run(['ntfscat', '-f', p, name], capture_output=True, env=env).stdout


def anlegen_gpt(teile):
    b = bytearray(512)
    struct.pack_into('<B3sB3sII', b, 446, 0, b'\0\2\0', 0xEE, b'\xff\xff\xff', 1, GROSS // SS - 1)
    b[510:] = b'\x55\xaa'
    e = bytearray(128 * 128)
    for i, (a, n) in enumerate(teile):
        struct.pack_into('<16s16sQQ', e, i * 128, uuid.UUID('EBD0A0A2-B9E5-4433-87C0-68B6B72699C7').bytes_le,
                         uuid.uuid4().bytes_le, a // SS, (a + n) // SS - 1)
    g, ns, letzter = uuid.uuid4().bytes_le, 32 // SS, GROSS // SS - 1

    def kopf(ich, andere, wo):
        k = struct.pack('<8sIIIIQQQQ16sQIII', b'EFI PART', 0x10000, 92, 0, 0, ich, andere,
                        2 + ns, letzter - ns - 1, g, wo, 128, 128, zlib.crc32(e))
        return k[:16] + struct.pack('<I', zlib.crc32(k)) + k[20:]
    with open(D, 'r+b') as f:
        for at, d in (0, b), (1, kopf(1, letzter, 2)), (2, e), (letzter - ns, e), (letzter, kopf(letzter, 1, letzter - ns)):
            f.seek(at * SEK)
            f.write(d)


def gpt_pruefen():
    with open(D, 'rb') as f:
        for ich in 1, GROSS // SS - 1:
            f.seek(ich * SEK)
            k = f.read(92)
            (sig, _, _, crc, _, my, alt, a, z, _, wo, n, es, ec) = struct.unpack('<8sIIIIQQQQ16sQIII', k)
            f.seek(wo * SEK)
            e = f.read(n * es)
            if sig != b'EFI PART' or my != ich or zlib.crc32(e) != ec or \
                    zlib.crc32(k[:16] + bytes(4) + k[20:]) != crc or alt != GROSS // SS - ich:
                v.fehler(f'GPT-Kopf {ich} stimmt nicht')
    return [uuid.UUID(bytes_le=e[i * 128:i * 128 + 16]) for i in range(4)]


shutil.copy(bau + '/atdos7-hd.img', C)
with open(D, 'wb') as f:
    f.truncate(GROSS * 512)

if start:
    fs = start.upper()
    an(r'C: FAT16')
    cmd('setup', r'Esc = Ende\? ')
    if start != 'fat32':
        v.keys({'hpfs': '3', 'ntfs': '4', 'ext2': '5', 'ext3': '6', 'ext4': '7'}[start])
    else:
        v.keys('ret')
    v.wait(r'\(J/N\)\? ', 'SETUP 2')
    v.keys('j')
    v.wait(r'System übertragen(.|\n)*?Fertig\.(.|\n)*?neu starten \(J/N\)\? ', 'SETUP', 100)
    v.keys('n')
    v.wait(P, 'SETUP fertig')
    aus()
    an(r'C: %s, \d+ MB' % fs, nur=True)
    cmd('chkdsk', r'Keine Fehler[^>]*\n' + P)
    cmd('copy c:\\cmd.exe c:\\zwei.exe', r'1 Datei[^>]*\n' + P)
    aus()
    t = tabelle()
    pruefe(*t[0][:2], start)
    for a, n, _ in t[1:]:
        pruefe(a, n, 'fat16')
    sys.exit(v.ende(f'Start von {start}, Sektoren zu {SEK}'))

arten = [('fat32', 600), ('ntfs', 100), ('ext4', 80), ('fat16', 60)]
if gpt:
    a, teile = 2048, []
    for _, n in arten:
        teile.append((a, n * MB))
        a += n * MB
    anlegen_gpt(teile)
    with open(D, 'r+b') as f:           # Linux legt die erste an, der Rest per FORMAT
        p = v.T + '/p'
        for i, (_, n) in enumerate(arten):
            with open(p, 'wb') as g:
                g.truncate(n * MB * 512)
            subprocess.run(['mkfs.fat', '-S', str(SEK), '-n', f'L{i}', p], check=True, capture_output=True)
            with open(p, 'rb') as g:
                f.seek(teile[i][0] * 512)
                f.write(g.read(8 << 20))
        f.seek(2 * SEK + 40)            # vordere Tabelle kaputt: es gilt die hintere
        f.write(b'KAPUTT')
    an(r'D: FAT32[^\n]*L0(.|\n)*G: FAT[^\n]*L3')
else:
    an(r'%d MB' % (GROSS // MB))
    cmd('setup', r'nur mit UEFI starten(.|\n)*?' + P if SS > 1 and '-uefi' not in rest else r'Esc = Ende\? ')
    if SS == 1 or '-uefi' in rest:
        v.keys('esc')
        v.wait(P, 'SETUP')
    v.type('fdisk')
    v.keys('ret')
    fdisk(((), r'Optionen(.|\n)*Aktuelle Festplatte: 1(.|\n)*\[1\]'),
          (('5', 'ret'), 'Wechseln der'), (('2', 'ret'), 'Aktuelle Festplatte: 2'),
          (('1', 'ret'), 'primären DOS-Part'), (('1', 'ret'), 'Welches Dateisystem'), (('2', 'ret'), r'\(J/N\)'),
          (('n', 'ret'), r'eine primäre DOS-Partition\.\.\.'), (('6', '0', '0', 'ret'), 'Partition erstellt'), (('esc',), 'Optionen'),
          (('1', 'ret'), 'erweiterten DOS-Part'), (('2', 'ret'), 'eine erweiterte'), (('ret',), 'Partition erstellt'),
          (('esc',), 'Welches Dateisystem'))
    for art, n in arten[1:]:
        fdisk(((('4' if art == 'ext4' else '3' if art == 'ntfs' else '1'), 'ret'), 'Größe des logischen'),
              ((*str(n), 'ret'), 'Welches Dateisystem'))
    fdisk((('esc',), 'Optionen'), (('esc',), 'Änderungen sind wirksam'), (('esc',), None))
    v.wait(P, 'FDISK Ende')
    cmd('fdisk /status', r'600(.|\n)*' + P)
    aus()
    an(r'D: nicht formatiert, 600 MB(.|\n)*G: nicht formatiert')

lw = 'DEFG'
if SS > 1:
    cmd('format d: /q /fs:hpfs', r'HPFS geht nur(.|\n)*?' + P)
for l, (art, n) in zip(lw, arten):
    w = {'fat16': 'fat', 'fat32': 'fat32'}.get(art, art)
    cmd(f'format {l}: /q /v:neu{l} /fs:{w}', r'\(J/N\)\? ')
    v.keys('j')
    v.wait(r'\n' + P, f'FORMAT {l}', 60)
if os.environ.get('SCHNELL'): print(v.text()[-2500:]); sys.exit()
with open(v.T + '/q', 'wb') as f:
    f.write(probe)
aus()
t = teile if gpt else [x[:2] for x in tabelle()]
if not gpt and [x[2] for x in tabelle()] != [0x0B, 7, 0x83, 6] and v.bad == 0:
    v.fehler(f'Arten: {[hex(x[2]) for x in tabelle()]}')
if len(t) != 4:
    v.fehler(f'Partitionen: {t}')
r = subprocess.run(['mcopy', '-i', f'{D}@@{t[0][0] * 512}', v.T + '/q', '::PROBE.BIN'], capture_output=True, env=env)
if r.returncode:
    v.fehler('mcopy: ' + r.stderr.decode())
an(r'D: FAT32, 5\d\d MB(.|\n)*E: NTFS, (.|\n)*F: EXT4, (.|\n)*G: FAT16, ')
for l in lw[1:] + 'd':
    cmd(f'copy d:\\probe.bin {l}:\\zwei.bin', r'1 Datei[^>]*\n' + P)
    cmd(f'fc /b d:\\probe.bin {l}:\\zwei.bin', r'[Kk]eine Unterschiede[^>]*\n' + P)
    cmd(f'md {l}:\\ord', P)
    cmd(f'copy c:\\autoexec.cmd {l}:\\ord', r'1 Datei[^>]*\n' + P)
    cmd(f'copy c:\\cmd.exe {l}:\\weg.exe', r'1 Datei[^>]*\n' + P)
    cmd(f'del {l}:\\weg.exe', P)
    cmd(f'chkdsk {l}: /f', r'Keine Fehler[^>]*\n' + P)
if SS > 1:
    cmd('convert d: /fs:ntfs', r'nur auf Platten mit(.|\n)*?' + P)
aus()
for (a, n), (art, _) in zip(t, arten):
    p = pruefe(a, n, art)
    if inhalt(p, art, 'zwei.bin') != probe:
        v.fehler(f'{art}: zwei.bin ist anders')
if gpt:
    g = [str(x)[:8] for x in gpt_pruefen()]
    if g != ['ebd0a0a2'] * 2 + ['0fc63daf', 'ebd0a0a2']:
        v.fehler(f'Arten in der GPT: {g}')
sys.exit(v.ende(f'Sektoren zu {SEK}' + (', GPT' if gpt else '')))
