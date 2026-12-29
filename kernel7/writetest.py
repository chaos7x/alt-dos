#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Prueft das Schreiben mit fremden Werkzeugen (fsck.fat, mtools).

  writetest.py voll    abbild.img plattenverzeichnis [qemu-Schalter]
      laesst WTEST laufen (Bau TEST=WRITE) und vergleicht jede Datei
  writetest.py absturz abbild.img plattenverzeichnis laeufe [qemu-Schalter]
      Bau TEST=CRASH; schaltet mittendrin aus: was als gesichert gemeldet
      war, muss da sein, das Dateisystem darf hoechstens Reste enthalten
  writetest.py defekt  abbild.img plattenverzeichnis [qemu-Schalter]
      Bau TEST=WRITE; auf D: ist ein Sektor nicht beschreibbar: nur seine
      Seite geht verloren, das wird gemeldet, D: bleibt benutzbar

  Vor den qemu-Schaltern -bus=ide|blk|blk-alt|scsi|single|ahci|ncr|nvme: woran
  die Platten haengen (Vorgabe ide)"""
import os, random, re, shutil, struct, subprocess, sys, tempfile, time, zlib
from qemutty import anschluss

art, abbild, platten = sys.argv[1:4]
rest = sys.argv[4:]
CHK = os.environ.get('CHKHOST')
ort = anschluss(rest)
env = dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C.UTF-8')
bad = 0


def fehler(text):
    global bad
    bad += 1
    print('  FEHLER', text)


def teile(img):
    """Partitionen in der Reihenfolge der Laufwerksbuchstaben"""
    d = open(img, 'rb').read()
    prim, log = [], []
    for i in range(4):
        typ, start, n = d[0x1C2 + i * 16], *struct.unpack_from('<II', d, 0x1C6 + i * 16)
        if typ in (5, 15):
            at = start
            while True:
                s, m = struct.unpack_from('<II', d, at * 512 + 0x1C6)
                log.append((at + s, m))
                if not d[at * 512 + 0x1D2]:
                    break
                at = start + struct.unpack_from('<I', d, at * 512 + 0x1D6)[0]
        elif typ:
            prim.append((start, n))
    return prim, log, d


def fsck(p):
    r = subprocess.run(['fsck.fat', '-nv', p], capture_output=True, env=env)
    return r.returncode, (r.stdout + r.stderr).decode('latin-1')


def holen(p, pfad):
    pfad = pfad.replace('[', '\\[')         # mtools kennt Muster
    r = subprocess.run(['mtype', '-i', p, '::' + pfad], capture_output=True, env=env)
    return r.stdout if not r.returncode else None


def start(T, extra):
    log = T + '/log'
    open(log, 'w').close()
    a = ['qemu-system-i386', '-display', 'none', '-net', 'none', '-no-reboot',
         '-debugcon', 'file:' + log, '-boot', 'a', '-global', 'isa-fdc.bootindexA=0',
         '-drive', f'file={abbild},if=floppy,format=raw,snapshot=on']
    for i in (0, 1):
        drive, dev = ort(i)
        a += [x.partition(',bootindex')[0] for x in dev]        # geht -boot a vor
        if i and art == 'defekt':
            a += ['-drive', f'{drive},driver=raw,file.driver=blkdebug,'
                  f'file.image.driver=file,file.image.filename={T}/d1.img,'
                  'file.inject-error.0.event=write_aio,'
                  'file.inject-error.0.sector=5000']
            continue
        a += ['-drive', f'file={T}/d{i}.img,format=raw,{drive},cache=writeback']
    return subprocess.Popen(a + extra, stderr=subprocess.DEVNULL), log


def lies(log):
    return open(log, 'rb').read().decode('cp437')


T = tempfile.mkdtemp()
laeufe = int(rest.pop(0)) if art == 'absturz' else 1
for lauf in range(laeufe):
    for i in (0, 1):
        shutil.copy(f'{platten}/d{i}.img', T)
    q, log = start(T, rest)
    if art != 'absturz':
        for _ in range(1200):
            time.sleep(.25)
            t = lies(log)
            if 'TEST WRITE: Ende' in t or 'angehalten' in t or q.poll() is not None:
                break
        time.sleep(6)                   # Laufwerke gelten jetzt als sauber
    else:
        while 'START' not in lies(log) and q.poll() is None:
            time.sleep(.02)
        time.sleep(random.Random(lauf).random() * 3 + .1)
    q.kill()
    q.wait()
    t = lies(log)
    if art == 'voll':
        for z in t.splitlines():
            if re.match(r'  (FEHLER|Zeit)|.*Ergebnis, Stelle|    |TEST|.*scheitert|.*nicht (les|besch)', z):
                print(z)
        if 'TEST WRITE: 0 Fehler, OK' not in t:
            fehler('WTEST')
            print(t[-1500:])
    if art == 'defekt':
        rest_ok = not re.search(r'FEHLER [CEF]:', t)
        if t.count('D: Daten konnten nicht geschrieben werden') != 1 or \
                'nimmt nichts mehr an' in t or not rest_ok or \
                'TEST WRITE: Ende' not in t:
            fehler('defekter Sektor:\n' + t[-3000:])
    p0, l0, d0 = teile(T + '/d0.img')
    p1, l1, d1 = teile(T + '/d1.img')
    vols = [(d0, x) for x in p0] + [(d1, x) for x in p1] + \
           [(d0, x) for x in l0] + [(d1, x) for x in l1]
    pfade = {}
    for i, (d, (s, n)) in enumerate(vols):
        p = f'{T}/v{i}.img'
        open(p, 'wb').write(d[s * 512:(s + n) * 512])
        pfade[chr(67 + i)] = p
        if art == 'voll' or i == (art == 'defekt'):
            rc, aus = fsck(p)
            if art == 'voll':
                if rc:
                    fehler(f'fsck.fat {chr(67 + i)}:\n{aus}')
                b = open(p, 'rb').read(512)
                f32 = not struct.unpack_from('<H', b, 22)[0]
                res = struct.unpack_from('<H', b, 14)[0] * 512
                per = (struct.unpack_from('<I', b, 36)[0] if f32 else
                       struct.unpack_from('<H', b, 22)[0]) * 512
                v = open(p, 'rb').read(res + 2 * per)
                if v[res:res + per] != v[res + per:]:
                    fehler(f'{chr(67 + i)}: die beiden FATs sind verschieden')
                if i in (0, 3) and not v[res + 3] & 0x80 or i == 2 and not v[res + 7] & 8:
                    fehler(f'{chr(67 + i)}: nicht als sauber gekennzeichnet')
            # Erlaubt: FATs verschieden (die erste gilt, sie ist neuer), dazu
            # ein Umbenennen mittendrin: beide Namen, dieselbe Datei
            aus = aus.replace('/K/TAUSCH  and\n/K/NEU\n  share clusters', '')
            if art != 'voll' and re.search(r'share cluster|Bad|bad|contains a free|circular|'
                           r'Contains|Duplicate|Start cluster', aus):
                fehler(f'Lauf {lauf}: fsck.fat\n{aus}')
            # mit dem eigenen Pruefkern (chk/host.c) ist danach alles in Ordnung
            if art == 'absturz' and CHK:
                r = subprocess.run([CHK, p, '/F'], capture_output=True)
                chk = r.stdout.decode('cp437')
                rc2, aus2 = fsck(p)
                if r.returncode > 1 or rc2:
                    fehler(f'Lauf {lauf}: CHKDSK /F {r.returncode}\n{chk}\n{aus2}')
    if art == 'voll':
        n = 0
        for m in re.finditer(r'^DATEI ([0-9a-f]+) (\d+) ([0-9a-f]+)', t, re.M):
            n += 1
            name = bytes.fromhex(m[1]).decode()
            b = holen(pfade[name[0]], name[2:].replace('\\', '/'))
            if b is None or len(b) != int(m[2]) or zlib.crc32(b) != int(m[3], 16):
                fehler(f'{name}: {None if b is None else len(b)} statt {m[2]}')
        print(f'  {n} Dateien mit mtools verglichen')
        # was vorher da war, ist unveraendert
        for z in holen(pfade['C'], '/LISTE.TXT').decode().splitlines():
            name, size, crc = z.split('\t')
            b = holen(pfade[name[0]], name[2:].replace('\\', '/'))
            if b is None or zlib.crc32(b) != int(crc, 16):
                fehler(f'alte Datei {name} beschaedigt')
    elif art == 'absturz':
        s = re.findall(r'^SICHER (\d+)\n', t, re.M)
        sicher = int(s[-1]) if s else -1
        for n in range(max(0, sicher - 30), sicher + 1):
            size = 1 + n * 7919 % 30000
            want = bytes((n * 31 + i * 7 + (i >> 8)) & 255 for i in range(size))
            b = holen(pfade['C'], f'/K/Datei Nummer {n}.dat')
            # die aeltesten darf der letzte Abschnitt schon geloescht haben
            if b != want:
                fehler(f'Lauf {lauf}: Datei {n} (gesichert bis {sicher}): '
                       f'{None if b is None else len(b)} statt {size}')
        b = holen(pfade['C'], '/K/TAUSCH')
        if b is None or not re.fullmatch(rb'Stand \d+', b) or \
                int(b[6:]) < sicher + 1:
            fehler(f'Lauf {lauf}: TAUSCH = {b}, gesichert bis {sicher}')
        print(f'  Lauf {lauf}: gesichert bis {sicher}, fsck.fat meldet {rc}')
        if rc and lauf == 0:
            print(aus)
shutil.rmtree(T)
print(f'TEST {art}: {bad} Fehler, ' + ('FEHLER' if bad else 'OK'))
sys.exit(bad != 0)
