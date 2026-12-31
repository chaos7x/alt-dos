#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# maus.py : Fenster ziehen, waehrend PS/2- (vmmouse) und USB-Maus zugleich
# melden wie in VMware Fusion - jede kennt nur ihre eigenen Tasten -, dazu der
# Rahmen beim Ziehen nach einem Wechsel der Aufloesung (etwa 1 Minute)
import json, os, socket, sys, time
from PIL import Image
from vm import *


def usb(c):
    c = an(c)
    for t in ('DEVICE=USBD.SYS', 'DEVICE=UHCI.SYS', 'DEVICE=USBHID.SYS'):
        assert t in c, t
        c = c.replace('REM ' + t, t, 1)
    return c


ab = os.path.join('/tmp', 'vmmaus%d' % os.getpid())
v = VM('maus', usb, mem=64, args=('-device', 'piix3-usb-uhci', '-device', 'usb-mouse',
                                  '-qmp', 'unix:%s,server,nowait' % ab))
s = socket.socket(socket.AF_UNIX)
s.connect(ab)
os.unlink(ab)
f = s.makefile('r')
f.readline()
W = H = 0


def qmp(x, **a):
    s.sendall((json.dumps({'execute': x, 'arguments': a}) + '\n').encode())
    while True:
        z = json.loads(f.readline())
        if 'event' not in z:
            assert 'error' not in z, z
            return z


def ev(*e):
    qmp('input-send-event', events=list(e))
    time.sleep(.06)


def pos(x, y):
    ev(*[dict(type='abs', data=dict(axis=k, value=int(p * 32768 / m) + 8)) for k, p, m in (('x', x, W), ('y', y, H))])


def taste(d):
    ev(dict(type='btn', data=dict(down=d, button='left')))


def usbweg(x, y):               # Schritte bekommt nur die USB-Maus, ihre Tasten sind los
    ev(*[dict(type='rel', data=dict(axis=k, value=p)) for k, p in (('x', x), ('y', y))])


def bild(n):
    v.bild(n)
    return Image.open('%s/%s.png' % (v.d, n)).convert('RGB')


def titel(im):                  # linker Rand und erste Zeile des obersten blauen Titels
    for y in range(H):
        z = [x for x in range(W) if im.getpixel((x, y)) == (0, 0, 128)]
        if len(z) > 200:
            return z[0], y
    return None


def rahmen(im):                 # Punkte in der Gegenfarbe des Desktops
    d = im.getpixel((2, H - 3))
    g = tuple(255 - c for c in d)
    return sum(1 for y in range(H) for x in range(W) if im.getpixel((x, y)) == g)


def zieh(name, beide):
    a = titel(bild('t'))
    x, y = a[0] + 250, a[1] + 8
    pos(x, y)
    taste(True)
    for i in range(1, 11):
        pos(x + 12 * i, y + 9 * i)
        if beide:
            usbweg(1, 1)
            usbweg(-1, -1)
        if i == 5:
            r = rahmen(bild('r'))
            v.soll(name + ': Rahmen zu sehen', r > 50, r)
    pos(x + 120, y + 90)
    taste(False)
    time.sleep(1.5)
    im = bild(name.replace(' ', '_'))
    b = titel(im)
    v.soll(name + ': Fenster verschoben', b and abs(b[0] - a[0] - 120) < 3 and abs(b[1] - a[1] - 90) < 3, (a, b))
    v.soll(name + ': keine Reste', rahmen(im) == 0, rahmen(im))


qmp('qmp_capabilities')
assert v.wart('OK ATR toolbox-dnd', 60)
v.frage('toolbox-dnd', 'Capabilities_Register')
v.tipp('gui')
time.sleep(14)
for w, h in ((1496, 844), (1024, 768)):
    v.frage('toolbox-dnd', 'Resolution_Set %d %d' % (w, h))
    time.sleep(5)
    W, H = v.bild('b')
    v.soll('%d x %d' % (w, h), (W, H) == (w, h), (W, H))
    zieh('%d eine Maus' % w, 0)
    zieh('%d zwei Maeuse' % w, 1)
v.ende()
