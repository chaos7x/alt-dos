#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""DOS-Box (docs/BOX-7X.md) in QEMU: COMMAND.COM und Programme fuer DOS,
Umleitung, lange Namen, zwei Boxen zugleich.

  boxtest.py bauverzeichnis [-mess] [qemu-Schalter]    -mess: Speicher und Last"""
import atexit, os, re, shutil, subprocess, sys, time
from qemutty import Maschine, anschluss, anzeigen

bau, rest = sys.argv[1], sys.argv[2:]
mess = '-mess' in rest
if mess:
    rest.remove('-mess')
ort = anschluss(rest)
P = r'[A-Z]:\\>$'
env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
v = Maschine()
atexit.register(lambda: v.q.poll() is None and v.q.kill())
C = v.T + '/c.img'
shutil.copy(bau + '/atdos7-hd.img', C)
AB = '-i', C + '@@32256'


def hin(name, daten):
    open(v.T + '/x', 'wb').write(daten)
    subprocess.run(['mcopy', '-o', *AB, v.T + '/x', '::' + name], check=True, env=env)


def her(name):
    r = subprocess.run(['mtype', *AB, '::' + name], capture_output=True, env=env)
    return r.stdout.decode('cp437')


def asm(q):
    subprocess.run(['nasm', '-f', 'bin', '-o', v.T + '/a', '../' + q], check=True)
    return open(v.T + '/a', 'rb').read()


T = 'tests/durchsicht/box/'
for n, q in ('DOSTEST', T + 'dostest.asm'), ('BOXBIOS', T + 'boxbios.asm'), \
        ('DPMITEST', T + 'dpmitest.asm'), \
        ('BOXTEST', 'apps/boxtest.asm'), ('DOSBENCH', 'tools/dosbench.asm'), \
        ('MEMTEST', 'tests/box/memtest.asm'), ('MOUTEST', 'tests/box/moutest.asm'), \
        ('BOXGFX', 'tests/box/boxgfx.asm'), \
        ('BOXINI', 'tests/box/boxini.asm'), ('PORTS', 'tests/box/ports.asm'):
    hin(n + '.COM', asm(q))
hin('GWBASIC.EXE', open('../gwbasic/GWBASIC.EXE', 'rb').read())
hin('RECHNE.BAS', b'10 PRINT "Summe";\r\n20 FOR I=1 TO 1000:S=S+I:NEXT\r\n30 PRINT S;SQR(2)\r\n40 SYSTEM\r\n')
hin('STAPEL.BAT', b'@echo off\r\necho Stapel %1 %2\r\nif exist C:\\AUTOEXEC.CMD echo gefunden\r\n'
    b'for %%i in (1 2 3) do echo Zahl %%i\r\nset BOXVAR=wert\r\necho [%BOXVAR%]\r\n')
hin('UM.BAT', b'@echo off\r\nmd C:\\U\r\nfor %%i in (A B C D E) do echo %%i > C:\\U\\%%i.TXT\r\n'
    b'cd \\U\r\nfor %%i in (*.TXT) do ren %%i *.DAT\r\ndir /b C:\\U\r\ncd \\\r\n')
pif = open('../tests/box/boxini.pif', 'rb').read()
hin('BOXINI.PIF', pif)
hin('EIN.TXT', b'echo gelesen\r\nexit\r\n')
hin('HAENGT.COM', bytes.fromhex('faebfe'))
hin('ENDE7.COM', bytes.fromhex('b8074ccd21'))

a, b = ort(0)
v.start('-drive', f'file={C},{a},format=raw', *b, '-parallel', f'file:{v.T}/lpt',
        '-serial', f'file:{v.T}/com', *rest, bis=r'[A-Z]:\\>')


def fertig(line, want, sek=30):
    v.cmd(line, want, sek=sek)
    v.wait(P, line + ': Ende', sek)


def mon(z):
    v.s.sendall(z.encode() + b'\n')
    time.sleep(.2)


def box():
    v.type('command')
    v.keys('ret')
    v.sieht(r'C:\\>\s*$', 'COMMAND', 20)


fertig('md c:\\o', r'\n')
fertig('command /c ver', 'DOS|FreeCom')
fertig('command /c dir c:\\', r'CONFIG[ .]+SYS')
fertig(r'c:\dos\mdos\mem', r'640K')
fertig('dostest', r'(?s)27h, 65535[^\n]*: ok.*28h[^\n]*: ok.*CHDIR[^\n]*: ok.*zehn Sperren: ok.*'
       r'Suchen: ok.*"\*\.": ok.*67h[^\n]*: ok', 60)
fertig('stapel eins zwei', r'(?s)Stapel eins zwei.*gefunden.*Zahl 1.*Zahl 3.*\[wert\]')
fertig('um', r'(?s)A\.DAT.*B\.DAT.*C\.DAT.*D\.DAT.*E\.DAT')
fertig('ende7', '')
fertig('echo [%errorlevel%]', r'\[7\]')
# Aus- und Eingabe umgeleitet, Rohrleitung in ein Programm der FAPI32
fertig('command /c dir /b c:\\dos\\mdos > c:\\o\\d.txt', '')
fertig('type c:\\o\\d.txt', r'(?i)ATDOSCM\.SYS')
fertig(r'c:\dos\mdos\mem | find "640"', '640K')
fertig('command < c:\\ein.txt', r'(?s)gelesen.*gelesen')
fertig('gwbasic rechne', r'(?s)Summe 500500 +1\.414214')
# lange Namen: die Box sieht den kurzen und umgekehrt
fertig('md "c:\\Langer Ordner"', '')
fertig('copy c:\\stapel.bat "c:\\Langer Ordner\\Mein Stapel.bat"', '1')
fertig('"c:\\Langer Ordner\\Mein Stapel.bat" x y', 'Stapel x y')
fertig('command /c dir /b c:\\langer~1', r'(?i)MEINST~1\.BAT|Mein Stapel')

# XMS, HMA, UMBs, EMS; Anschluesse; was vor dem Start aus BOXINI= bzw. PIF kommt
fertig('memtest', 'alles gut', 60)
# DPMI: 16 und 32 Bit, 256 MB lehnt nur der erste ab
for a, n in ('dpmitest', 6), ('dpmitest 3', 5):
    fertig(a, r'(?s)DPMI|Host')
    z = v.bild()
    z = z[z.rfind('>' + a + '\n'):]
    if z.count(': ok') < n or 'FEHLER' in z:
        v.fehler(a + ': ' + z)
fertig('ports', r'9000 9041 0378 03F8 4227 6042')
fertig('echo gedruckt > c:\\o\\p.txt', '')
fertig('command /c copy c:\\o\\p.txt lpt1', 'p.txt')
for f, w in ('lpt', b'Agedruckt'), ('com', b'B'):
    if w not in open(f'{v.T}/{f}', 'rb').read():
        v.fehler(f'{f}: nichts angekommen')
fertig('boxini', '640C5')
fertig('set BOXINI=RMSIZE=512', '')
fertig('boxini', '512C5')
fertig('set BOXINI=EMS_MEMORY_LIMIT=0', '')
fertig(r'c:\dos\mdos\mem', r'(?s)Hoch +160K(?!.*EMS)')
fertig('set BOXINI=', '')
fertig('boxini.pif', '576C5')

# am Bildschirm
v.type('moutest')
v.keys('ret')
v.sieht(r'0140 0060 0000', 'Maus: Mitte')
mon('mouse_move 40 16')
mon('mouse_button 1')
v.sieht(r'0168 0068 0001', 'Maus: Lage und Taste')
mon('mouse_button 0')
v.sieht(r'0168 0068 0000', 'Maus: losgelassen')
v.keys('esc')
v.wait(P, 'MOUTEST', 10)
box()
v.type('set')
v.keys('ret')
v.sieht(r'COMSPEC=.*COMMAND\.COM', 'SET')
v.type('cd dos')
v.keys('ret')
v.sieht(r'C:\\DOS>\s*$', 'CD')
# ein Programm fuer AT-DOS aus der Box heraus, auch umgeleitet
v.type('attrib c:\\hallo.exe')
v.keys('ret')
v.sieht(r'(?i)A[^\n]*HALLO\.EXE\s+C:\\DOS>\s*$', 'ATTRIB aus der Box')
v.type('attrib hallo.exe >> c:\\o\\a.txt')
v.keys('ret')
v.type('attrib c:\\hallo.exe >> c:\\o\\a.txt')
v.keys('ret')
v.type('less c:\\config.sys')
v.keys('ret')
v.sieht('(?i)config.sys.*Zeile|REM', 'LESS aus der Box')
v.type('q')
v.sieht(r'C:\\DOS>\s*$', 'nach LESS')
v.type('command4')
v.keys('ret')
v.sieht(r'(?s)Microsoft|AT-DOS|Version', 'COMMAND 4.0')
v.type('exit')
v.keys('ret')
time.sleep(1)
v.type('exit')
v.keys('ret')
v.sieht(r'exit\s*\n.*C:\\>\s*\n( .*Strg.*)?\s*$', 'EXIT')
fertig('type c:\\o\\a.txt', r'(?i)A[^\n]*HALLO\.EXE')
v.type('boxtest')
v.keys('ret')
time.sleep(2)
v.sieht(r'BOXTEST - .*\n\s*\n.*', 'BOXTEST')
z = b'' if v.uefi else v.zellen()
if z and z[1] != 0x1F or z and len({z[320 + i * 2 + 1] >> 4 & 7 for i in range(80)}) < 8:
    v.fehler('BOXTEST: Farbbalken fehlt')
b1 = v.bild()
time.sleep(1)
if b1 == v.bild():
    v.fehler('BOXTEST: der Takt steht')
v.keys('esc')
v.wait(P, 'BOXTEST', 10)

def farben():
    f = v.T + '/gfx'
    mon(f'screendump "{f}"')
    time.sleep(.8)
    d = open(f, 'rb').read()
    os.remove(f)
    w, h = map(int, d.split(b'\n', 2)[1].split())
    d = d[-w * h * 3:]
    return len({d[i:i + 3] for i in range(0, len(d), 3)})


# Grafik: je Modus ein Bild, geprueft an der Zahl der Farben
v.type('boxgfx')
v.keys('ret')
for modus, soll in ('13h', 246), ('12h', 16), ('Mode X', 246), ('4', 4), ('0Dh', 16):
    for _ in range(12):
        time.sleep(.5)
        n = farben()
        if n == soll:
            break
    else:
        v.fehler(f'BOXGFX Modus {modus}: {n} statt {soll} Farben')
    v.keys('spc')
v.wait(P, 'BOXGFX', 10)

v.type('haengt')
v.keys('ret')
time.sleep(1)
v.keys('ctrl-alt-end')
v.wait(r'abgebrochen: Strg\+Alt\+Ende', 'Strg+Alt+Ende')
v.wait(P, 'nach dem Abbruch')

if mess:
    def last(sek=10):
        f = f'/proc/{v.q.pid}/stat'
        n = lambda: sum(map(int, open(f).read().rsplit(')', 1)[1].split()[11:13]))
        a = n()
        time.sleep(sek)
        return (n() - a) * 100 / os.sysconf('SC_CLK_TCK') / sek
    time.sleep(2)
    print(f'  Ruhe an CMD: {last():.1f} % der CPU des Wirts')
    v.cmd('mem', r'Frei +')
    v.wait(P, 'mem', 10)
    print(re.findall(r'Frei +.*', anzeigen(v.text()))[-1])
    box()
    print(f'  Ruhe an COMMAND: {last():.1f} %')
    v.type('exit')
    v.keys('ret')
    v.wait(P, 'EXIT', 10)
    v.type('start command')
    v.keys('ret')
    v.sieht(r'C:\\>\s*$', 'START COMMAND', 20)
    v.keys('alt-esc')
    v.cmd('mem', r'Frei +')
    v.wait(P, 'mem', 10)
    print('  eine Box offen:', re.findall(r'Frei +.*', anzeigen(v.text()))[-1])
    v.keys('alt-esc')
    v.type('exit')
    v.keys('ret')
    v.at = len(v.text())
    time.sleep(1)
    v.type('start boxgfx')
    v.keys('ret')
    time.sleep(5)
    for modus in '13h', '12h':
        v.keys('alt-esc')
        time.sleep(1)
        v.cmd('mem', r'Frei +')
        v.wait(P, 'mem', 10)
        print(f'  Box im Modus {modus}:', re.findall(r'Frei +.*', anzeigen(v.text()))[-1])
        v.keys('alt-esc')
        time.sleep(1)
        v.keys('spc')
        time.sleep(1.5)
    v.keys('esc')
    time.sleep(1)
    v.at = len(v.text())
    fertig('dosbench c:\\ 9', r'200 Dateien loeschen.*', 120)
    print('\n'.join(re.findall(r'.* ms', v.text()[-1500:])))

# zwei Boxen in zwei Sitzungen, jede mit eigenem Speicher
v.type('start command')
v.keys('ret')
v.sieht(r'C:\\>\s*$', 'START COMMAND', 20)
v.type('set WO=zwei')
v.keys('ret')
v.keys('alt-esc')
time.sleep(1)
box()
v.type('echo [%WO%]')
v.keys('ret')
v.sieht(r'\[(%WO%)?\]\s', 'zweite Box: eigene Umgebung')
v.type('exit')
v.keys('ret')
time.sleep(1)
v.keys('alt-esc')
v.type('echo [%WO%]')
v.keys('ret')
v.sieht(r'\[zwei\]', 'erste Box lebt weiter')
v.type('exit')
v.keys('ret')
time.sleep(1)
v.at = len(v.text())
v.type('shutdown')
v.keys('ret', 'j')
try:
    v.q.wait(40)
except subprocess.TimeoutExpired:
    v.fehler('SHUTDOWN')
    v.q.kill()
print('DOS-Box:', 'alles gut' if not v.bad else f'{v.bad} Fehler')
shutil.rmtree(v.T)
sys.exit(v.bad != 0)
