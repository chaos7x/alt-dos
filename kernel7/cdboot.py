#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Start von der Setup-CD in QEMU, SETUP auf die einzige, leere Platte und
danach allein von ihr starten.

  cdboot.py bauverzeichnis [--mb=n] [-fs=1..5] [-bus=ide|scsi|ahci] [-uefi] [qemu-Schalter]"""
import atexit, filecmp, os, subprocess, sys
from qemutty import Maschine, anschluss

bau, rest = sys.argv[1], sys.argv[2:]
mb = 100
for x in [x for x in rest if x.startswith('--mb=')]:
    rest.remove(x)
    mb = int(x[5:])
fs = next((x[4:] for x in rest if x.startswith('-fs=')), '')    # Nummer in SETUP, '' = Vorgabe
rest = [x for x in rest if not x.startswith('-fs=')]
bus = next((x[5:] for x in rest if x.startswith('-bus=')), 'ide')
a, dev = anschluss(rest)(0)
P = r'[A-Z]:\\>$'
v = Maschine()
atexit.register(lambda: v.q.poll() is None and v.q.kill())
C = v.T + '/c.img'
with open(C, 'wb') as f:
    f.truncate(mb << 20)
cd = {'ide': ['if=ide,index=2,media=cdrom'],
      'ahci': ['if=none,id=cd', 'ide-cd,drive=cd,bus=sata.1,bootindex=1'],
      'scsi': ['if=none,id=cd', 'scsi-cd,drive=cd,bus=s.0,scsi-id=1,bootindex=1']}[bus]
platte = ['-drive', f'file={C},{a},format=raw', *dev]
cdrom = ['-drive', f'file={bau}/atdos7-cd.iso,readonly=on,{cd[0]}',
         *[y for x in cd[1:] for y in ('-device', x)], '-boot', 'order=cd']


def neu(*opt, bis):
    v.at = 0
    for f in 'mon', 'log':
        if os.path.exists(f'{v.T}/{f}'):
            os.remove(f'{v.T}/{f}')
    v.start(*opt, *rest, bis=bis)


# Platte noch leer: startet ohne Rueckfrage, SETUP kommt von selbst
neu(*platte, *cdrom, bis=r'AT-DOS .* einrichten')
v.wait(r'  1 .* leer', 'leere Platte')
v.wait(r'Esc = Ende\? $', 'SETUP')
v.keys('ret')
v.wait(r'Fortfahren \(J/N\)\? $', 'SETUP')
v.keys('n')
v.wait(r'nichts geändert\.\n(.*\n)*C:\\>$', 'Abbruch')
v.cmd('echo x> c:\\x.txt', r'(verweigert|schreibgesch).*\n(.*\n)*' + P)
if 'TEMP=' in v.cmd('set', r'(.*=.*\n)*CDSTART=1\n(.*\n)*' + P)[0]:
    v.fehler('TEMP zeigt auf die CD')
v.cmd('dir c:\\dos\\system', r'CONHOST\.EXE\n(.*\n)*' + P)
v.type('setup')
v.keys('ret')
v.wait(r'Esc = Ende\? $', 'SETUP')
v.keys(fs or 'ret')
v.wait(r'Fortfahren \(J/N\)\? $', 'SETUP')
v.keys('j')
v.wait(r'Partition ist Laufwerk D:', 'Aufteilen', 30)
v.wait(r'Fertig\. .*allein, die CD kann heraus\.\n\nJetzt neu starten \(J/N\)\? $', 'Einrichten', 90)
v.keys('n')
v.wait(P, 'Ende')
v.type('shutdown')
v.keys('ret', 'j')
v.aus([], 'SHUTDOWN')

# allein von der Platte
neu(*platte, bis=r'AT-DOS 7')
v.wait(P, 'Start von der Platte', 40)
if 'einrichten' in v.text():
    v.fehler('SETUP startet auch von der Platte')
v.cmd('attrib c:\\cmd.exe', r'CMD\.EXE\n' + P)
v.cmd('attrib c:\\dos\\edit.exe', r'EDIT\.EXE\n' + P)
v.cmd('echo x> c:\\x.txt', P)
v.type('shutdown')
v.keys('ret', 'j')
v.aus([], 'SHUTDOWN')
import struct
with open(C, 'rb') as f:
    f.seek(446 + 8)
    start, n = struct.unpack('<II', f.read(8))
p = v.T + '/p'
subprocess.run(['dd', f'if={C}', f'of={p}', 'bs=512', f'skip={start}', f'count={n}', 'conv=sparse',
                'status=none'], check=True)
hier = os.path.dirname(os.path.abspath(__file__))
r = subprocess.run(['fsck.fat', '-n', p] if fs in ('', '1', '2') else ['e2fsck', '-fn', p] if fs > '3' else
                   ['python3', hier + '/../tools/hpfsck.py', p], capture_output=True, text=True, errors='replace')
if r.returncode:
    v.fehler(r.stdout[:900])
if fs > '2':
    sys.exit(v.ende('Setup-CD'))        # die Dateien vergleicht fsboot.py
os.mkdir(v.T + '/neu')
subprocess.run(['mcopy', '-s', '-n', '-i', p, '::/', v.T + '/neu'], check=True,
               env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))
for d, _, fs in os.walk(bau + '/cd'):
    for f in fs:
        ziel = os.path.join(v.T, 'neu', os.path.relpath(d, bau + '/cd'), f)
        if not os.path.exists(ziel) or not filecmp.cmp(os.path.join(d, f), ziel, False):
            v.fehler(f'{f} fehlt oder ist anders')
sys.exit(v.ende('Setup-CD'))
