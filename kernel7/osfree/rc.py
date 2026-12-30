#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""rc.py quelle.rc ziel.c -- gcc Schalter ...: Ressourcen der Win16-Programme aus osfree/
fuer die Fenster der FAPI32.

Den Praeprozessor macht gcc; hier steht nur, was die vier Quellen benutzen: Menues,
Tasten, Dialoge, Texte, Bitmaps. Symbole kommen aus tools/mkicons.py (mksym.py), Zeiger
gibt es nicht. Texte bleiben CP1252 (GUI_ANSI)."""
import os
import re
import subprocess
import sys

src, out, sep, *gcc = sys.argv[1:]
if sep != '--':
    sys.exit(__doc__)
here = os.path.dirname(src)
t = subprocess.run([*gcc, '-E', '-x', 'c', '-DRC_INVOKED', src], stdout=subprocess.PIPE, check=True).stdout.decode('latin-1')
keep, on = [], False
for z in t.split('\n'):                 # nur, was in der Quelle selbst steht
    m = re.match(r'# \d+ "(.*?)"', z)
    if m:
        on = m[1] == src
    elif on:
        keep.append(z)
TOK = re.compile(r'"(?:[^"\\]|\\.|"")*"|[{},]|[^\s{},"]+')
tok = TOK.findall('\n'.join(keep))
pos = 0
res = []                                # (Art, Name, [Bytes])


def peek():
    return tok[pos] if pos < len(tok) else ''


def next_():
    global pos
    pos += 1
    return tok[pos - 1]


def comma():
    if peek() == ',':
        next_()


def text():
    s = next_()
    if s[0] != '"':
        sys.exit(f'{src}: Text erwartet, nicht {s}')
    s = re.sub(r'\\(.)', lambda m: {'n': '\n', 't': '\t', 'a': '\b'}.get(m[1], m[1]), s[1:-1])
    return s.encode('latin-1')


WORDS = {'MENUITEM', 'POPUP', 'END', 'BEGIN', 'CAPTION', 'FONT', 'STYLE'} | set('{},')


def number():                           # 310 + 1, 0x80L | (WS_...)
    s = ''
    while peek() and peek() not in WORDS and peek()[0] != '"' and \
            (not s or s.rstrip()[-1:] in '|+-(' or peek()[0] in '|+-)'):
        s += next_() + ' '
    s = re.sub(r'(?<=[0-9A-Fa-f])[UuLl]+\b', '', s)
    if not re.fullmatch(r'[0-9A-Fa-fxX|+\-() ]+', s):
        sys.exit(f'{src}: Zahl erwartet, nicht {s or peek()}')
    v = eval(s)
    comma()
    return v


def begin():
    if next_() not in ('BEGIN', '{'):
        sys.exit(f'{src}: BEGIN fehlt')


def end():
    if peek() in ('END', '}'):
        next_()
        return True
    return False


w = lambda v: [v & 255, v >> 8 & 255]
d = lambda v: w(v) + w(v >> 16)
z = lambda s: [*s, 0]


def menu():
    begin()
    items = []
    while not end():
        k = next_()
        if k == 'POPUP':
            s = text()
            items.append((0x10, z(s), menu()))
        elif peek() == 'SEPARATOR':
            next_()
            items.append((0, w(0) + z(b''), []))
        else:
            s = text()
            comma()
            i, fl = number(), 0
            while peek() in ('CHECKED', 'GRAYED', 'INACTIVE'):
                fl |= {'CHECKED': 8, 'GRAYED': 1, 'INACTIVE': 2}[next_()]
                comma()
            items.append((fl, w(i) + z(s), []))
    r = []
    for n, (fl, a, sub) in enumerate(items):
        r += w(fl | (0x80 if n == len(items) - 1 else 0)) + a + sub
    return r


SHOW = 0x50000000                       # WS_CHILD | WS_VISIBLE
KIND = {'LTEXT': (0x82, 0x20000), 'CTEXT': (0x82, 0x20001), 'RTEXT': (0x82, 0x20002),
        'GROUPBOX': (0x80, 7), 'DEFPUSHBUTTON': (0x80, 0x10001), 'PUSHBUTTON': (0x80, 0x10000),
        'EDITTEXT': (0x81, 0x810080)}
CLASS = {'BUTTON': 0x80, 'EDIT': 0x81, 'STATIC': 0x82, 'LISTBOX': 0x83}


def dialog():
    box = [number() for _ in range(4)]
    style, title, items, n = 0x80880000, b'', [], 0
    while peek() not in ('BEGIN', '{'):
        k = next_()
        if k == 'STYLE':
            style = number()
        elif k == 'CAPTION':
            title = text()
        elif k == 'FONT':               # die der Dialoge
            number(), text()
    begin()
    while not end():
        k = next_()
        n += 1
        s = b'' if k == 'EDITTEXT' else text()
        comma()
        i = number()
        if k == 'CONTROL':
            c = CLASS[text().decode().upper()]
            comma()
            st = number()
        else:
            c, st = KIND[k]
        at = [number() for _ in range(4)]
        if peek()[:1].isdigit() or peek()[:1] == '(':
            st |= number()
        for v in (*at, i):
            items += w(v)
        items += d(st | SHOW) + [c] + z(s) + [0]
    return d(style | 0x10000000) + [n] + sum((w(v) for v in box), []) + [0, 0] + z(title) + items


VK = 'VIRTKEY SHIFT CONTROL ALT NOINVERT'.split()
while pos < len(tok):
    name = next_()
    if name == 'STRINGTABLE':
        begin()
        while not end():
            i = number()
            res.append(('W_STR', str(i), z(text())))
        continue
    name, art = name.upper(), next_()
    if art == 'ICON' or art == 'CURSOR':
        next_()
    elif art == 'BITMAP':
        f = next_().strip('"')
        res.append(('W_BMP', name, list(open(os.path.join(here, f), 'rb').read())))
    elif art == 'MENU':
        res.append(('W_MENU', name, w(0) + w(0) + menu()))
    elif art == 'DIALOG':
        res.append(('W_DLG', name, dialog()))
    elif art == 'ACCELERATORS':
        begin()
        keys = []
        while not end():
            k = text()[0] if peek()[0] == '"' else number()
            comma()
            i, fl = number(), 0
            while peek() in VK:
                fl |= (1, 4, 8, 16, 0)[VK.index(next_())]
                comma()
            keys.append([fl, 0] + w(k) + w(i))
        keys[-1][0] |= 0x80
        res.append(('W_ACC', name, sum(keys, [])))
    else:
        sys.exit(f'{src}: {name} {art} kenne ich nicht')

with open(out, 'w') as f:
    f.write(f'/* erzeugt von rc.py aus {os.path.basename(src)} */\n#include "win.h"\n')
    for n, (_, _, b) in enumerate(res):
        f.write(f'static const uint8_t r{n}[{len(b)}] __attribute__((aligned(4))) = {{\n')
        for i in range(0, len(b), 24):
            f.write(','.join(map(str, b[i:i + 24])) + ',\n')
        f.write('};\n')
    f.write('const struct w_res w_res[] = {\n')
    for n, (art, name, _) in enumerate(res):
        num = name.isdigit()
        f.write(f'    {{ {art}, {name if num else 0}, {0 if num else chr(34) + name + chr(34)}, r{n} }},\n')
    f.write('    { 0, 0, 0, 0 }\n};\n')
