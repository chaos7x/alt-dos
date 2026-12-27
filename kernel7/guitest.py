#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Anzeigedienst, Fenster und Maus in QEMU: guitest.py BUILD [-maus=ps2|usb|tablett]
[-uefi] [weitere QEMU-Schalter]

Geprueft wird das Bild: das von WINTEST Punkt fuer Punkt (dieselbe Pruefsumme
auf jeder Karte), und nach jedem Durcheinander mit Fenstern, ob ein voellig neu
gezeichnetes Bild genauso aussieht."""
import json, os, random, re, shutil, socket, sys, time, zlib
from qemutty import Maschine, zeichensatz

BILD = 0xa3e4d10a                                # Pruefsumme von WINTEST
build, *opt = sys.argv[1:]
maus = 'ps2'
for x in [x for x in opt if x.startswith('-maus=')]:
    opt.remove(x)
    maus = x[6:]
if maus != 'ps2':
    opt += ['-usb', '-device', 'usb-mouse' if maus == 'usb' else 'usb-tablet']
v = Maschine()
if maus == 'tablett':
    opt += ['-qmp', f'unix:{v.T}/qmp,server,nowait']
hd = v.T + '/hd.img'
shutil.copy(build + '/atdos7-hd.img', hd)
v.start('-hda', hd, *opt)
v.font = zeichensatz()


class Bild:
    def __init__(self, name=None):
        f = name or v.T + '/s.ppm'
        if os.path.exists(f):
            os.remove(f)
        v.s.sendall(f'screendump "{f}"\n'.encode())
        n = None
        for _ in range(100):
            time.sleep(.03)
            m = os.path.exists(f) and os.path.getsize(f)
            if m and m == n:
                break
            n = m
        d = open(f, 'rb').read()
        self.w, self.h = map(int, d.split(b'\n', 2)[1].split())
        self.d = d[-self.w * self.h * 3:]

    def p(self, x, y):
        i = (y * self.w + x) * 3
        return tuple(self.d[i:i + 3])

    def teil(self, x, y, w, h):
        return b''.join(self.d[((y + k) * self.w + x) * 3:((y + k) * self.w + x + w) * 3]
                        for k in range(h))

    def text(self, x, y, n):
        """n Zeichen einer Zeile ab Punkt x, y"""
        out = ''
        for c in range(n):
            z = [[self.p(x + c * 8 + i, y + k) for i in range(8)] for k in range(16)]
            for grund in {q for l in z for q in l}:
                b = bytes(sum((q != grund) << 7 - i for i, q in enumerate(l)) for l in z)
                cur = b[:13] + b'\0\0' + b[15:]
                zz = v.font.get(b) or v.font.get(cur) or '?'
                if zz != '?':
                    break
            out += zz
        return out.replace('\0', ' ').rstrip()

    def fenster(self, titel):
        """Ecke des Inhalts, gesucht ueber den Titel; aktiv oder nicht"""
        i = -1
        while True:
            i = self.d.find(b'\xc0\xc0\xc0' + self.farbe, i + 1)
            if i < 0:
                return None
            if i % 3:
                continue
            y, x = divmod(i // 3, self.w)
            if y < self.h - 24 and self.p(x + 1, y - 1) == (192,) * 3 and \
                    self.text(x + 7, y + 1, len(titel)) == titel:
                return x + 1, y + 20


def finde(b, titel):
    for b.farbe in (b'\0\0\x80', b'\x80\x80\x80'):
        r = b.fenster(titel)
        if r:
            return r


def ok(gut, was):
    if not gut:
        v.fehler(was)
        shutil.copy(v.T + '/s.ppm', f'/tmp/guitest-{os.getpid()}-{v.bad}.ppm')
    return gut


def qmp(m):
    q.sendall(json.dumps(m).encode() + b'\n')
if maus == 'tablett':                   # der Monitor kann nur Schritte
    q = socket.socket(socket.AF_UNIX)
    q.connect(v.T + '/qmp')
    qmp({'execute': 'qmp_capabilities'})


# Maus: x, y ist, wo der Zeiger stehen muss
x = y = 0
W = H = 0
def hin(nx, ny):
    global x, y
    if maus == 'tablett':
        qmp({'execute': 'input-send-event', 'arguments': {'events': [
            {'type': 'abs', 'data': {'axis': a, 'value': (n * 32768 + 16384) // m}}
            for a, n, m in (('x', nx, W), ('y', ny, H))]}})
        time.sleep(.05)
    else:
        while (x, y) != (nx, ny):
            dx, dy = (max(-100, min(100, a)) for a in (nx - x, ny - y))
            v.s.sendall(f'mouse_move {dx} {dy}\n'.encode())
            x, y = x + dx, y + dy
            time.sleep(.03)
    x, y = nx, ny
def taste(n):
    v.s.sendall(f'mouse_button {n}\n'.encode())
    time.sleep(.08)
def ziehe(a, b, c, d):
    hin(a, b)
    taste(1)
    hin((a + c) // 2, (b + d) // 2)
    hin(c, d)
    taste(0)
    time.sleep(.3)


def neu_gleich(was):
    """alles neu zeichnen lassen (andere Sitzung und zurueck): kein Unterschied"""
    hin(W - 5, H - 5)
    a = Bild()
    v.keys('alt-esc')
    time.sleep(.5)
    v.keys('alt-esc')
    time.sleep(.7)
    b = Bild()
    ok(a.d == b.d, was + ': neu gezeichnet sieht es anders aus')


v.cmd('start cmd', '>')
time.sleep(.5)
v.keys('alt-esc')
time.sleep(.3)
v.cmd('display wintest term', r'WINTEST Bild')
time.sleep(1.5)
b = Bild()
W, H = b.w, b.h
x, y = W // 2, H // 2
if maus == 'tablett':
    hin(x, y)
ok(v.uefi or (W, H) == (1024, 768), f'Aufloesung {W} x {H}')
p = finde(b, 'Prüfbild')
t = finde(b, 'CMD')
if ok(p and t, 'Fenster fehlen'):
    hin(W - 5, H - 5)
    v.keys('alt-tab')
    time.sleep(.5)
    b = Bild()
    p = finde(b, 'Prüfbild')
    summe = zlib.crc32(b.teil(*p, 480, 360))
    ok(summe == BILD, f'WINTEST: Bild {summe:#x} statt {BILD:#x}')
    v.keys('k')
    v.wait('WINTEST Bild', 'Taste K')
    time.sleep(.4)
    ok(zlib.crc32(Bild().teil(*p, 480, 360)) == BILD, 'WINTEST: Bild mit DM_COPY')

# verschieben: ueber den Rand hinaus und zurueck
b0 = b
ziehe(p[0] + 100, p[1] - 10, p[0] + 400, p[1] + 200)
p = (p[0] + 300, p[1] + 210)
b = Bild()
ok(finde(b, 'Prüfbild') == p, f'Verschieben: {finde(b, "Prüfbild")} statt {p}')
hin(W - 5, H - 5)
b = Bild()
ok(zlib.crc32(b.teil(*p, 480, 360)) == BILD, 'Bild nach dem Verschieben')
neu_gleich('Verschoben')
ziehe(p[0] + 10, p[1] - 10, W - 60, H - 40)
ok(Bild().p(W - 10, H - 34) == (0, 0, 128), 'ueber den Rand')
ziehe(W - 60, H - 40, p[0] + 10, p[1] - 10)
time.sleep(.5)
hin(W - 5, H - 5)
b = Bild()
ok(zlib.crc32(b.teil(*p, 480, 360)) == BILD, 'Bild nach dem Weg ueber den Rand')

# tippen im Fenster, dabei rollt es; ein Klick holt es nach vorn
t = finde(b, 'CMD')
hin(t[0] + 20, t[1] + 30)
taste(1)
taste(0)
v.cmd('clock', '.')
time.sleep(1.5)
b = Bild()
u = finde(b, 'Uhr')
if ok(u, 'Uhr fehlt'):
    b.farbe = b'\0\0\x80'
    ziehe(u[0] + 50, u[1] - 10, 400, 100)
    u = (u[0] + 400 - u[0] - 50, u[1] + 100 - u[1] + 10)
    ok(finde(Bild(), 'Uhr') == u, 'Uhr verschieben')
    # unten rechts groesser ziehen, dann Doppelklick auf den Titel
    ziehe(u[0] + 202, u[1] + 222, u[0] + 332, u[1] + 382)
    time.sleep(.5)
    b = Bild()
    ok(b.p(u[0] + 325, u[1] + 375) == (192,) * 3 and b.p(u[0] + 335, u[1]) == (0, 0, 0),
       'Uhr vergroessern')
    hin(u[0] + 60, u[1] - 10)
    for i in 1, 0, 1, 0:
        v.s.sendall(f'mouse_button {i}\n'.encode())
        time.sleep(.05)
    time.sleep(1)
    b = Bild()
    ok(finde(b, 'Uhr') == (4, 24) and b.p(20, H - 40) == (192,) * 3, 'Uhr als Vollbild')
    hin(W - 4 - 28, 14)                 # derselbe Knopf stellt es zurueck
    taste(1)
    taste(0)
    time.sleep(1)
    ok(finde(Bild(), 'Uhr') == u, 'Uhr zurueck')
    f = finde(Bild(), 'Uhr') or u
    hin(f[0] + 330 - 9, f[1] - 10)      # Schliessen
    taste(1)
    taste(0)
    v.wait('>', 'Uhr schliessen')
v.cmd('dir c:\\dos', 'frei(.|\n)*>')
v.cmd('ps -e', 'DISPLAY(.|\n)*>')
time.sleep(.5)
b = Bild()
t = finde(b, 'CMD')
ok(t and '\\>' in ''.join(b.text(t[0], t[1] + 16 * k, 20) for k in range(25)),
   'Text im Fenster')
neu_gleich('Text')

# Unsinn von Programmen
v.cmd('start wintest falsch', 'WINTEST FALSCH fertig', sek=40)
time.sleep(1)
v.keys('alt-f4')
time.sleep(.5)
v.cmd('ver', 'Build(.|\n)*>', 'nach WINTEST FALSCH')
neu_gleich('nach WINTEST FALSCH')


# alles schliessen: der Text der Sitzung steht wieder da
def zu(n):
    for i in range(n):
        v.keys('alt-f4')
        time.sleep(.5)
    v.wait('>', 'Ende des Anzeigedienstes')
    time.sleep(.7)
    v.sieht(r'C:\\>[^\n]*\n(.*\n)*.*Alt\+Esc', 'Text nach dem Ende')
zu(2)

# viele Fenster durcheinander, zum Teil ausserhalb und verdeckt
klein = '' if v.uefi else '800x600 '
v.cmd('display ' + klein + 'wintest wintest term wintest clock', 'WINTEST Bild')
time.sleep(2)
b = Bild()
W, H = b.w, b.h
x, y = W // 2, H // 2
ok(v.uefi or W == 800, '800 x 600')
v.keys('alt-f4')                        # die Uhr liefe beim Vergleich weiter
zufall = random.Random(7)
for r in range(3):
    for i in range(12):
        ziehe(zufall.randrange(W), zufall.randrange(H), zufall.randrange(W),
              zufall.randrange(H))
        if i & 1:
            v.keys('alt-tab')
    neu_gleich(f'Durcheinander {r}')

# der Dienst wird von aussen beendet: Text zurueck, und er startet wieder
v.keys('alt-esc')
time.sleep(.5)
v.cmd('kill display', '>')
time.sleep(1)
v.keys('alt-esc')
time.sleep(.7)
# die Karte steht noch im Grafikmodus, der Kernel zeigt den Text darin
ok(re.search(r'>', v.punkte(v.T + '/b')), 'Text nach KILL')
v.cmd('ps -e', r'CMD(.|\n)*>')
v.type('gui')
v.keys('ret')
time.sleep(2.5)
b = Bild()
ok(finde(b, 'Uhr') and finde(b, 'CMD'), 'Start nach KILL')
zu(2)
sys.exit(v.ende('GUI'))
