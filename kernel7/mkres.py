#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""mkres.py quelle.rc kopf.h ziel.c - Texte, Menues, Dialoge und Bilder fuer die
Fenster der FAPI32 (kernel7/gui/). Nummern bleiben Namen aus kopf.h, Texte
werden CP437, Menues und Dialoge die Vorlagen von Win16 (GuiLoadMenu,
GuiDialogBox), Symbole struct symbol. Format der Quelle: winfile/wfres.rc."""
import os
import re
import struct
import sys

src, head, out = sys.argv[1:]
here = os.path.dirname(src)
TOK = re.compile(r'"((?:[^"\\]|\\.)*)"|(\S+)')
VGA = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128), (128, 0, 128), (0, 128, 128),
       (128, 128, 128), (192, 192, 192), (255, 0, 0), (0, 255, 0), (255, 255, 0), (0, 0, 255),
       (255, 0, 255), (0, 255, 255), (255, 255, 255)]


def text(s):
    s = re.sub(r'\\(.)', lambda m: {'n': '\n', 't': '\t'}.get(m[1], m[1]), s)
    return s.encode('cp437')


def lit(b):                             # C-Zeichenkette; Oktal, damit nichts anklebt
    return '"' + ''.join(chr(c) if 32 <= c < 127 and c not in b'"\\?' else '\\%03o' % c for c in b) + '"'


class Bytes(list):
    def b(self, *v):
        self.extend(str(x) for x in v)

    def w(self, *v):
        for x in v:
            self.extend((f'(BYTE)({x})', f'(BYTE)(({x}) >> 8)') if isinstance(x, str) else
                        (str(x & 255), str(x >> 8 & 255)))

    def d(self, x):
        self.extend(f'(BYTE)((DWORD)({x}) >> {n})' for n in (0, 8, 16, 24))

    def z(self, t):
        self.b(*text(t), 0)


def dib(name):
    b = open(os.path.join(here, name), 'rb').read()
    if b[:2] != b'BM':
        sys.exit(f'{name}: keine Bitmap')
    return Bytes(map(str, b))


def icon(name):                         # 32 x 32, 16 Farben
    b = open(os.path.join(here, name), 'rb').read()
    for i in range(struct.unpack_from('<H', b, 4)[0]):
        w, h, _, _, _, _, _, at = struct.unpack_from('<BBBBHHII', b, 6 + 16 * i)
        if (w, h) == (32, 32) and struct.unpack_from('<H', b, at + 14)[0] == 4:
            break
    else:
        sys.exit(f'{name}: kein Symbol 32 x 32 mit 16 Farben')
    pal = [b[at + 40 + 4 * i:][:3] for i in range(16)]
    near = [min(range(16), key=lambda k: sum((a - c) ** 2 for a, c in zip(p[::-1], VGA[k]))) for p in pal]
    px, mask = b[at + 104:at + 616], b[at + 616:at + 744]
    o = Bytes()
    for y in range(31, -1, -1):         # Datei von unten nach oben
        o.b(*mask[4 * y:4 * y + 4])
    for y in range(31, -1, -1):
        for c in px[16 * y:16 * y + 16]:
            o.b(near[c >> 4] << 4 | near[c & 15])
    return o


KIND = {                                # Klasse, Stil
    'TEXT': (0x82, 'SS_LEFTNOWORDWRAP'), 'ASK': (0x82, 'SS_ICON'),
    'EDIT': (0x81, 'ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP'),
    'READ': (0x81, 'ES_AUTOHSCROLL | ES_READONLY'),
    'CHECK': (0x80, 'BS_AUTOCHECKBOX | WS_TABSTOP'), 'GROUP': (0x80, 'BS_GROUPBOX'),
    'OK': (0x80, 'BS_DEFPUSHBUTTON | WS_TABSTOP'), 'BUTTON': (0x80, 'BS_PUSHBUTTON | WS_TABSTOP'),
    'LIST': (0x83, 'LBS_NOTIFY | WS_BORDER | WS_VSCROLL | WS_TABSTOP'),
    'COMBO': (0x85, 'CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP'),
}
res, strs, acc = [], [], []             # (Art, ID, Bytes), (ID, Text), Zeilen
menu, popup, dialog = None, None, None


def end_menu():
    """POPUP und letzter Eintrag eines Menues tragen MF_END"""
    o = Bytes()
    o.w(0, 0)
    for i, (t, items) in enumerate(menu[1]):
        o.w(0x10 | (0x80 if i == len(menu[1]) - 1 else 0))
        o.z(t)
        for k, (fl, id_, s) in enumerate(items):
            o.w(fl | (0x80 if k == len(items) - 1 else 0), id_)
            o.z(s)
    res.append(('WFR_MENU', menu[0], o))


def end_dialog():
    id_, w, h, title, items = dialog
    o = Bytes()
    o.d('WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE')
    o.b(len(items))
    o.w(20, 20, w, h)
    o.b(0, 0)
    o.z(title)
    for kind, t, i, x, y, cx, cy, more in items:
        o.w(x, y, cx, cy, i)
        c, style = KIND[kind]
        o.d(' | '.join(['WS_CHILD | WS_VISIBLE', style] + ([] if t or kind != 'TEXT' else ['SS_NOPREFIX']) + more))
        o.b(c)
        if kind == 'ASK':
            o.b(255)
            o.w(int(t))
        else:
            o.z(t)
        o.b(0)
    res.append(('WFR_DIALOG', id_, o))


for no, line in enumerate(open(src, encoding='utf-8'), 1):
    line = line.strip()
    if not line or line[0] == '#':
        continue
    t = [m[1] if m[1] is not None else m[2] for m in TOK.finditer(line)]
    k = t[0]
    try:
        if menu and k not in ('POPUP', 'ITEM', '-'):
            end_menu()
            menu = None
        if dialog and k not in KIND:
            end_dialog()
            dialog = None
        if k == 'STR':
            strs.append((t[1], text(t[2])))
        elif k == 'BITMAP':
            res.append(('WFR_BITMAP', t[1], dib(t[2])))
        elif k == 'ICON':
            res.append(('WFR_ICON', t[1], icon(t[2])))
        elif k == 'MENU':
            menu = (t[1], [])
        elif k == 'POPUP':
            menu[1].append((t[1], []))
        elif k == 'ITEM':
            menu[1][-1][1].append((8 if 'CHECKED' in t[3:] else 0, t[1], t[2]))
        elif k == '-':
            menu[1][-1][1].append((0, 0, ''))
        elif k == 'ACCEL':
            acc.append((' | '.join({'V': 'GA_VIRTKEY'}.get(x, 'GA_' + x) for x in t[3:]) or '0', t[1], t[2]))
        elif k == 'DIALOG':
            dialog = (t[1], int(t[2]), int(t[3]), t[4], [])
        else:
            dialog[4].append((k, t[1], t[2], *map(int, t[3:7]), t[7:]))
    except Exception as e:
        sys.exit(f'{src}:{no}: {line}: {e!r}')
if menu:
    end_menu()
if dialog:
    end_dialog()

with open(out, 'w', encoding='ascii') as f:
    f.write(f'/* erzeugt von mkres.py aus {os.path.basename(src)} */\n#include "{head}"\n')
    for n, (art, id_, o) in enumerate(res):
        f.write(f'static const BYTE r{n}[{len(o)}] __attribute__((aligned(4))) = {{\n')
        for i in range(0, len(o), 16):
            f.write(','.join(o[i:i + 16]) + ',\n')
        f.write('};\n')
    f.write('const struct wf_res wf_restab[] = {\n')
    for n, (art, id_, o) in enumerate(res):
        f.write(f'    {{ {art}, {id_}, sizeof r{n}, r{n} }},\n')
    f.write('    { 0, 0, 0, 0 }\n};\nconst struct wf_str wf_strtab[] = {\n')
    for id_, s in strs:
        f.write(f'    {{ {id_}, {lit(s)} }},\n')
    f.write('    { 0, 0 }\n};\nconst struct gui_accel wf_accel[] = {\n')
    for i, (fl, key, cmd) in enumerate(acc):
        f.write(f'    {{ {fl}{" | 0x80" if i == len(acc) - 1 else ""}, 0, {key}, {cmd} }},\n')
    f.write('};\n')
