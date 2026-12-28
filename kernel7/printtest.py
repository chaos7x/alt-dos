#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Drucken in QEMU: printtest.py BUILD [-maus=...] [-uefi] [weitere QEMU-Schalter]

PRNTEST druckt dieselbe Seite auf jedem Drucker, hoch und quer. Was an LPT1 ankommt, wird
hier wieder zum Bild (PCL selbst, PostScript mit Ghostscript, Nadeldrucker mit
tools/nadelbild.py) und mit dem Soll verglichen. Danach drucken Editor und Schreibprogramm,
der Druck-Manager haelt an und loescht, und der Drucker geht aus."""
import os, re, shutil, subprocess, sys, tempfile, time
import numpy as np
from PIL import Image
from guitty import HIER, TITEL, Bild, Oberflaeche

build, *opt = sys.argv[1:]
aus = os.environ.get('SEITEN')          # Verzeichnis: die Seiten zum Ansehen
T = tempfile.mkdtemp()
LPT = T + '/lpt'

# Name, Sprache, Aufloesung, farbig, quer; 7 Drucker
DRUCKER = [('AT-DOS Laserdrucker', 'pcl', 300, 0, 0), ('AT-DOS Farbdrucker', 'pcl', 150, 1, 1),
           ('AT-DOS PostScript-Drucker', 'ps', 300, 1, 1), ('AT-DOS Epson 24 Nadeln', '', 180, 1, 0),
           ('AT-DOS Epson 9 Nadeln', '--9', 144, 0, 1), ('AT-DOS IBM 24 Nadeln', '--ibm', 180, 0, 1),
           ('AT-DOS IBM 9 Nadeln', '--ibm --9', 144, 0, 0)]


def fuellen(hd):
    t = '[windows]\r\ndevice=AT-DOS Laserdrucker,ATPCL,LPT1:\r\n'
    for n, _, dpi, farbe, quer in DRUCKER:
        t += f'[{n},LPT1]\r\nOrientation={quer + 1}\r\nResolution={dpi}\r\nColor={farbe}\r\n'
    open(T + '/x', 'w').write(t)
    subprocess.run(['mcopy', '-o', '-i', hd + '@@32256', T + '/x', '::DOS/WIN.INI'], check=True)
    open(T + '/x', 'wb').write(b''.join(b'Zeile %d\tmit Tabulator \x84\x94\x81\xe1\r\n' % i for i in range(1, 101)))
    subprocess.run(['mcopy', '-o', '-i', hd + '@@32256', T + '/x', '::TEXT.TXT'], check=True)


# --- Druckdaten -> Seiten, 0,0 = Ecke des bedruckbaren Teils, 100 Punkte je Zoll

def pcl(d):
    seiten, zeilen, zeile, i, dpi, ebenen = [], [], [], 0, 300, 1

    def packbits(b):
        o, k = bytearray(), 0
        while k < len(b):
            n = b[k]
            if n < 128:
                o += b[k + 1:k + n + 2]
                k += n + 2
            else:
                o += b[k + 1:k + 2] * (257 - n if n > 128 else 0)
                k += 2 if n > 128 else 1
        return bytes(o)

    def fertig():
        nonlocal zeilen
        if zeilen:
            b = max(len(e) for z in zeilen for e in z) or 1
            f = [np.unpackbits(np.frombuffer(b''.join(
                (z[k] if k < len(z) else b'').ljust(b, b'\0') for z in zeilen), np.uint8).reshape(-1, b), axis=1)
                for k in range(ebenen)]
            seiten.append((Image.fromarray(255 - 255 * np.stack(f * (3 // ebenen), axis=2).astype(np.uint8)), dpi))
        zeilen = []

    while i < len(d):
        if d[i] == 12:
            fertig()
            i += 1
        elif d[i:i + 2] == b'\x1bE':
            i += 2
        else:
            m = re.match(rb'\x1b([&*][a-z])([-+]?\d*)([A-Za-z@])', d[i:i + 24])
            if not m:
                sys.exit(f'PCL: unbekannt bei Byte {i}: {d[i:i + 12]}')
            i += m.end()
            n = int(m[2] or 0)
            k = (m[1] + m[3]).decode()
            if k == '*tR':
                dpi = n
            elif k == '*rU':
                ebenen = abs(n)
            elif k == '*bY':
                zeilen += [[b'']] * n
            elif k in ('*bV', '*bW'):
                zeile.append(packbits(d[i:i + n]))
                i += n
                if k == '*bW':
                    zeilen.append(zeile)
                    zeile = []
    fertig()
    return seiten


def seiten(d, art, quer):
    e = []
    if art == 'pcl':
        for b, dpi in pcl(d):
            s = Image.new('RGB', ((11 if quer else 8) * 100, (8 if quer else 11) * 100), 'white')
            s.paste(b.resize((b.width * 100 // dpi, b.height * 100 // dpi), Image.BOX))
            e.append(s)
        return e
    f = (aus or T) + '/druck' + art.replace(' ', '')
    open(f, 'wb').write(d)
    for n in os.listdir(T):
        if n.startswith('s-'):
            os.remove(T + '/' + n)
    if art == 'ps' and not shutil.which('gs'):
        print('  (Seiten nicht angesehen: Ghostscript fehlt)')
        return None
    if art == 'ps':
        r = subprocess.run(['gs', '-q', '-dNOPAUSE', '-dBATCH', '-dSAFER', '-sDEVICE=png16m', '-r300',
                            '-sOutputFile=' + T + '/s-%d.png', f], capture_output=True, text=True)
        v.ok(not r.stdout + r.stderr and not r.returncode, 'Ghostscript: ' + r.stdout + r.stderr)
        dpi = 300
    else:
        r = subprocess.run([sys.executable, HIER + '/../tools/nadelbild.py', *art.split(), f, T + '/s'],
                           capture_output=True, text=True)
        v.ok(not r.returncode, r.stdout + r.stderr)
        dpi = 360
    for n in sorted(x for x in os.listdir(T) if x.startswith('s-')):
        b = Image.open(T + '/' + n).convert('RGB')
        rx, ry = 25, 100 / 6            # Rand; der Nadeldrucker sitzt oben an der Reisskante
        if quer:
            b = b.rotate(-90, expand=True)
            if art != 'ps':             # gedreht: Raender des Blatts
                rx, ry = ry, rx
        b = b.resize((b.width * 100 // dpi, b.height * 100 // dpi), Image.BOX)
        e.append(b.crop((round(rx), round(ry), b.width - round(rx), b.height - round(ry))))
    return e


FARBEN = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (0, 255, 255), (255, 0, 255), (255, 255, 0),
          (0, 0, 0), (128, 128, 128)]


def pruefen(name, farbe, s):
    ok = v.ok
    if not ok(len(s) == 2, f'{name}: {len(s)} Seiten'):
        return
    a = np.asarray(s[0]).astype(int)

    def ist(x, y, w, h, soll, was, tol=45):
        m = a[y:y + h, x:x + w].reshape(-1, 3).mean(axis=0)
        if not farbe:
            soll = [sum(p * q for p, q in zip(soll, (.30, .59, .11)))] * 3
        ok(max(abs(p - q) for p, q in zip(m, soll)) <= tol, f'{name}: {was} {m.round()} statt {soll}')

    nadel = 'Nadeln' in name            # ihre Punkte sind groesser als das Raster
    for i, c in enumerate(FARBEN):
        ist(53 + 80 * i, 53, 54, 44, c, f'Farbe {c}', 140 if nadel and (not farbe or c[0] == 128) else 45)
    ist(53, 353, 40, 40, (255,) * 3, 'Bild, weisse Ecke')
    ist(53, 405, 40, 40, (255, 0, 0), 'Bild, rot', 140 if nadel else 45)
    ist(105, 355, 40, 90, (0, 0, 255), 'Bild, blau', 140 if nadel else 45)
    ist(153, 340, 44, 100, (255,) * 3, 'neben dem Bild', 5)
    ist(304, 350, 90, 22, (255,) * 3, 'neben dem Ausschnitt', 5)
    ist(610, 360, 60, 80, (255,) * 3, 'im Rahmen', 5)
    dunkel = a.min(axis=2) < 200
    def kasten(x, y, w, h):
        z, q = np.nonzero(dunkel[y:y + h, x:x + w])
        return tuple(int(n) for n in (x + q.min(), y + z.min(), x + q.max() + 1, y + z.max() + 1)) if len(z) else None
    for was, wo, soll in SOLL:
        k = kasten(*wo)
        ok(k and max(abs(p - q) for p, q in zip(k, soll)) <= 4, f'{name}: {was} bei {k} statt {soll}')
    a = np.asarray(s[1]).astype(int)
    dunkel = a.min(axis=2) < 200
    if ok(dunkel.any(), f'{name}: Seite 2 leer'):
        k = kasten(0, 0, a.shape[1], a.shape[0])
        ok(max(abs(p - q) for p, q in zip(k, (600, 600, 650, 650))) <= 2, f'{name}: Seite 2 {k}')


# dunkle Teile: was, Suchbereich (x, y, w, h), Kasten
SOLL = [('kleiner Text', (40, 125, 400, 40), (50, 131, 258, 151)),
        ('grosser Text', (40, 190, 340, 130), (55, 218, 275, 290)),
        ('Schreibmaschine', (400, 190, 120, 130), (406, 217, 453, 283)),
        ('Linie', (440, 340, 130, 130), (450, 350, 550, 450)),
        ('Rahmen', (590, 340, 110, 130), (599, 349, 681, 451)),
        ('Ausschnitt', (160, 345, 230, 30), (200, 352, 300, 363))]

class Drucker(Oberflaeche):
    def ok(self, gut, was):
        if not gut:
            self.fehler(was)
        return gut


v = Drucker(build, [*opt, '-parallel', 'file:' + LPT], fuellen)
at = 0


def gedruckt(sek=60):
    """was seit dem letzten Mal ankam, sobald nichts mehr wartet"""
    global at
    ende = time.time() + sek
    while time.time() < ende:
        v.type('print')
        v.keys('ret')
        m = v.wait(r'print\n(.*(?:leer|gedruckt|schlange|angehalten))', 'PRINT')
        if not m or 'leer' in m[1]:
            break
        time.sleep(.5)
    else:
        v.fehler('der Druck wird nicht fertig')
    d = open(LPT, 'rb').read()[at:]
    at += len(d)
    return d


for name, art, dpi, farbe, quer in DRUCKER:
    v.cmd('prntest ' + name, '>')
    t = time.time()
    d = gedruckt()
    s = seiten(d, art, quer)
    print(f'  {name}{", quer" if quer else ""}: {len(d)} Byte, {time.time() - t:.1f} s')
    if s is None:
        continue
    if aus:
        for i, b in enumerate(s):
            b.save(f'{aus}/{name.replace(" ", "")}-{i + 1}.png')
    pruefen(name, farbe, s)


def warte(frage, was, sek=10):
    ende = time.time() + sek
    while True:
        b = Bild(v)
        r = frage(b)
        if r or time.time() > ende:
            return r if v.ok(r, was) else None
        time.sleep(.1)


def zeilen(b):
    """Zeilen mit Text darin auf einer Seite"""
    d = (np.asarray(b).min(axis=2) < 200).any(axis=1).astype(int)
    return int((np.diff(d) == 1).sum())


# --- der Editor druckt zwei Auftraege an einen angehaltenen Drucker; der Druck-Manager
# loescht den ersten und gibt den Rest frei
v.cmd('print /h:lpt1', '>')
v.type('display notepad')
v.keys('ret')
v.da(warte(lambda b: b.finde('Editor - Unbenannt', 1, TITEL) and b, 'Editor fehlt', 15))
v.type('ein zwei')
v.keys('ctrl-p')
time.sleep(1)
v.keys('ctrl-o')
warte(lambda b: b.finde('Datei-Editor', 1) or b.finde('Editor'), 'Frage fehlt')
v.type('n')                             # nicht speichern
time.sleep(.5)
v.type('c:\\text.txt')
v.keys('ret')
warte(lambda b: b.finde('Editor - TEXT.TXT', 1, TITEL) or b.finde('Editor - text.txt', 1, TITEL), 'Text fehlt')
v.keys('ctrl-p')
time.sleep(1)
v.keys('alt-f4')
time.sleep(1)
v.type('display printman')
v.keys('ret')
v.da(warte(lambda b: b.finde('Druck-Manager', 1, TITEL) and b, 'Druck-Manager fehlt', 15))
warte(lambda b: b.finde('AT-DOS Laserdrucker an LPT1:  (Standard)  [Angehalten]'), 'nicht angehalten')
p = warte(lambda b: b.finde('Unbenannt'), 'Auftrag fehlt')
if p:
    v.klick(*p)
p = warte(lambda b: b.finde('Löschen'), 'Knopf fehlt')
v.klick(*p)
warte(lambda b: b.finde('Druckauftrag'), 'keine Rueckfrage')
v.keys('ret')
warte(lambda b: not b.finde('Unbenannt'), 'Auftrag noch da')
v.klick(*warte(lambda b: b.finde('Fortsetzen'), 'Knopf fehlt'))
warte(lambda b: b.finde('AT-DOS Laserdrucker an LPT1:  (Standard)  [Bereit]'), 'nicht fertig', 30)
v.keys('alt-f4')
time.sleep(1)
s = seiten(gedruckt(), 'pcl', 0)
if aus:
    for i, b in enumerate(s):
        b.save(f'{aus}/Editor-{i + 1}.png')
n = [zeilen(b) for b in s]
v.ok(sum(n) - 2 * len(n) == 100 and len(n) == 2, f'Editor: Zeilen je Seite {n}')

v.type('shutdown')
v.keys('ret', 'j')
v.aus([v.hd], 'Ausschalten')
r = subprocess.run(['mdir', '-b', '-i', v.hd + '@@32256', '::DOS/SYSTEM/SPOOL'], capture_output=True, text=True)
v.ok('TMP' not in r.stdout, 'Spooldateien uebrig: ' + r.stdout)
sys.exit(v.ende('Drucken'))
