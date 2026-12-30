#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""HPFS bis zum letzten Sektor voll, auf dem Baurechner mit dem Code des Kernels (ntfshost.c mit
-DHOST_HPFS): Loeschen und Umbenennen haengt andere Eintraege um und braucht dafuer
manchmal Platz. Es darf scheitern, aber kein Name verschwinden.

  hpfsvoll.py hpfshost [laeufe [zahl]]"""
import os, random, subprocess, sys, tempfile
host = sys.argv[1]
laeufe = int(sys.argv[2]) if len(sys.argv) > 2 else 20
zahl = int(sys.argv[3]) if len(sys.argv) > 3 else random.randrange(1 << 20)
hier = os.path.dirname(os.path.abspath(__file__))
FULL = -13
bad = nein = n = 0
with tempfile.TemporaryDirectory() as T:
    img = T + '/v.img'
    for s in range(zahl, zahl + laeufe):
        R = random.Random(s)
        subprocess.run(['python3', hier + '/../tools/mkhpfs.py', '--sectors', '4096', img],
                       check=True, capture_output=True)
        p = subprocess.Popen([host, img, '-x', '0', '1', '400'], stdin=subprocess.PIPE,
                             stdout=subprocess.PIPE, text=True, encoding='utf-8')

        def tu(z):
            p.stdin.write(z + '\n')
            p.stdin.flush()
            return int(p.stdout.readline().split()[1])

        def name():
            return '%04x' % R.randrange(65536) + 'n' * R.choice([4, 30, 90, 230])
        da = set()
        fehler = []
        tu('C C:/!platz')
        k = 4096 * 512                  # erst alles belegen, dann die Namen
        voll = R.randrange(150, 700)
        while k >= 512:                 # laesst voll Sektoren fuer die Fnodes
            if tu(f'W C:/!platz\t0\t{k}\t1') == 0:
                break
            k -= 8192
        tu(f'T C:/!platz\t{max(0, k - voll * 512)}')
        tu('S')
        while True:                     # Namen, bis nichts mehr geht
            x = name()
            if x in da:
                continue
            r = tu('C C:/' + x)
            if r:
                break
            da.add(x)
        for i in range(150):
            x = R.choice(sorted(da)) if da else None
            if x is None:
                break
            w = R.random()
            y = name()
            if w < .4:
                r = tu('D C:/' + x)
                if not r:
                    da.remove(x)
            elif w < .75 and y not in da:
                r = tu(f'R C:/{x}\tC:/{y}')
                if not r:
                    da.remove(x)
                    da.add(y)
            elif y not in da:
                r = tu('C C:/' + y)
                if not r:
                    da.add(y)
            else:
                continue
            n += 1
            nein += r == FULL
            if r not in (0, FULL):
                fehler.append(f'Ergebnis {r}')
        p.communicate()
        o = subprocess.run([host, img], capture_output=True, text=True).stdout.split('\n')
        ist = {z.split(' ', 5)[5] for z in o if z.startswith('F ')} - {'!platz'}
        if ist != da:
            fehler.append(f'{len(da - ist)} Namen fehlen, {len(ist - da)} zu viel')
        c = subprocess.run(['python3', hier + '/../tools/hpfsck.py', img], capture_output=True, text=True)
        if c.returncode:
            fehler.append(c.stdout[-300:])
        if fehler:
            bad += 1
            print('  FEHLER Lauf', s, *fehler[:4])
print(f'TEST HPFS voll: {laeufe} Laeufe, {n} Auftraege, {nein} mangels Platz abgelehnt, {bad} Fehler,',
      'FEHLER' if bad else 'OK')
sys.exit(bad != 0)
