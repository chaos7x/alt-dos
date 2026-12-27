#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Disketten und CDs im laufenden System (QEMU): lesen, schreiben, wechseln,
herausnehmen, formatieren, Joliet, Rock Ridge und reine ISO-Namen.

  cdtest.py bauverzeichnis [-bus=ide|scsi|ahci|ncr] [qemu-Schalter]"""
import atexit, os, random, shutil, subprocess, sys, time
from qemutty import Maschine, anschluss

bau, rest = sys.argv[1], sys.argv[2:]
bus = next((x[5:] for x in rest if x.startswith('-bus=')), 'ide')
a, dev = anschluss(rest)(0)
v = Maschine()
atexit.register(lambda: v.q.poll() is None and v.q.kill())
T, cmd = v.T, v.cmd
env = dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C.UTF-8')
P = r'C:\\>$'
random.seed(5)


def sh(*k):
    subprocess.run(k, check=True, env=env, capture_output=True)


# Inhalt: drei CDs mit verschiedenen Namen, zwei Disketten
q = T + '/q'
os.makedirs(q + '/Unterordner mit Größe/zwei')
gross = random.randbytes(2500000)
for n, d in (('Eine lange Datei.txt', b'Hallo von der CD\r\n'), ('KURZ.TXT', b'kurz\r\n'),
             ('gross.bin', gross), ('Unterordner mit Größe/zwei/innen.txt', b'tief\r\n'),
             ('leer.txt', b'')):
    open(f'{q}/{n}', 'wb').write(d)
for i in range(150):                    # Verzeichnis ueber mehrere Bloecke
    open(f'{q}/Unterordner mit Größe/Datei Nummer {i}.dat', 'w').write(str(i))
iso = ['genisoimage', '-quiet', '-input-charset', 'utf-8']
sh(*iso, '-J', '-r', '-V', 'JOLIET', '-o', T + '/j.iso', q)
sh(*iso, '-r', '-V', 'ROCKRIDGE', '-o', T + '/r.iso', q)
sh(*iso, '-V', 'NURISO', '-o', T + '/i.iso', q)
open(T + '/a.txt', 'w').write('alt\r\n')
for n, k in (('fd1', '1440'), ('fd2', '720')):
    sh('mformat', '-C', '-f', k, '-v', n.upper(), '-i', f'{T}/{n}.img', '::')
    sh('mcopy', '-i', f'{T}/{n}.img', T + '/a.txt', f'::{n.upper()}.TXT')
hd = T + '/hd.img'
shutil.copy(bau + '/atdos7-hd.img', hd)
cd = {'ide': ['if=ide,index=2,media=cdrom,id=cd'],
      'ahci': ['if=none,id=cd', 'ide-cd,drive=cd,bus=sata.1'],
      'scsi': ['if=none,id=cd', 'scsi-cd,drive=cd,bus=s.0,scsi-id=1'],
      'ncr': ['if=none,id=cd', 'scsi-cd,drive=cd,bus=s.0,scsi-id=6']}[bus]
v.start('-drive', f'file={hd},{a},format=raw', *dev,
        '-drive', f'file={T}/j.iso,readonly=on,{cd[0]}', *[y for x in cd[1:] for y in ('-device', x)],
        '-drive', f'file={T}/fd1.img,if=floppy,format=raw', *rest)


def mon(*k):
    for x in k:
        v.s.sendall((x + '\n').encode())
        time.sleep(.7)
    time.sleep(1)


# CD mit Joliet
cmd('dir d:', r'ist JOLIET\n(.*\n)*.*Eine lange Datei\.txt\n(.*\n)*.* 4 Datei.*2\.500\.024 Bytes\n(.*\n)*' + P)
cmd('type "d:\\eine LANGE datei.txt"', r'\nHallo von der CD\n' + P)
cmd('type "d:\\unterordner mit größe\\zwei\\innen.txt"', r'\ntief\n' + P)
cmd('dir "d:\\unterordner mit größe"', r'Nummer 149\.dat\n(.*\n)*.* 150 Datei')
cmd('type "d:\\unterordner mit größe\\datei nummer 77.dat"', r'"\n77\n?' + P)
cmd('copy d:\\gross.bin c:\\g.bin', r'1 Datei')
cmd('fc /b d:\\gross.bin c:\\g.bin', r'Keine Unterschiede')
cmd('echo x> d:\\y.txt', r'(verweigert|schreibgesch).*\n' + P)
cmd('del d:\\kurz.txt', r'(verweigert|schreibgesch).*\n' + P)
cmd('format d: /q', r'schreibgesch.*\n' + P)
# Wechsel, auch waehrend noch etwas offen ist
mon(f'change cd {T}/r.iso' if bus == 'ide' else f'change cd {T}/r.iso')
cmd('dir d:', r'ist ROCKRIDGE\n(.*\n)*.*Eine lange Datei\.txt\n(.*\n)*' + P)
cmd('type "d:\\unterordner mit größe\\zwei\\innen.txt"', r'\ntief\n' + P)
mon('eject cd')
cmd('dir d:', r'keine CD eingelegt\.\n' + P)
cmd('type d:\\kurz.txt', r'nicht bereit.*\n' + P)
mon(f'change cd {T}/i.iso')
cmd('dir d:', r'ist NURISO\n(.*\n)*.*EINE_LAN\.TXT\n(.*\n)*' + P)
cmd('type d:\\kurz.txt', r'\nkurz\n' + P)
cmd('more d:\\kurz.txt', r'kurz\n(.*\n)*' + P)

# Disketten
cmd('dir a:', r'ist FD1\n(.*\n)*FD1.*|FD1\.TXT\n(.*\n)*' + P)
cmd('copy c:\\cmd.exe a:', r'1 Datei')
cmd('md a:\\neu', P)
cmd('copy a:cmd.exe a:\\neu\\zwei.exe', r'1 Datei')
cmd('fc /b c:\\cmd.exe a:\\neu\\zwei.exe', r'Keine Unterschiede')
cmd('copy d:\\gross.bin a:', r'voll\.\n(.*\n)*' + P)
mon(f'change floppy0 {T}/fd2.img raw')
cmd('dir a:', r'FD2\.TXT\n(.*\n)*' + P)
cmd('echo neu> a:\\fd2.txt', P)
cmd('type a:fd2.txt', r'\nneu\n' + P)
mon(f'change floppy0 {T}/fd1.img raw')
cmd('type a:fd1.txt', r'\nalt\n' + P)
mon('eject floppy0')
cmd('type a:fd1.txt', r'keine Diskette eingelegt\.\n' + P)
cmd('format a: /q', r'nicht bereit.*\n' + P)
mon(f'change floppy0 {T}/fd2.img raw read-only')
cmd('del a:\\fd2.txt', r'(verweigert|schreibgesch).*\n' + P)
cmd('type a:\\fd2.txt', r'\nneu\n' + P)
cmd('format a: /q', r'schreibgesch.*\n' + P)
# formatieren, danach pruefen; fremde und leere Disketten
open(T + '/fd3.img', 'wb').write(b'\xf6' * 1474560)
mon(f'change floppy0 {T}/fd3.img raw read-write')
cmd('dir a:', r'nicht formatiert.*\n' + P)
v.type('format a: /v:Frisch')
v.keys('ret')
v.wait(r'DISKETTE IN LAUFWERK A: .*\n.*\(J/N\)\? $', 'FORMAT')
v.keys('j')
v.wait(r' 1440 KB \.\.\.\n(.*\n)*.*FAT12.*\n(.*\n)* +1\.457\.664 Byte Speicher.*\n(.*\n)*' + P, 'FORMAT', 60)
cmd('copy c:\\cmd.exe a:', r'1 Datei')
cmd('chkdsk a:', r'Byte Speicherplatz insgesamt(.*\n)*' + P)
cmd('sys a:', r'Startdisketten.*\n' + P)
cmd('format a: /s /q', r'Startdisketten.*\n' + P)
cmd('dir a:', r'ist FRISCH\n(.*\n)*' + P)
v.type('shutdown')
v.keys('ret', 'j')
v.aus([hd], 'SHUTDOWN')
for n in 'fd1', 'fd2', 'fd3':
    r = subprocess.run(['fsck.fat', '-n', f'{T}/{n}.img'], capture_output=True, text=True, env=env)
    if r.returncode:
        v.fehler(f'{n}: {r.stdout}')
sh('mcopy', '-i', T + '/fd1.img', '::NEU/ZWEI.EXE', T + '/z')
sh('mcopy', '-i', T + '/fd3.img', '::CMD.EXE', T + '/y')
for n in 'zy':
    if open(f'{T}/{n}', 'rb').read() != open(bau + '/cmd.elf', 'rb').read():
        v.fehler('Datei auf der Diskette ist anders')
sys.exit(v.ende('Diskette und CD'))
