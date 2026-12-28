# SPDX-License-Identifier: GPL-2.0-or-later
"""Maus und Bild fuer die Pruefungen der Oberflaeche (guitest.py, pmtest.py):
eine Maschine aus qemutty.py, dazu Klicken, Ziehen und Suchen von Text im Bild.
-maus=ps2|usb|tablett waehlt die Maus."""
import atexit, json, os, re, shutil, socket, time
from qemutty import Maschine, zeichensatz

HIER = os.path.dirname(os.path.abspath(__file__))
WEISS, SCHWARZ, BLAU, GRAU, HELL, DUNKEL = (
    bytes(x) for x in ([255] * 3, [0] * 3, [0, 0, 128], [160, 160, 164], [192] * 3,
                       [128] * 3))
# Schrift, Grund: so steht Text auf dem Bildschirm
ARTEN = ((SCHWARZ, WEISS), (WEISS, BLAU), (SCHWARZ, HELL), (SCHWARZ, GRAU),
         (HELL, bytes([58, 110, 165])))
TITEL = ((WEISS, BLAU), (SCHWARZ, WEISS), (HELL, DUNKEL))       # von Fenstern, fett


def schrift():
    """display/uifont.c: Breiten und Zeilen je Zeichen, normal und fett"""
    t = open(HIER + '/display/uifont.c').read()
    a, b = t[t.index('ui_width'):].split('ui_glyph')
    z = [int(x, 0) for x in re.findall(r'\b(?:0x[0-9A-Fa-f]+|\d+)\b', a.split('=', 1)[1])]
    g = [int(x, 0) for x in re.findall(r'\b(?:0x[0-9A-Fa-f]+|\d+)\b', b.split('=', 1)[1])]
    return z[:512], g[:512 * 15]


class Bild:
    def __init__(self, v):
        self.v = v
        f = v.T + '/s.ppm'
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
                zz = self.v.font.get(b) or self.v.font.get(cur) or '?'
                if zz != '?':
                    break
            out += zz
        return out.replace('\0', ' ').rstrip()

    def suche(self, text, fett=0, arten=ARTEN, wo=None):
        """linke obere Ecken von text in der Schrift der Oberflaeche; wo = nur
        dort (x, y) nachsehen"""
        breit, zeilen = self.v.schrift
        cc = [c + fett * 256 for c in text.encode('cp437')]
        n = sum(breit[c] for c in cc)
        z = [0] * 15                    # Zeichen duerfen in das naechste ragen
        at = 0
        for c in cc:
            for k in range(15):
                z[k] |= zeilen[c * 15 + k] << n - at
            at += breit[c]
        z = [format(q >> 16, f'0{n}b') for q in z]
        voll = max(range(3, 11), key=lambda k: len(z[k].strip('0')))
        for fg, bg in arten:
            fg, bg = bytes(self.v.farbe(fg)), bytes(self.v.farbe(bg))
            muster = [b''.join(fg if p == '1' else bg for p in q) for q in z]
            i = -1
            while True:
                if wo:
                    if i >= 0:
                        break
                    i = ((wo[1] + voll) * self.w + wo[0]) * 3
                else:
                    i = self.d.find(muster[voll], i + 1)
                if i < 0:
                    break
                if i % 3:
                    continue
                y, x = divmod(i // 3, self.w)
                y -= voll
                # ohne die Zeilen, in denen der Strich der Tastenkuerzel liegt
                if y >= 0 and y + 15 <= self.h and all(
                        self.teil(x, y + k, len(z[k]), 1) == muster[k]
                        for k in range(2, 12)):
                    yield x, y

    def finde(self, text, fett=None, arten=ARTEN):
        """Mitte von text oder None; fett=None: erst normal, dann fett"""
        for f in (0, 1) if fett is None else (fett,):
            for x, y in self.suche(text, f, arten):
                return x + sum(self.v.schrift[0][c + f * 256]
                               for c in text.encode('cp437')) // 2, y + 8

    def fenster(self, titel, aktiv=None):
        """Ecke des Inhalts, gesucht ueber den Titel; aktiv: nur (nicht) aktive"""
        return next(self.alle_fenster(titel, aktiv), None)

    def alle_fenster(self, titel, aktiv=None):
        for a, art in (True, TITEL[:1]), (False, TITEL[1:]):
            if aktiv not in (None, a):
                continue
            for x, y in self.suche(titel, 1, art):
                if y > 2 and self.p(x - 7, y - 3) == self.v.farbe(HELL):  # Aussehen AT-DOS
                    yield x - 6, y + 18
                    continue
                # NT 3.51: Titel mittig, links ein Strich und das Systemmenue
                grund, k, u = self.p(x - 1, y), x - 1, y
                while k > 18 and self.p(k, y) == grund:
                    k -= 1
                while u < self.h - 1 and self.p(k + 1, u) == grund:
                    u += 1
                if self.p(k, y) == self.p(k + 1, u) == (0, 0, 0) and \
                        self.p(k - 3, y) == self.v.farbe(HELL) and self.p(k - 9, y + 8) != grund:
                    yield k - 18, u + 1


class Oberflaeche(Maschine):
    def __init__(self, build, opt, fuellen=None):
        super().__init__()
        self.maus = 'ps2'
        self.grob = 'cirrus' in opt     # 16 Bit je Punkt
        for x in [x for x in opt if x.startswith('-maus=')]:
            opt.remove(x)
            self.maus = x[6:]
        if self.maus != 'ps2':
            opt += ['-usb', '-device',
                    'usb-mouse' if self.maus == 'usb' else 'usb-tablet']
        if self.maus == 'tablett':
            opt += ['-qmp', f'unix:{self.T}/qmp,server,nowait']
        self.hd = self.T + '/hd.img'
        shutil.copy(build + '/atdos7-hd.img', self.hd)
        if fuellen:                     # Dateien fuer die Pruefung dazu
            fuellen(self.hd)
        self.start('-hda', self.hd, *opt)
        atexit.register(self.q.kill)
        self.font = zeichensatz()
        self.schrift = schrift()
        if self.maus == 'tablett':      # der Monitor kann nur Schritte
            self.qs = socket.socket(socket.AF_UNIX)
            self.qs.connect(self.T + '/qmp')
            self.qmp({'execute': 'qmp_capabilities'})

    def farbe(self, c):
        """was die Karte aus c macht"""
        return (c[0] & 248, c[1] & 252, c[2] & 248) if self.grob else tuple(c)

    def bild(self, grafik=False):
        return Bild(self) if grafik else super().bild()

    def ok(self, gut, was):
        if not gut:
            self.fehler(was)
            shutil.copy(self.T + '/s.ppm', f'/tmp/guitest-{os.getpid()}-{self.bad}.ppm')
        return gut

    def qmp(self, m):
        self.qs.sendall(json.dumps(m).encode() + b'\n')

    def da(self, b=None):
        """nach dem Start der Oberflaeche: Groesse; der Zeiger steht in der Mitte"""
        b = b or Bild(self)
        self.w, self.h = b.w, b.h
        self.x, self.y = b.w // 2, b.h // 2
        if self.maus == 'tablett':
            self.hin(self.x, self.y)
        return b

    def hin(self, nx, ny):
        if self.maus == 'tablett':
            self.qmp({'execute': 'input-send-event', 'arguments': {'events': [
                {'type': 'abs', 'data': {'axis': a, 'value': (n * 32768 + 16384) // m}}
                for a, n, m in (('x', nx, self.w), ('y', ny, self.h))]}})
            time.sleep(.05)
        else:
            while (self.x, self.y) != (nx, ny):
                dx, dy = (max(-100, min(100, a)) for a in (nx - self.x, ny - self.y))
                self.s.sendall(f'mouse_move {dx} {dy}\n'.encode())
                self.x, self.y = self.x + dx, self.y + dy
                time.sleep(.03)
        self.x, self.y = nx, ny

    def taste(self, n, warte=.08):
        self.s.sendall(f'mouse_button {n}\n'.encode())
        time.sleep(warte)

    def rad(self, n):
        """n Rasten, 1 = nach oben"""
        self.s.sendall(f'mouse_move 0 0 {n}\n'.encode())
        time.sleep(.05)

    def klick(self, x, y, mal=1, warte=.3):
        self.hin(x, y)
        for i in (1, 0) * mal:
            self.taste(i, .05)
        time.sleep(warte)

    def beiseite(self):
        """den Zeiger in die Ecke, wo er nichts verdeckt"""
        self.hin(self.w - 5, self.h - 5)

    def ziehe(self, a, b, c, d):
        self.hin(a, b)
        self.taste(1)
        self.hin((a + c) // 2, (b + d) // 2)
        self.hin(c, d)
        self.taste(0)
        self.beiseite()
        time.sleep(.3)
