#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Uebersetzte Programmtexte (docs/MEHRSPRACHIG.md).

    nls.py bau BUILD SPRACHE PROGRAMM...    BUILD/nls/PROGRAMM.SPRACHE erzeugen
                                            (Sprachteil fuer mkfx.py --lang)
    nls.py offen BUILD SPRACHE PROGRAMM...  fehlende Texte als .po ausgeben

Im Quelltext stehen die deutschen Texte. nls/SPRACHE/QUELLE.po (gettext-
Format, UTF-8) ordnet ihnen die Uebersetzung zu, je Quelldatei eine Datei.
Dieses Werkzeug sucht jeden Text im gelinkten Abbild (build/task_X.bin)
und schreibt eine Liste {Stelle, Laenge, Bytes}; der Kernel setzt sie beim
Laden ein (kernel/nls.c). Eine Uebersetzung darf deshalb nicht laenger
sein als der deutsche Text (sonst Abbruch; im Quelltext mit "\\0" am Ende
Platz schaffen). Texte ohne Eintrag bleiben deutsch und werden nur gezaehlt.
msgstr gleich msgid heisst: geprueft, bleibt so.
"""
import os
import re
import struct
import sys

TOK = re.compile(rb'/\*.*?\*/|//[^\n]*|\'(?:\\.|[^\'\\\n])*\'|"(?:\\.|[^"\\])*"'
                 rb'|\s+|[A-Za-z_]\w*|.', re.S)
ESC = {'n': 10, 'r': 13, 't': 9, 'a': 7, 'b': 8, 'f': 12, 'v': 11}
CP = 'cp437'


def c_dec(s):
    """Inhalt eines C-Literals -> Bytes"""
    o, i = bytearray(), 0
    while i < len(s):
        if s[i] != 92:
            o.append(s[i])
            i += 1
            continue
        c = chr(s[i + 1])
        if c == '\n':                           # Fortsetzungszeile
            i += 2
        elif c == 'x':
            m = re.match(rb'[0-9A-Fa-f]+', s[i + 2:])
            o.append(int(m[0], 16) & 255)
            i += 2 + len(m[0])
        elif c in '01234567':
            m = re.match(rb'[0-7]{1,3}', s[i + 1:])
            o.append(int(m[0], 8) & 255)
            i += 1 + len(m[0])
        else:
            o.append(ESC.get(c, ord(c)))
            i += 2
    return bytes(o)


def literals(path):
    """Alle Zeichenketten einer Quelldatei, aneinanderstehende verbunden"""
    d = open(path, 'rb').read()
    d = re.sub(rb'(?m)^[ \t]*#[ \t]*(include|pragma|error)[^\n]*', b'', d)
    cur, out = None, []
    for t in TOK.findall(d):
        if t[:1] == b'"':
            cur = (cur or b'') + c_dec(t[1:-1])
        elif not (t.isspace() or t[:2] in (b'/*', b'//') or t == b'\\'):
            if cur is not None:
                out.append(cur)
            cur = None
    return list(dict.fromkeys(out))


def is_text(s):
    """Sieht nach Text fuer Menschen aus (nicht Dateiname, Schluesselwort)"""
    w = rb'[a-z\x84\x94\x81\xe1]'
    return bool(re.search(w + rb'{3}', s) or re.search(rb'[A-Z\x80-\x9a]{3}[^\0]* [^\0]*[A-Za-z]{2}', s)
                or re.search(rb'\bJ\b|\bJN', s) or s in (b'Ja', b'An', b'Aus', b'Zu'))


# ---- .po -------------------------------------------------------------------
# CP437-Steuerzeichen (Kaesten, Pfeile unter 20h) stehen als \xNN in der .po

def po_enc(b):
    o = ''
    for c in b:
        ch = chr(c)
        if c < 32 or c == 127:
            o += {10: '\\n', 13: '\\r', 9: '\\t'}.get(c, '\\%03o' % c)
        elif ch in '"\\':
            o += '\\' + ch
        else:
            o += bytes([c]).decode(CP)
    return o


def po_str(b):
    e = po_enc(b)
    if len(e) < 70 or '\\n' not in e[:-2]:
        return '"%s"' % e
    parts = re.findall(r'.*?\\n|.+$', e)
    return '""\n' + '\n'.join('"%s"' % p for p in parts)


def po_dec(s):
    return c_dec(s.encode(CP))


def po_read(path):
    """.po -> {deutsch: uebersetzt}"""
    d, key, val, where = {}, None, None, None

    def flush():
        if key and val:
            d[key] = val
    for no, l in enumerate(open(path, encoding='utf-8'), 1):
        l = l.strip()
        m = re.match(r'(msgid|msgstr)?\s*"(.*)"$', l)
        if m:
            try:
                b = po_dec(m[2])
            except UnicodeEncodeError as e:
                sys.exit('%s:%d: Zeichen nicht in CP437: %s' % (path, no, e))
            if m[1] == 'msgid':
                flush()
                key, val, where = b, b'', 'id'
            elif m[1] == 'msgstr':
                val, where = b, 'str'
            elif where == 'id':
                key += b
            else:
                val += b
        elif l and l[0] != '#':
            sys.exit('%s:%d: unverstaendlich: %s' % (path, no, l))
    flush()
    return d


# ---- Programm ----------------------------------------------------------------

def sources(mapfile, main):
    """Quelldateien der gelinkten Module aus der Map ("Module: build/x.o")"""
    src = []
    for l in open(mapfile, errors='replace'):
        m = re.match(r'Module: (\S+?)\.o\b', l)
        if m:
            p = 'apps/%s.c' % os.path.basename(m[1]).replace('regcli_s', 'regcli')
            if os.path.exists(p) and p not in src:
                src.append(p)
    # eingebundene .c-Dateien (#include "ufat_fmt.c")
    for p in src:
        for m in re.findall(r'(?m)^\s*#\s*include\s+"(\w+\.[ch])"', open(p, encoding='latin-1').read()):
            q = 'apps/' + m
            if os.path.exists(q) and q not in src and m not in ('fapi.h', 'util.h'):
                src.append(q)
    return src


_lit, _po = {}, {}


def lits_of(p):
    if p not in _lit:
        _lit[p] = literals(p)
    return _lit[p]


def po_of(p, lang):
    if p not in _po:
        f = 'nls/%s/%s.po' % (lang.lower(), os.path.basename(p).rsplit('.', 1)[0])
        _po[p] = po_read(f) if os.path.exists(f) else {}
    return _po[p]


def image(binfile):
    d = open(binfile, 'rb').read()
    return d[struct.unpack('<H', d[8:10])[0] * 16:]


def const_seg(mapfile):
    """Bereich von CONST im Abbild: dort liegen genau die Zeichenketten"""
    for l in open(mapfile, errors='replace'):
        f = l.split()
        if len(f) == 5 and f[0] == 'CONST' and f[2] == 'DGROUP':
            s, o = f[3].split(':')
            a = int(s, 16) * 16 + int(o, 16)
            return a, a + int(f[4], 16)
    return 0, 0


def places(img, const, s, used):
    """Stellen eines Literals: ganze Texte, nicht das Ende eines laengeren;
    kurze nur in CONST, sonst traefe es auch Zahlen in Tabellen"""
    out, i = [], -1
    pat = s + b'\0'
    while True:
        i = img.find(pat, i + 1)
        if i < 0:
            return out
        if any(used[i:i + len(pat)]):
            continue
        if const[0] <= i < const[1]:
            if i > const[0] and img[i - 1]:
                continue                # Ende eines anderen Literals
        elif len(s) < 6:
            continue                    # kurze Texte nur als eigene Literale
        out.append(i)


def program(build, lang, t):
    m = '%s/task_%s.map' % (build, t)
    img = image('%s/task_%s.bin' % (build, t))
    ds = const_seg(m)
    used = bytearray(len(img) + 1)
    trans, order = {}, {}
    for p in sources(m, t):
        po = po_of(p, lang)
        for s in lits_of(p):
            order.setdefault(s, p)
            if s in po:
                trans.setdefault(s, po[s])
    ent, missing, bad = [], [], []
    for s in sorted(order, key=len, reverse=True):
        if not s:
            continue
        at = places(img, ds, s, used)
        for a in at:
            used[a:a + len(s) + 1] = b'\1' * (len(s) + 1)
        if not at:
            continue
        if s not in trans:
            if is_text(s):
                missing.append((order[s], s))
            continue
        n = trans[s]
        if n == s:
            continue
        if len(n) > len(s):
            bad.append('%s: %d statt %d Zeichen: %s -> %s'
                       % (order[s], len(n), len(s), po_enc(s), po_enc(n)))
            continue
        ent += [(a, n) for a in at]
    # Bruchstuecke neben Makros ("Version " ATDOS_VER "\\n"): der ganze Text im
    # Abbild wird neu zusammengesetzt
    runs, whole = {}, {s for s in order if s and places(img, ds, s, bytearray(len(img) + 1))}
    for s in sorted((k for k in order if len(k) >= 5 and k not in whole), key=len, reverse=True):
        i = img.find(s)
        while i >= 0 and any(used[i:i + len(s)]):
            i = img.find(s, i + 1)
        if i < 0:
            continue
        used[i:i + len(s)] = b'\1' * len(s)
        if s not in trans:
            if is_text(s):
                missing.append((order[s], s))
            continue
        a, e = img.rfind(b'\0', 0, i) + 1, img.index(b'\0', i)
        runs[a] = runs.get(a, img[a:e]).replace(s, trans[s], 1)
    # im selben Lauf auch Texte, die es anderswo als ganzen Text gibt (OK_MSG)
    for a in runs:
        for s in sorted((k for k in whole if len(k) >= 10 and k in trans), key=len, reverse=True):
            if s in img[a:img.index(b'\0', a)]:
                runs[a] = runs[a].replace(s, trans[s], 1)
    for a, n in runs.items():
        old = img[a:img.index(b'\0', a)]
        if len(n) > len(old):
            bad.append('%s: %d statt %d Zeichen: %s' % (t, len(n), len(old), po_enc(n)))
        elif n != old:
            ent.append((a, n))
    ent.sort()
    return ent, missing, bad


def main():
    if len(sys.argv) < 5 or sys.argv[1] not in ('bau', 'offen'):
        sys.exit(__doc__)
    cmd, build, lang, progs = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
    os.makedirs(build + '/nls', exist_ok=True)
    seen, bad, done, size, full, part = {}, [], 0, 0, 0, []
    for t in progs:
        ent, missing, b = program(build, lang, t)
        bad += [x for x in b if x not in bad]
        for p, s in missing:
            seen.setdefault(p, {})[s] = 1
        out = '%s/nls/%s.%s' % (build, t, lang.lower())
        if cmd == 'bau':
            if ent:
                d = b''.join(struct.pack('<HH', a, len(n) + 1) + n + b'\0' for a, n in ent)
                open(out, 'wb').write(d + b'\xff\xff')
                done += 1
                size += len(d) + 2
                if missing:
                    part.append('%s (%d)' % (t.upper(), len(missing)))
            elif os.path.exists(out):
                os.remove(out)
    if bad:
        sys.exit('nls.py: Uebersetzung laenger als der deutsche Text:\n  ' + '\n  '.join(bad))
    if cmd == 'offen':
        for p in seen:
            print('#: ' + p)
            for s in lits_of(p):
                if s in seen[p]:
                    print('msgid %s\nmsgstr ""\n' % po_str(s))
        return
    print('  %s: %d Programme, %d Byte' % (lang, done, size))
    if part:
        print('  noch deutsche Texte in: ' + ', '.join(part))


if __name__ == '__main__':
    main()
