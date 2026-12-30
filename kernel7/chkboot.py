#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""AUTOCHK und CHKDSK im laufenden System (QEMU), je Fall eine Maschine.
Beschaedigt C: und eine zweite Platte und prueft danach mit fsck.fat.

  chkboot.py bauverzeichnis [qemu-Schalter]"""
import os, shutil, struct, subprocess, sys, tempfile, threading, time
from chktest import Fs
from qemutty import Maschine, anschluss

rest = sys.argv[2:]
NUR = [int(x) for x in os.environ.get('FALL', '').split()]    # einzelne Faelle
ort = anschluss(rest)
P = r'[A-Z]:\\>$'
T = tempfile.mkdtemp()
env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
bad = []
TREFFER = r'Verlorene Ketten in Dateien umwandeln \(J/N\)\? J\n1 Datei\(en\) FILEnnnn'


def part(img):
    d = open(img, 'rb').read()
    a, n = struct.unpack_from('<II', d, 0x1C6)
    return d, a * 512, n * 512


def schaden(img, *was):
    d, a, n = part(img)
    f = Fs(d[a:a + n])
    for w in was:
        w(f)
    open(img, 'wb').write(d[:a] + bytes(f.b) + d[a + n:])


def unsauber(f):
    b = 15 if f.bits == 16 else 27
    f.put(1, f.get(1) & ~(1 << b))


def verloren(f):
    f.b[f.find('GROSS.BIN')] = 0xE5


def zweite(img, bits):
    """leere Platte mit einer Partition und einer Datei"""
    n = {12: 8000, 16: 80000, 32: 140000}[bits]
    with open(img, 'wb') as f:
        f.truncate((n + 63) * 512)
    q = f'{T}/p{threading.get_ident()}'
    with open(q, 'wb') as f:
        f.truncate(n * 512)
    subprocess.run(['mkfs.fat', '-F', str(bits), '-s', {12: '4', 16: '4', 32: '1'}[bits],
                    '-h', '63', q], check=True, stdout=subprocess.DEVNULL)
    p = open(q, 'rb').read()
    m = bytearray(63 * 512)
    struct.pack_into('<B3sB3sII', m, 0x1BE, 0, b'\0\2\0', {12: 1, 16: 6, 32: 11}[bits],
                     b'\0\0\0', 63, n)
    m[510:512] = b'\x55\xAA'
    open(img, 'wb').write(m + p)
    datei(img)


def datei(img, name='GROSS.BIN'):
    x = T + '/x' + os.path.basename(img) + str(threading.get_ident())
    open(x, 'wb').write(bytes(range(256)) * 400)
    subprocess.run(['mcopy', '-o', '-i', img + '@@32256', x, '::' + name],
                   check=True, env=env)


def fsck(v, img):
    d, a, n = part(img)
    p = v.T + '/p'
    open(p, 'wb').write(d[a:a + n])
    r = subprocess.run(['fsck.fat', '-n', p], capture_output=True)
    if r.returncode:
        v.fehler(r.stdout.decode('latin-1')[:800])
    f = Fs(d[a:a + n])
    if f.bits > 12 and not f.get(1) >> (15 if f.bits == 16 else 27) & 1:
        v.fehler('nicht als sauber gekennzeichnet')
    return f


def maschine(bits=0, c=(), d=(), weg=(), dateien={}):
    v = Maschine()
    v.p = [v.T + '/c.img']
    shutil.copy(sys.argv[1] + '/atdos7-hd.img', v.p[0])
    datei(v.p[0])
    for n, t in dateien.items():
        open(v.T + '/f', 'wb').write(t)
        subprocess.run(['mcopy', '-o', '-i', v.p[0] + '@@32256', v.T + '/f', '::' + n],
                       check=True, env=env)
    for n in weg:
        subprocess.run(['mdel', '-i', v.p[0] + '@@32256', '::' + n], check=True, env=env)
    schaden(v.p[0], *c)
    if bits:
        v.p.append(v.T + '/d.img')
        zweite(v.p[1], bits)
        schaden(v.p[1], *d)
    return v


def an(v, *folge, bis='AT-DOS'):
    k = []
    for i, p in enumerate(v.p):
        a, b = ort(i)
        k += ['-drive', f'file={p},{a},format=raw', *b]
    v.at = 0
    for f in 'mon', 'log':              # vom vorigen Start
        if os.path.exists(f'{v.T}/{f}'):
            os.remove(f'{v.T}/{f}')
    v.start(*k, *rest, bis=bis)
    for f in folge:
        if isinstance(f, tuple):
            v.cmd(*f)
        elif isinstance(f, list):
            v.keys(*f)
        else:
            v.wait(f, 'Meldung', 40)


def aus(v, sauber=True):
    """ordentlich beenden"""
    v.type('shutdown')
    v.keys('ret', 'j')
    try:
        v.q.wait(30)
    except subprocess.TimeoutExpired:
        v.fehler('endet nicht')
        v.q.kill()
        v.q.wait()
    return [fsck(v, p) for p in v.p] if sauber else None


def absturz():
    """C: nicht abgemeldet, verlorene Kette: AUTOCHK repariert von selbst"""
    v = maschine(c=(unsauber, verloren))
    an(v, r'Laufwerk C: wurde nicht ordnungsgemäß abgemeldet', r'Prüfung beim Start: Laufwerk C:',
       TREFFER, P, ('dir c:\\*.chk', r'102\.400 FILE0000\.CHK(.*\n)*' + P),
       ('chkdsk', r'Keine Fehler gefunden(.*\n)*' + P))
    aus(v)
    an(v, P)                            # und danach ist Ruhe
    if 'Prüfung' in v.text():
        v.fehler('prüft noch einmal')
    aus(v)
    return v


def vormerken():
    """C: ist offen: CHKDSK /F traegt es ein, der naechste Start prueft"""
    v = maschine(c=(verloren,))
    an(v, P, ('chkdsk c:', r'Parameter F wurde nicht(.*\n)+1?\d+ verlorene(.*\n)*' + P),
       ('if errorlevel 3 echo drei', r'\ndrei\n(.*\n)*' + P), ('chkdsk c: /f', r'\(J/N\)\? '), ['j'],
       r'beim nächsten Neustart geprüft\.\n(.*\n)*' + P)
    aus(v, False)
    an(v, r'Prüfung beim Start: Laufwerk C:', TREFFER, P,
       ('dir c:\\autochk.lst', r'nicht gefunden(.*\n)*' + P))
    aus(v)
    return v


def andere(bits):
    """D: von Hand, mitten im Betrieb; danach geht es dort weiter"""
    def f():
        v = maschine(bits, d=(verloren,))
        an(v, P, ('dir d:', r'0 Datei|nicht gefunden|Datei\(en\)(.*\n)*' + P),
           ('chkdsk d: /f', r'\(J/N\)\? '), ['j'], r'J\n1 Datei\(en\) FILEnnnn(.*\n)*' + P,
           ('if errorlevel 1 echo eins', r'\neins\n(.*\n)*' + P),
           ('copy c:\\gross.bin d:\\neu.bin', r'1 Datei(.*\n)*' + P),
           ('fc /b c:\\gross.bin d:\\file0000.chk', r'[Kk]eine Unterschiede(.*\n)*' + P),
           ('chkdsk d: /f', r'Keine Fehler(.*\n)*' + P),
           ('chkdsk d: /v', r'D:\\NEU\.BIN\n(.*\n)*' + P),
           ('chkdsk x:', r'Ungültiges Laufwerk(.*\n)*' + P))
        aus(v)
        return v
    return f


def defekt(sektor, folge):
    """D: (FAT16) mit einem Sektor, der sich nicht lesen laesst"""
    def f():
        v = maschine(16, d=(verloren,))
        a, b = ort(1)
        v.start('-drive', f'file={v.p[0]},{ort(0)[0]},format=raw', *ort(0)[1],
                '-drive', f'{a},driver=raw,file.driver=blkdebug,file.image.driver=file,'
                f'file.image.filename={v.p[1]},file.inject-error.0.event=read_aio,'
                f'file.inject-error.0.sector={63 + sektor}', *b, *rest, bis='AT-DOS')
        v.wait(P, 'Start', 40)
        v.cmd('chkdsk d:', folge + r'(.*\n)*' + P)
        aus(v, False)
        return v
    return f


def lauf_defekt(v, wer, sektoren):
    """wie an(), aber Platte wer hat Sektoren, die sich nicht lesen lassen"""
    k = []
    for i, p in enumerate(v.p):
        a, b = ort(i)
        k += ['-drive', f'{a},driver=raw,file.driver=blkdebug,file.image.driver=file,file.image.filename={p}'
              + ''.join(f',file.inject-error.{j}.event=read_aio,file.inject-error.{j}.sector={63 + x}'
                        for j, x in enumerate(sektoren)) if i == wer else f'file={p},{a},format=raw', *b]
    v.at = 0
    for f in 'mon', 'log':
        if os.path.exists(f'{v.T}/{f}'):
            os.remove(f'{v.T}/{f}')
    v.start(*k, *rest, bis='AT-DOS')


def stellen(img):
    """je ein Sektor vorn und in der Mitte von GROSS.BIN und ein freier"""
    d, a, n = part(img)
    f = Fs(d[a:a + n])
    c = f.chain(f.start(f.find('GROSS.BIN')))
    frei = [x for x in range(2, f.nclus + 2) if not f.get(x)][-1]
    return [f.off(c[0]) // 512, f.off(c[len(c) // 2]) // 512 + 1, f.off(frei) // 512]


def gerettet(v, img, weg):
    f = fsck(v, img)
    if any(f.get((s * 512 - f.data) // f.c + 2) != (1 << min(f.bits, 28)) - 9 for s in weg):
        v.fehler('defekter Sektor nicht gesperrt')
    b = b''.join(f.b[f.off(c):f.off(c) + f.c] for c in f.chain(f.start(f.find('GROSS.BIN'))))[:102400]
    x = bytes(range(256)) * 400
    if sum(b[i:i + 512] != x[i:i + 512] for i in range(0, 102400, 512)) != 2:
        v.fehler('GROSS.BIN: nicht genau zwei Sektoren verloren')


def suche(bits):
    """CHKDSK D: /R; der zweite Lauf findet nichts mehr"""
    def f():
        v = maschine(bits)
        s = stellen(v.p[1])
        lauf_defekt(v, 1, s)
        v.wait(P, 'Start', 40)
        v.cmd('chkdsk d: /r', r'GROSS\.BIN\n +1\.024 Byte waren nicht mehr(.*\n)*3 defekte .* davon 1 ohne(.*\n)*' + P)
        v.cmd('chkdsk d: /r', r'Keine neuen defekten(.*\n)*' + P)
        v.cmd('copy d:\\gross.bin nul', r'1 Datei(.*\n)*' + P)
        aus(v)
        gerettet(v, v.p[1], s)
        return v
    return f


def suche_start():
    """CHKDSK C: /R macht AUTOCHK beim naechsten Start"""
    v = maschine()
    s = stellen(v.p[0])
    lauf_defekt(v, 0, s)
    v.wait(P, 'Start', 40)
    v.cmd('chkdsk c: /r', r'\(J/N\)\? ')
    v.keys('j')
    v.wait(r'beim nächsten Neustart geprüft\.\n(.*\n)*' + P, 'Vormerken')
    aus(v, False)
    lauf_defekt(v, 0, s)
    v.wait(r'Start: Laufwerk C:(.*\n)*.*GROSS\.BIN\n +1\.024 Byte waren nicht(.*\n)*3 defekte(.*\n)*' + P, 'AUTOCHK /R', 60)
    v.cmd('dir c:\\autochk.lst', r'nicht gefunden(.*\n)*' + P)
    aus(v)
    gerettet(v, v.p[0], s)
    return v


def gesperrt():
    """waehrend CHKDSK D: /F fragt, bekommt niemand sonst etwas von D:"""
    v = maschine(16, d=(verloren,))
    an(v, P)
    v.type('start chkdsk d: /f')
    v.keys('ret')
    v.wait(r'\(J/N\)\? ', 'CHKDSK in der zweiten Sitzung')
    v.keys('alt-esc')
    time.sleep(1)
    v.cmd('dir d:', r'dir d:\n(.*\n)*' + P)
    if 'Datenträger in Laufwerk D' in v.text():
        v.fehler('D: trotz Sperre lesbar')
    v.keys('alt-esc')
    time.sleep(1)
    v.cmd('j', r'1 Datei\(en\) FILEnnnn')
    time.sleep(3)         # erst dann ist die zweite Sitzung zu Ende
    v.cmd('dir d:', r'GROSS|FILE0000\.CHK(.*\n)*' + P)
    aus(v)
    return v


def aus_config():
    """AUTOCHECK=C in der CONFIG.SYS: D: bleibt ungeprueft; F5: nichts"""
    v = maschine(16, c=(unsauber,), d=(unsauber,),
                 dateien={'CONFIG.SYS': b'AUTOCHECK=C\r\n'})
    an(v, r'F5: Notstart', ['f5'], r'im Notstart unterbleibt', P)
    aus(v, False)
    an(v, r'Prüfung beim Start: Laufwerk C:', r'Keine Fehler', P)
    if 'Laufwerk D:' in v.text():
        v.fehler('D: geprüft')
    aus(v, False)
    fsck(v, v.p[0])
    return v


def ohne():
    """AUTOCHK.EXE fehlt: Meldung, sonst alles wie immer"""
    v = maschine(c=(unsauber,), weg=['DOS/SYSTEM/AUTOCHK.EXE'])
    an(v, r'AUTOCHK\.EXE startet nicht', P)
    aus(v, False)
    return v


def fremde():
    """D: HPFS, E: ext2, F: ext3, G: FAT16, alle nicht sauber und beschaedigt: ein Lauf
    von AUTOCHK repariert sie nacheinander, danach nehmen sie wieder Dateien an"""
    v = maschine()
    d = v.T + '/d.img'
    lage, at, m = [], 63, bytearray(512)
    for i, (art, typ) in enumerate((('hpfs', 7), ('ext2', 0x83), ('ext3', 0x83), ('fat', 6))):
        n, p, baum = 40000, f'{v.T}/{art}', f'{v.T}/baum'
        os.makedirs(baum, exist_ok=True)
        open(baum + '/alt.bin', 'wb').write(bytes(range(256)) * 400)
        r = [sys.executable, '../tools/mkhpfs.py', p, '--sectors', str(n), '--add', baum] if art == 'hpfs' else \
            ['mkfs.fat', '-F16', '-s4', '-h', str(at), '-C', p, str(n // 2)] if art == 'fat' else \
            ['mke2fs', '-q', '-t', art, '-b', '1024', '-d', baum, p, f'{n // 2}k']
        subprocess.run(r, check=True, capture_output=True, cwd=os.path.dirname(os.path.abspath(__file__)))
        b = bytearray(open(p, 'rb').read().ljust(n * 512, b'\0'))
        if art == 'hpfs':
            b[17 * 512 + 8] |= 1
            b[0x18 * 512 + 1800] = 0            # 8 freie Sektoren gelten als belegt
        elif art == 'fat':
            f = Fs(b)
            unsauber(f)
            b = f.b
        else:                                   # ext3: "Fehler gefunden", sonst reicht das Journal
            b[1024 + 58] = 0 if art == 'ext2' else 2
            b[1024 + 12] ^= 0x40                # Zaehler der freien Bloecke
        struct.pack_into('<B3sB3sII', m, 446 + 16 * i, 0, b'\xfe\xff\xff', typ, b'\xfe\xff\xff', at, n)
        lage.append((art, at, n, bytes(b)))
        at += n
    m[510:] = b'\x55\xaa'
    with open(d, 'wb') as f:
        f.write(m)
        for _, a, n, b in lage:
            f.seek(a * 512)
            f.write(b)
        f.truncate(at * 512 + (1 << 20))
    v.p.append(d)
    an(v, r'Start: Laufwerk D:\n(.*\n)*?8 Sektoren sind belegt', r'Start: Laufwerk E:\n(.*\n)*?.*Freie Blöcke im',
       r'Start: Laufwerk F:\n(.*\n)*?.*Freie Blöcke im', r'Start: Laufwerk G:\n(.*\n)*?.*verfügbar', P)
    for l in 'def':
        v.cmd(f'copy c:\\gross.bin {l}:\\neu.bin', r'1 Datei(.*\n)*' + P)
        v.cmd(f'chkdsk {l}: /f', r'Keine Fehler(.*\n)*' + P)
        v.cmd(f'fc /b {l}:\\alt.bin {l}:\\neu.bin', r'[Kk]eine Unterschiede(.*\n)*' + P)
    v.cmd('chkdsk e: /r', r'nur für FAT(.*\n)*' + P)
    aus(v, False)
    b = open(d, 'rb').read()
    for art, a, n, _ in lage[:3]:
        p = f'{v.T}/{art}'
        open(p, 'wb').write(b[a * 512:(a + n) * 512])
        r = subprocess.run([sys.executable, '../tools/hpfsck.py', p] if art == 'hpfs' else ['e2fsck', '-fn', p],
                           capture_output=True, text=True, cwd=os.path.dirname(os.path.abspath(__file__)))
        if r.returncode or 'nicht sauber' in r.stdout:
            v.fehler(f'{art}: {r.stdout[-900:]}{r.stderr[-300:]}')
    an(v, P)
    if 'Prüfung' in v.text():
        v.fehler('prüft noch einmal')
    aus(v, False)
    return v


def lauf(f):
    v = f()
    bad.append(v.bad)
    shutil.rmtree(v.T)


ALLE = [absturz, vormerken, andere(12), andere(16), andere(32), aus_config, ohne, gesperrt,
        defekt(10, r'Kopien der FAT sind verschieden.*\n(.*\n)*.*FAT waren nur in der Kopie'),
        # Stamm: 4 reservierte Sektoren sind es bei mkfs.fat -s 4
        defekt(4 + 2 * 80 + 3, r'nicht ganz lesbar.*\n(.*\n)*.*bleiben, wie sie sind'), fremde,
        suche(12), suche(16), suche(32), suche_start]
FAELLE = [f for i, f in enumerate(ALLE) if not NUR or i in NUR]
alle = [threading.Thread(target=lauf, args=(f,)) for f in FAELLE]
for i in range(0, len(alle), 4):
    [t.start() for t in alle[i:i + 4]]
    [t.join() for t in alle[i:i + 4]]
shutil.rmtree(T)
n = sum(bad) + len(FAELLE) - len(bad)
print(f'TEST CHKBOOT: {n} Fehler, {"FEHLER" if n else "OK"}')
sys.exit(n != 0)
