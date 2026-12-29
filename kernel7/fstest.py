#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Prueft HPFS und ext mit WTEST von einer Diskette aus, die Platte hat nur
eine Partition mit diesem Dateisystem.

  fstest.py voll    art wtest.elf abbild.img [qemu-Schalter]
      Bau TEST=WRITE; danach prueft hpfsck.py bzw. e2fsck, und jede Datei wird
      ohne AT-DOS gelesen und verglichen
  fstest.py absturz art wtest.elf abbild.img laeufe [qemu-Schalter]
      Bau TEST=CRASH; schaltet mittendrin aus: was als gesichert gemeldet war,
      muss da sein
  art: hpfs, ext2, ext3, ext4, ntfs; -bus=... wie writetest.py; -kb=n Blockgroesse von ext
  bzw. Clustergroesse von NTFS (0 = 512 Byte); NTFS braucht das Paket ntfs-3g und
  zum Nachspielen -host=ntfshost"""
import os, random, re, shutil, struct, subprocess, sys, tempfile, time, zlib
from qemutty import anschluss
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../tools'))
import hpfsck, ntfsck

was, art, wtest, abbild = sys.argv[1:5]
rest = sys.argv[5:]
kb = [x for x in rest if x.startswith('-kb=')]
rest = [x for x in rest if x not in kb]
host = [x[6:] for x in rest if x.startswith('-host=')]
rest = [x for x in rest if not x.startswith('-host=')]
kb = int(kb[0][4:]) if kb else 4 if art == 'ntfs' else 1
laeufe = int(rest.pop(0)) if was == 'absturz' else 1
ort = anschluss(rest)
START, N = 2048, 60 << 11               # 60 MB
T = tempfile.mkdtemp()
D, P = T + '/d.img', T + '/p.img'
bad = 0


def fehler(text):
    global bad
    bad += 1
    print('  FEHLER', text)


class Hpfs(hpfsck.Check):
    """sammelt nebenbei, wo die Dateien liegen"""
    def __init__(self, f):
        self.wo = {}
        super().__init__(f, 0)

    def extents(self, fno, f, size, path):
        super().extents(fno, f, size, path)
        r, n = [], len(self.errors)
        self.btree(f, 56, 64, 8, 12, fno, True, r, path, 0)
        del self.errors[n:]             # alles doppelt belegt
        self.wo[path.decode('cp437').upper()] = size, r

    def lies(self, pfad):
        x = self.wo.get(pfad.upper())
        return x and b''.join(self.sec(d, n) for _, n, d in x[1])[:x[0]]


def anlegen():
    baum = T + '/baum'
    shutil.rmtree(baum, ignore_errors=True)
    os.mkdir(baum)
    shutil.copy(wtest, baum + '/WTEST.EXE')
    if os.path.exists(P):
        os.remove(P)
    if art == 'hpfs':
        a = [sys.executable, '../tools/mkhpfs.py', P, '--sectors', str(N), '--add', baum]
    elif art == 'ntfs':
        open(P, 'wb').truncate(N * 512)
        a = ['mkntfs', '-F', '-Q', '-q', '-p', str(START), '-H', '255', '-S', '63', '-s', '512',
             '-c', str(kb * 1024 or 512), P]
    else:
        a = ['mke2fs', '-q', '-t', art, '-b', str(kb * 1024), '-d', baum, P, f'{N // 2}k']
    subprocess.run(a, check=True, capture_output=True,
                   cwd=os.path.dirname(os.path.abspath(__file__)))
    if art == 'ntfs':
        subprocess.run(['ntfscp', '-f', P, baum + '/WTEST.EXE', 'WTEST.EXE'], check=True, capture_output=True)
    m = bytearray(512)
    struct.pack_into('<B3sB3sII', m, 446, 0, b'\xfe\xff\xff', 7 if art in ('hpfs', 'ntfs') else 0x83,
                     b'\xfe\xff\xff', START, N)
    m[510:] = b'\x55\xaa'
    with open(D, 'wb') as f:
        f.write(m)
        f.seek(START * 512)
        f.write(open(P, 'rb').read())


def pruefen(streng):
    """-> Funktion Pfad -> Inhalt; streng: das Laufwerk muss sauber sein"""
    with open(D, 'rb') as f, open(P, 'wb') as g:
        f.seek(START * 512)
        g.write(f.read(N * 512))
    if art == 'hpfs':
        h = Hpfs(open(P, 'rb'))
        h.run(False)
        harmlos = [] if streng else [x for x in h.errors + h.warn if 'verloren' in x or 'Name im Fnode' in x]
        if [x for x in h.errors if x not in harmlos]:
            fehler('hpfsck: ' + '\n'.join(h.errors[:12]))
        if streng and (h.warn or h.dirty):
            fehler(f'hpfsck: {h.warn[:5]}, in Benutzung: {h.dirty}')
        return h.lies
    if art == 'ntfs':
        if not streng:                  # das Protokoll kennt nur der Code des Kernels
            r = subprocess.run([host[0], P, '-x'], input=b'S\n', capture_output=True)
            if r.returncode or r.stderr:
                fehler('Nachspielen: ' + r.stderr.decode(errors='replace')[:800])
        e = ntfsck.Vol(P).check()
        if e:
            fehler('ntfsck: ' + '\n'.join(e[:12]))

        def lies(pfad):
            r = subprocess.run(['ntfscat', '-f', P, pfad.replace('\\', '/')], capture_output=True)
            return None if r.returncode else r.stdout
        return lies
    if not streng:                      # Journal nachspielen wie beim Start
        subprocess.run(['e2fsck', '-p' if art in ('ext3', 'ext4') else '-y', P], capture_output=True)
    r = subprocess.run(['e2fsck', '-fn', P], capture_output=True, text=True)
    if r.returncode:
        fehler('e2fsck: ' + r.stdout[:1500])

    def lies(pfad):
        q = pfad.replace('\\', '/')
        a = T + '/a'
        if os.path.exists(a):
            os.remove(a)
        subprocess.run(['debugfs', '-R', f'dump "{q}" {a}', P], capture_output=True)
        return open(a, 'rb').read() if os.path.exists(a) else None
    return lies


for lauf in range(laeufe):
    anlegen()
    log = T + '/log'
    open(log, 'w').close()
    drive, dev = ort(0)
    q = subprocess.Popen(
        ['qemu-system-i386', '-display', 'none', '-net', 'none', '-no-reboot',
         '-debugcon', 'file:' + log, '-boot', 'a', '-global', 'isa-fdc.bootindexA=0',
         '-drive', f'file={abbild},if=floppy,format=raw,snapshot=on',
         *[x.partition(',bootindex')[0] for x in dev],
         '-drive', f'file={D},format=raw,{drive},cache=writeback'] + rest,
        stderr=subprocess.DEVNULL)

    def text():
        return open(log, 'rb').read().decode('cp437')
    if was == 'voll':
        for _ in range(400):
            time.sleep(.25)
            t = text()
            if re.search('TEST WRITE: Ende|angehalten', t) or q.poll() is not None:
                break
        time.sleep(6)                   # das Laufwerk gilt jetzt als sauber
    else:
        for _ in range(1000):
            if 'START' in text() or q.poll() is not None:
                break
            time.sleep(.02)
        time.sleep(random.Random(lauf).random() * 3 + .1)
    q.kill()
    q.wait()
    t = text()
    lies = pruefen(was == 'voll')
    if was == 'voll':
        for z in t.splitlines():
            if re.match(r'C: |  (FEHLER|Zeit)|    |  vorher|\d+ KB|.*scheitert|.*nicht (les|besch)', z):
                print(z)
        if 'TEST WRITE: 0 Fehler, OK' not in t:
            fehler('WTEST')
            print(t[-1500:])
        n = 0
        for m in re.finditer(r'^DATEI ([0-9a-f]+) (\d+) ([0-9a-f]+)', t, re.M):
            n += 1
            name = bytes.fromhex(m[1]).decode()
            b = lies(name[2:])
            if b is None or len(b) != int(m[2]) or zlib.crc32(b) != int(m[3], 16):
                fehler(f'{name}: {None if b is None else len(b)} statt {m[2]}')
        print(f'  {n} Dateien verglichen')
        if n < 25:
            fehler('zu wenige')
    else:
        s = re.findall(r'^SICHER (\d+)\n', t, re.M)
        sicher = int(s[-1]) if s else -1
        for n in range(max(0, sicher - 30), sicher + 1):
            size = 1 + n * 7919 % 30000
            b = lies(f'\\K\\Datei Nummer {n}.dat')
            if b != bytes((n * 31 + i * 7 + (i >> 8)) & 255 for i in range(size)):
                fehler(f'Lauf {lauf}: Datei {n} (gesichert bis {sicher}): '
                       f'{None if b is None else len(b)} statt {size}')
        b = lies('\\K\\TAUSCH')
        if sicher >= 0 and (b is None or not re.fullmatch(rb'Stand \d+', b) or
                            int(b[6:]) < sicher + 1):
            fehler(f'Lauf {lauf}: TAUSCH = {b}, gesichert bis {sicher}')
        print(f'  Lauf {lauf}: gesichert bis {sicher}')
if os.environ.get('ZEIGEN'):
    print(t)
shutil.rmtree(T)
print(f'TEST {art} {was}: {bad} Fehler, ' + ('FEHLER' if bad else 'OK'))
sys.exit(bad != 0)
