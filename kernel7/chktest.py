#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Prueft den Pruefkern von CHKDSK und AUTOCHK (chk/fat.c) auf dem Baurechner.

  chktest.py chkhost faelle        gezielte Schaeden auf FAT12, FAT16, FAT32
  chktest.py chkhost defekt        /R mit defekten Sektoren an jeder Stelle
  chktest.py chkhost zufall N [S]  N zufaellige Schaeden, Startwert S

Nach /F muss fsck.fat -n ohne Befund sein, ein zweiter Lauf auch, und ohne /F
darf sich kein Byte aendern. Dateien, die der Schaden nicht trifft, muessen
Byte fuer Byte stimmen."""
import os, random, re, shutil, struct, subprocess, sys, tempfile

host = art = ''
T = tempfile.mkdtemp()
env = dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C.UTF-8')
bad = 0


def run(*a, **k):
    return subprocess.run(a, capture_output=True, env=dict(env, **k), timeout=60)


class Fs:
    """nur so viel FAT, wie die Schaeden brauchen"""
    def __init__(self, b):
        self.b = b = bytearray(b)
        r = lambda o, n=2: int.from_bytes(b[o:o + n], 'little')
        self.per = r(22) or r(36, 4)
        self.fat = r(14) * 512
        self.n = b[16]
        self.rn = r(17) * 32
        self.root = self.fat + self.n * self.per * 512
        self.data = self.root + self.rn
        self.c = b[13] * 512
        self.nclus = ((r(19) or r(32, 4)) * 512 - self.data) // self.c
        self.bits = 12 if self.nclus < 4085 else 16 if self.nclus < 65525 else 32
        self.rootc = r(44, 4) if self.bits == 32 else 0

    def get(self, c):
        o = self.fat + c * self.bits // 8
        v = int.from_bytes(self.b[o:o + 4], 'little')
        return v >> 4 & 0xFFF if self.bits == 12 and c & 1 else v & (1 << min(self.bits, 28)) - 1

    def put(self, c, v, alle=True):
        for k in range(self.n if alle else 1):
            o = self.fat + k * self.per * 512 + c * self.bits // 8
            w = int.from_bytes(self.b[o:o + 4], 'little')
            m = (1 << min(self.bits, 28)) - 1
            s = 4 if self.bits == 12 and c & 1 else 0
            w = w & ~(m << s) | (v & m) << s
            self.b[o:o + 4] = w.to_bytes(4, 'little')

    def off(self, c): return self.data + (c - 2) * self.c

    def chain(self, c):
        r = []
        while 2 <= c < self.nclus + 2 and c not in r:
            r.append(c)
            c = self.get(c)
        return r

    def slots(self, c):
        for o, n in ([(self.root, self.rn)] if not c else
                     [(self.off(k), self.c) for k in self.chain(c)]):
            yield from range(o, o + n, 32)

    def find(self, pfad):
        """Stelle des kurzen Eintrags"""
        c = self.rootc
        for t in pfad.split('/'):
            n, _, e = t.partition('.')
            n = n.ljust(8).encode() + e.ljust(3).encode()
            for o in self.slots(c):
                if self.b[o:o + 11] == n and self.b[o + 11] != 15:
                    break
            else:
                raise KeyError(pfad)
            c = self.start(o)
        return o

    def start(self, o):
        b = self.b
        return b[o + 26] | b[o + 27] << 8 | (b[o + 20] | b[o + 21] << 8) << 16

    def set(self, o, start=None, size=None):
        if start is not None:
            struct.pack_into('<H', self.b, o + 26, start & 0xFFFF)
            if self.bits == 32:
                struct.pack_into('<H', self.b, o + 20, start >> 16)
        if size is not None:
            struct.pack_into('<I', self.b, o + 28, size)

    def leer(self, c):
        return [o for o in self.slots(c) if self.b[o] in (0, 0xE5)][0]


rnd = random.Random(5)
FILES = {'A.BIN': 40000, 'B.BIN': 9000, 'LEER.TXT': 0, 'EINS.TXT': 1,
         'D1/C.BIN': 30000, 'D1/D2/D.BIN': 20000, 'D1/D2/E.BIN': 5000,
         'D3/F.BIN': 7000}
data = {n: rnd.randbytes(s) for n, s in FILES.items()}


def make(bits):
    p = f'{T}/f{bits}.img'
    s = {12: 2880, 16: 32768 * 2, 32: 70000 * 2}[bits]
    with open(p, 'wb') as f:
        f.truncate(s * 512)
    subprocess.run(['mkfs.fat', '-F', str(bits), '-s', {12: '1', 16: '4', 32: '1'}[bits], p], check=True, stdout=subprocess.DEVNULL)
    run('mmd', '-i', p, '::D1', '::D1/D2', '::D3')
    for n, d in data.items():
        open(T + '/x', 'wb').write(d)
        run('mcopy', '-i', p, T + '/x', '::' + n)
    open(T + '/x', 'wb').write(b'lang' * 1000)
    run('mcopy', '-i', p, T + '/x', '::D3/Ein langer Name mit Ümlaut.txt')
    return Fs(open(p, 'rb').read())


def files(img):
    r = {}
    for n in data:
        k = run('mtype', '-i', img, '::' + n)
        r[n] = k.stdout if not k.returncode else None
    return r


def check(name, fs, heil=(), text='', rc=1, stop=0):
    global bad
    p = T + '/t.img'
    err = []
    open(p, 'wb').write(fs.b)
    a = run(host, p)
    if open(p, 'rb').read() != fs.b:
        err.append('ohne /F geschrieben')
    if stop:                            # Reparatur mittendrin abbrechen
        run(host, p, '/F', CHKSTOP=str(stop))
    b = run(host, p, '/F')
    c = run(host, p, '/F')
    f = run('fsck.fat', '-n', p)
    for n, r in ('ohne /F', a), ('/F', b), ('noch einmal', c):
        if r.stderr:
            err.append(n + ': ' + r.stderr.decode('latin-1')[:600])
    if rc is not None and (a.returncode, b.returncode) != (3 if rc else 0, rc):
        err.append(f'Rueckgabe {a.returncode}, {b.returncode}')
    # zu viele verlorene Ketten fuer FAT12/16: der Rest bleibt, und CHKDSK sagt es
    voll = rc is None and 'Das Stammverzeichnis ist voll' in b.stdout.decode('cp437')
    if voll and (b.returncode, c.returncode) != (3, 3):
        err.append(f'voll, aber Rueckgabe {b.returncode}, {c.returncode}')
    if c.returncode and rc != 3 and not voll:
        err.append('zweiter Lauf findet noch etwas: ' + c.stdout.decode('cp437')[:300])
    # Schoenheitsfehler, die DOS nicht stoeren und die der Zufall erzeugt
    harmlos = ('  Bad short file name', '  Auto-renaming', '  Renamed to', '/', '  Is a dot with no',
               'Start cluster field in VFAT', 'Reserved field in VFAT', 'There is no label', '  Auto-copying', 'Auto-setting', '\n', 'Leaving file', 'fsck.fat')
    if voll:
        harmlos += ('Reclaimed ', 'Orphaned ', 'Unused ', 'Cluster ')   # auch ihr Inhalt bleibt
    if rc is None and all(z.startswith(harmlos) or not z.strip()
                          for z in f.stdout.decode('latin-1').split('\n')):
        f.returncode = 0
    if f.returncode and rc != 3:
        err.append(f.stdout.decode('latin-1')[:600])
    out = b.stdout.decode('cp437')
    if text and text not in out:
        err.append(f'Text fehlt: {text}\n{out[:500]}')
    now = files(p) if heil else {}
    for n in heil:
        if now[n] != data[n]:
            err.append(f'{n} hat gelitten')
    if err:
        bad += 1
        print('  FEHLER', name, *err, sep='\n    ')
        open(f'/tmp/chk-fehler-{bad}.img', 'wb').write(fs.b)
    elif art == 'faelle':
        print('  ok', name)
    return Fs(open(p, 'rb').read()), out


def ohne(*weg):
    return [n for n in data if n not in weg]


def faelle(bits):
    global bad
    basis = make(bits)
    neu = lambda: Fs(basis.b)
    N = f'FAT{bits} '
    f = neu()
    check(N + 'heil', f, data, 'Keine Fehler', 0)
    f = neu()                           # verlorene Kette
    o = f.find('A.BIN')
    f.b[o] = 0xE5
    g, _ = check(N + 'verlorene Kette', f, ohne('A.BIN'), 'FILEnnnn.CHK')
    c = g.start(g.find('FILE0000.CHK'))
    if g.b[g.off(c):g.off(c) + g.c] != data['A.BIN'][:g.c]:
        print('  FEHLER Inhalt der .CHK')
    f = neu()                           # verlorener Baum: D1 samt D2
    f.b[f.find('D1')] = 0xE5
    g, _ = check(N + 'verlorener Baum', f, ohne('D1/C.BIN', 'D1/D2/D.BIN', 'D1/D2/E.BIN'), 'DIRnnnn.CHK')
    k = run('mtype', '-i', T + '/t.img', '::DIR0000.CHK/D2/D.BIN')
    if k.stdout != data['D1/D2/D.BIN']:
        print('  FEHLER Baum unvollstaendig')
    f = neu()                           # Datei zeigt in ein Verzeichnis
    f.put(f.chain(f.start(f.find('A.BIN')))[2], f.start(f.find('D1')))
    check(N + 'Datei in Verzeichnis', f, ohne('A.BIN'), 'querverbunden')
    f = neu()                           # zwei Dateien teilen das Ende
    f.put(f.chain(f.start(f.find('B.BIN')))[1], f.chain(f.start(f.find('A.BIN')))[3])
    check(N + 'Querverbindung', f, ohne('A.BIN', 'B.BIN'), 'querverbunden')
    f = neu()                           # Schleife in der Kette
    k = f.chain(f.start(f.find('A.BIN')))
    f.put(k[-1], k[0])
    check(N + 'Schleife in Datei', f, data)
    f = neu()
    k = f.start(f.find('D1/D2'))
    f.put(k, k)
    check(N + 'Schleife in Verzeichnis', f, data, 'querverbunden')
    f = neu()                           # D2 zeigt auf D1
    f.set(f.find('D1/D2'), f.start(f.find('D1')))
    check(N + 'Baum im Kreis', f, ohne('D1/D2/D.BIN', 'D1/D2/E.BIN'), 'Schleife')
    f = neu()                           # Groesse zu klein, zu gross
    f.set(f.find('A.BIN'), size=100)
    check(N + 'Kette zu lang', f, ohne('A.BIN'), 'angepaßt')
    f = neu()
    f.set(f.find('A.BIN'), size=900000)
    check(N + 'Kette zu kurz', f, ohne('A.BIN'), 'angepaßt')
    f = neu()
    f.set(f.find('B.BIN'), size=0)
    check(N + 'Groesse 0 mit Kette', f, ohne('B.BIN'), 'angepaßt')
    f = neu()
    f.set(f.find('B.BIN'), start=f.nclus + 2)
    check(N + 'Anfang ungueltig', f, ohne('B.BIN'), 'Erste')
    f = neu()                           # Kopien verschieden, erste defekt
    f.b[f.fat + f.per * 512 + 40] ^= 0x55
    check(N + 'zweite FAT anders', f, data, 'Kopie wird aus der ersten')
    f = neu()
    f.b[f.fat:f.fat + 512] = bytes(512)
    check(N + 'erste FAT genullt', f, data, 'aus der zweiten')
    f = neu()                           # Absturz beim Umbenennen
    o = f.find('B.BIN')
    z = f.leer(f.start(f.find('D3')))
    f.b[z:z + 32] = b'NEU     BIN' + f.b[o + 11:o + 32]
    check(N + 'zwei Eintraege', f, ohne('B.BIN'), 'Zweiter Eintrag')
    f = neu()
    f.b[z:z + 32] = b'NEU     BIN' + f.b[o + 11:o + 28] + b'\x11\0\0\0'
    f.b[z + 22] ^= 1
    check(N + 'fremder Eintrag auf derselben Kette', f, ohne('B.BIN'), 'querverbunden')
    f = neu()                           # reserviertes Bit im langen Namen
    o = f.b.index('Ein l'.encode('utf-16le')) - 1
    f.b[o + 11] |= 0x40
    g, _ = check(N + 'Attribut im langen Namen', f, data, 'berichtigt')
    if g.b[o + 11] != 0x0F or g.b[o] != 1:
        bad += 1
        print('  FEHLER langer Name nicht erhalten')
    f = neu()                           # langer Name ohne kurzen
    o = [o for o in f.slots(f.start(f.find('D3'))) if f.b[o + 11] == 15][-1] + 32
    k = f.chain(f.start(o))
    f.b[o] = 0xE5
    for c in k:
        f.put(c, 0)
    check(N + 'verwaister langer Name', f, data, 'verwaiste')
    f = neu()                           # . und ..
    o = f.off(f.start(f.find('D1/D2')))
    f.set(o, 3)
    f.set(o + 32, 0)
    check(N + '. und .. falsch', f, data, 'ist falsch')
    f = neu()
    f.b[o:o + 32] = bytes(32)
    check(N + '. fehlt', f, data, 'ist falsch')
    f = neu()                           # Verzeichnis ueberschrieben
    f.b[o:o + f.c] = random.Random(1).randbytes(f.c)
    check(N + 'Verzeichnis ueberschrieben', f, ohne('D1/D2/D.BIN', 'D1/D2/E.BIN'), 'bleibt als Datei')
    f = neu()                           # Muell im Stamm
    o = f.leer(f.rootc)
    f.b[o:o + 32] = bytes(range(1, 33))
    check(N + 'unlesbarer Eintrag', f, data, 'Unlesbarer')
    if bits > 12:                       # nur nicht abgemeldet
        f = neu()
        v = f.get(1)
        f.put(1, v & ~(1 << (15 if bits == 16 else 27)))
        g, _ = check(N + 'nicht abgemeldet', f, data, 'Keine Fehler', 0)
        if g.get(1) != v:
            print('  FEHLER Sauber-Bit fehlt')
    f = neu()                           # Stamm voll
    for i, o in enumerate([o for o in f.slots(f.rootc) if f.b[o] in (0, 0xE5)]):
        f.b[o:o + 32] = b'%08dX  ' % i + bytes([32]) + bytes(20)
    f.b[f.find('B.BIN')] = 0xE5         # genau ein Platz
    for n in ('A.BIN', 'EINS.TXT'):
        f.b[f.find(n)] = 0xE5
    k = f.find('D1/C.BIN'), f.find('D3/F.BIN'), f.find('D1/D2/D.BIN'), f.find('D1/D2/E.BIN')
    for o in k:
        f.b[o] = 0xE5
    check(N + 'Stammverzeichnis voll', f, ['LEER.TXT'], rc=1 if bits == 32 else 3)


def zufall(n, seed):
    basis = {b: make(b) for b in (12, 16, 32)}
    for i in range(n):
        r = random.Random(seed + i)
        f = Fs(basis[r.choice((12, 16, 32))].b)
        c = [k for k in range(2, 600) if f.get(k)]
        dirs = [0 if f.bits < 32 else f.rootc] + [f.start(f.find(d)) for d in ('D1', 'D1/D2', 'D3')]
        used = [o for d in dirs for o in f.slots(d) if f.b[o]]
        for _ in range(r.randint(1, 8)):
            k = r.randrange(6)
            if k < 2:                   # Kette umhaengen
                f.put(r.choice(c), r.choice(c + [0, 1, 0xFFFFFFF, r.randrange(1 << 28)]))
            elif k == 2:                # Byte in einem Eintrag
                o = r.randrange(31)       # ohne 12: fsck.fat deutet es eigen
                f.b[r.choice(used) + o + (o > 11)] = r.randrange(256)
            elif k == 3:                # Eintrag weg
                f.b[r.choice(used)] = r.choice((0xE5, 0))
            elif k == 4:                # Eintrag doppelt
                a, b = r.choice(used), r.choice(used)
                f.b[a:a + 32] = f.b[b:b + 32]
            else:                       # Sektor in FAT oder Verzeichnis
                o = r.choice([f.fat, f.fat + f.per * 512] + [o & ~511 for o in used])
                f.b[o:o + 512] = r.choice((bytes(512), r.randbytes(512)))
        check(f'Zufall {seed + i}', f, rc=None, stop=r.choice((0, 0, r.randint(1, 60))))
        if bad > 5:
            break


def defekt(bits):
    """Sektoren, die sich nicht lesen lassen (CHKBAD), ueberall einmal"""
    global bad
    fs0 = make(bits)
    lang = b'lang' * 1000

    def fall(name, secs, weg=(), text='', voll=0):
        """weg: Datei -> verlorene Bereiche (Anfang, Laenge)"""
        global bad
        err, fs, p = [], Fs(fs0.b), T + '/t.img'
        if voll:                        # kein freier Platz
            v = 2
            for c in range(2, fs.nclus + 2):
                if not fs.get(c):
                    fs.put(c, 0xFFFFFFF if v < 0 else v)
                    v = c
            o = fs.leer(fs.rootc)
            fs.b[o:o + 32] = b'VOLL    BIN\x20' + bytes(20)
            n = [c for c in range(2, fs.nclus + 2) if not fs0.get(c)]
            for a, b in zip(n, n[1:] + [0xFFFFFFF]):
                fs.put(a, b)
            fs.set(o, n[0], len(n) * fs.c)
        open(p, 'wb').write(fs.b)
        k = ' '.join(map(str, secs))
        a = run(host, p, '/R', CHKBAD=k)
        b = run(host, p, '/R', CHKBAD=k)
        f = run('fsck.fat', '-n', p)
        if a.returncode != (3 if voll else 1 if secs else 0) or a.stderr:
            err.append(f'/R: {a.returncode}')
        if b.returncode != (3 if voll else 0) or b.stderr:
            err.append(f'zweites /R: {b.returncode}')
        if f.returncode:
            err.append('fsck.fat: ' + f.stdout.decode('latin-1'))
        t = re.sub('.*\r', '', a.stdout.decode('cp437'))
        if text not in t:
            err.append('Text fehlt: ' + text)
        g, r = Fs(open(p, 'rb').read()), files(p)
        for s in secs:
            if voll:
                continue
            if g.get((s * 512 - g.data) // g.c + 2) != (1 << min(bits, 28)) - 9:
                err.append(f'Sektor {s} nicht gesperrt')
        for n, d in data.items():
            w = dict(weg).get(n, ())
            e = bytearray(d)
            for o, l in w or ():
                e[o:o + l] = bytes(len(e[o:o + l]))
            if w is not None and r[n] != bytes(e):
                err.append(f'{n} anders')
        m = run('mtype', '-i', p, '::D3/Ein langer Name mit Ümlaut.txt').stdout
        if m != lang and 'lang' not in dict(weg):
            err.append('langer Name anders')
        if err:
            bad += 1
            print(f'FAT{bits} {name}:', '; '.join(err))
            print(t, re.sub('.*\r', '', b.stdout.decode('cp437')), a.stderr.decode()[-2000:])

    sec = lambda c, i=0: fs0.off(c) // 512 + i
    ch = lambda n: fs0.chain(fs0.start(fs0.find(n)))
    per = fs0.c // 512
    frei = [c for c in range(2, fs0.nclus + 2) if not fs0.get(c)]
    fall('heil', [], text='Keine neuen defekten')
    fall('frei', [sec(frei[0]), sec(frei[50], per - 1), sec(fs0.nclus + 1)], text='3 defekte')
    c = ch('A.BIN')
    fall('Datei Mitte', [sec(c[4], per - 1)], {'A.BIN': [((4 * per + per - 1) * 512, 512)]}, text='A.BIN')
    fall('Datei Anfang', [sec(c[0])], {'A.BIN': [(0, 512)]}, text='512 Byte waren')
    fall('Datei Ende', [sec(c[-1])], {'A.BIN': [((len(c) - 1) * per * 512, 512)]})
    fall('Datei, zwei hintereinander', [sec(c[1]), sec(c[2])],
         {'A.BIN': [(per * 512, 512), (2 * per * 512, 512)]})
    fall('zwei Dateien, frei', [sec(ch('D1/C.BIN')[0]), sec(ch('D1/D2/E.BIN')[1]), sec(frei[0])],
         {'D1/C.BIN': [(0, 512)], 'D1/D2/E.BIN': [(per * 512, 512)]}, text='davon 1 ohne')
    fall('voll', [sec(c[1])], text='bleiben in Benutzung', voll=1)
    if per > 1:                         # hinterer Teil des Verzeichnisses, leer
        for n in 'D1', 'D1/D2', 'D3':
            fall('Verzeichnis ' + n, [sec(ch(n)[0], per - 1)])
    if bits == 32:
        fall('Stamm hinten', [sec(fs0.rootc)] if len(ch0 := fs0.chain(fs0.rootc)) < 2 else [sec(ch0[-1])],
             dict.fromkeys([*data, 'lang']), text='nicht mehr lesbar')
    # Verzeichnis mit Inhalt: seine Dateien kommen als verlorene Ketten zurueck
    fall('D3 vorn', [sec(ch('D3')[0])], {'D3/F.BIN': None, 'lang': None}, text='noch einmal')
    fall('D1/D2 vorn', [sec(ch('D1/D2')[0])], {'D1/D2/D.BIN': None, 'D1/D2/E.BIN': None}, text='noch einmal')
    fall('D1 vorn', [sec(ch('D1')[0])], dict.fromkeys(['D1/C.BIN', 'D1/D2/D.BIN', 'D1/D2/E.BIN']), text='noch einmal')


if __name__ == '__main__':
    host, art = sys.argv[1:3]
    if art == 'faelle':
        for b in 12, 16, 32:
            faelle(b)
    elif art == 'defekt':
        for b in 12, 16, 32:
            defekt(b)
    else:
        zufall(int(sys.argv[3]), int(sys.argv[4]) if len(sys.argv) > 4 else 1)
    shutil.rmtree(T)
    print(f'TEST CHK {art}: {bad} Fehler, {"FEHLER" if bad else "OK"}')
    sys.exit(bad != 0)
