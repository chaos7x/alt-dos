#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Uebersetzte Programmtexte (docs/MEHRSPRACHIG.md).

    nls.py bau BUILD SPRACHE PROGRAMM...    BUILD/nls/PROGRAMM.SPRACHE erzeugen
                                            (Sprachteil fuer mkfx.py --lang)
    nls.py offen BUILD SPRACHE PROGRAMM...  fehlende Texte als .po ausgeben
    nls.py kernel BUILD SPRACHE,...         BUILD/kernel.bin: Tabelle fuellen
    nls.py drv BUILD SPRACHE,... DATEI...   Treiber und IFS-Module (FX): Sprachteile
                                            anhaengen
    nls.py ne BUILD SPRACHE,... NAME        NE-Programm BUILD/NAME.exe (GUI.EXE):
                                            Sprachteile an die Datei haengen

Im Quelltext stehen die deutschen Texte. nls/SPRACHE/QUELLE.po (gettext-
Format, UTF-8) ordnet ihnen die Uebersetzung zu, je Quelldatei eine Datei.
Dieses Werkzeug sucht jeden Text im gelinkten Abbild (build/task_X.bin)
und schreibt eine Liste {Stelle, Laenge, Bytes}; der Kernel setzt sie beim
Laden ein (kernel/nls.c). Eine Uebersetzung darf deshalb nicht laenger
sein als der deutsche Text (sonst Abbruch; im Quelltext mit "\\0" am Ende
Platz schaffen). Texte ohne Eintrag bleiben deutsch und werden nur gezaehlt.
msgstr gleich msgid heisst: geprueft, bleibt so.

GUI.EXE (NE) hat viele Segmente und Texte in ANSI (Windows-1252): die Liste
heisst dort {Segment, Stelle, Laenge, Bytes}, die Dateien nls/SPRACHE/
gui_QUELLE.po, und eingesetzt wird beim Laden je Segment (kernel/neload.c).
"""
import os
import re
import struct
import sys

TOK = re.compile(rb'/\*.*?\*/|//[^\n]*|\'(?:\\.|[^\'\\\n])*\'|"(?:\\.|[^"\\])*"'
                 rb'|\s+|[A-Za-z_]\w*|.', re.S)
ESC = {'n': 10, 'r': 13, 't': 9, 'a': 7, 'b': 8, 'f': 12, 'v': 11}
CP = 'cp437'            # Zeichensatz der Texte; gui_*.po: cp1252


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
                or re.search(rb'\bJ\b|\bJN', s) or s in (b'Ja', b'An', b'Aus', b'Zu')
                # kurze Menuetexte und Felder ("&Neu", "&Von:")
                or b'&' in s and re.search(rb'(^|[^A-Za-z])[A-Z]' + w + b'{2}', s.replace(b'&', b'')))


# ---- .po -------------------------------------------------------------------
# CP437-Steuerzeichen (Kaesten, Pfeile unter 20h) stehen als \xNN in der .po

def po_enc(b, cp=CP):
    o = ''
    for c in b:
        ch = chr(c)
        if c < 32 or c == 127:
            o += {10: '\\n', 13: '\\r', 9: '\\t'}.get(c, '\\%03o' % c)
        elif ch in '"\\':
            o += '\\' + ch
        else:
            try:
                o += bytes([c]).decode(cp)
            except UnicodeDecodeError:          # CP437 in GUI.EXE (Konsole)
                o += '\\%03o' % c
    return o


def po_str(b, cp=CP):
    e = po_enc(b, cp)
    if len(e) < 70 or '\\n' not in e[:-2]:
        return '"%s"' % e
    parts = re.findall(r'.*?\\n|.+$', e)
    return '""\n' + '\n'.join('"%s"' % p for p in parts)


def po_dec(s, cp=CP):
    return c_dec(s.encode(cp))


def po_read(path):
    """.po -> {deutsch: uebersetzt}"""
    d, key, val, where = {}, None, None, None
    cp = 'cp1252' if os.path.basename(path).startswith('gui_') else CP

    def flush():
        if key and val:
            d[key] = val
    for no, l in enumerate(open(path, encoding='utf-8'), 1):
        l = l.strip()
        m = re.match(r'(msgid|msgstr)?\s*"(.*)"$', l)
        if m:
            try:
                b = po_dec(m[2], cp)
            except UnicodeEncodeError as e:
                sys.exit('%s:%d: Zeichen nicht in %s: %s' % (path, no, cp, e))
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


# ---- GUI.EXE (NE) --------------------------------------------------------------

NL_SIG, NL_POS = b'NL', 0x34    # MZ-Kopf: "NL", Anzahl, Dateiposition der Liste


def ne_segs(d):
    """NE-Datei -> [(Dateiposition, Laenge)] je Segment"""
    ne = struct.unpack_from('<I', d, 0x3C)[0]
    if d[ne:ne + 2] != b'NE':
        sys.exit('nls.py: keine NE-Datei')
    n, tab, al = (struct.unpack_from('<H', d, ne + o)[0] for o in (0x1C, 0x22, 0x32))
    out = []
    for i in range(n):
        s, l = struct.unpack_from('<HH', d, ne + tab + 8 * i)
        out.append((s << al, (l or 65536) if s else 0))
    return out


def ne_const(mapfile):
    """Bereiche mit Daten (CONST und ferne Daten): {Segment: [(von, bis)]}"""
    out = {}
    for l in open(mapfile, errors='replace'):
        m = re.match(r'(\S+)\s+(\S+)\s+(\S+)\s+([0-9a-f]{4}):([0-9a-f]{4})\s+([0-9a-f]{8})\s*$', l)
        if m and (m[1] == 'CONST' or m[2] in ('FAR_DATA', 'W16_DATA')):
            a = int(m[5], 16)
            out.setdefault(int(m[4], 16), []).append((a, a + int(m[6], 16)))
    return out


def ne_lang(build, name, lang, img, segs):
    """Liste einer Sprache; jeder Text der .po muss im Programm stehen"""
    data, used = ne_const('%s/%s.map' % (build, name)), [bytearray(len(s) + 1) for s in segs]
    pre = 'nls/%s/%s_' % (lang.lower(), name)
    ent, bad, trans, src = [], [], {}, {}

    def put(old, new, end, who, opt=0):
        hit = 0
        for k, s in enumerate(segs):
            i = s.find(old + end)
            while i >= 0:
                kon = any(a <= i < b for a, b in data.get(k + 1, ()))
                rest = i > 0 and 32 <= s[i - 1] < 127   # Ende eines laengeren Textes
                if not any(used[k][i:i + len(old)]) and not (rest and end) and (
                        len(old) >= 6 or kon and (i == 0 or s[i - 1] == 0 or old[0] < 32)):
                    used[k][i:i + len(old) + len(end)] = b'\1' * (len(old) + len(end))
                    hit += 1
                    if new != old:
                        ent.append((k + 1, i, new + end))
                i = s.find(old + end, i + 1)
        if not hit and not opt:
            bad.append('%s: nicht im Programm: %s' % (who, po_enc(old[:60], 'cp1252')))
    for f in sorted(os.listdir(os.path.dirname(pre))):
        if not f.startswith(name + '_'):
            continue
        p = os.path.join(os.path.dirname(pre), f)
        for a, b in po_read(p).items():
            if trans.setdefault(a, b) != b:
                bad.append('%s: zwei Uebersetzungen: %s' % (p, po_enc(a, 'cp1252')))
            src.setdefault(a, p)
    # Dialogvorlagen als Ganzes: ein kuerzerer Text verschiebt alles dahinter
    rc, inrc = '%s/res/commdlg.rc' % name, set()
    if os.path.exists(rc):
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import rc2dlg

        def tr(s):
            b = s.encode('cp1252')
            if b not in trans and is_text(b.replace(b'&', b'')):
                bad.append('%s: ohne Uebersetzung: %s' % (rc, s))
            inrc.add(b)
            return trans.get(b, b).decode('cp1252')
        for (n, a), (_, b) in zip(rc2dlg.dialogs(rc), rc2dlg.dialogs(rc, tr)):
            if len(b) > len(a):
                bad.append('%s: %s zu lang (%d statt %d)' % (rc, n, len(b), len(a)))
            put(bytes(a), bytes(b), b'', rc)
    for a in sorted(trans, key=len, reverse=True):
        if len(trans[a]) <= len(a):
            put(a, trans[a], b'\0', src[a], a in inrc)
        elif a not in inrc:
            bad.append('%s: %d statt %d Zeichen: %s' % (src[a], len(trans[a]), len(a), po_enc(a, 'cp1252')))
    if bad:
        sys.exit('nls.py: %s\n  ' % name + '\n  '.join(bad))
    ent.sort()
    return b''.join(struct.pack('<HHH', k, o, len(t)) + t for k, o, t in ent) + b'\0\0', len(ent)


def ne_add(build, langs, name):
    """Sprachteile anhaengen: {Kuerzel, Laenge, Dateiposition} je Sprache"""
    f = '%s/%s.exe' % (build, name)
    d = bytearray(open(f, 'rb').read())
    if any(d[NL_POS:NL_POS + 8]):
        sys.exit('nls.py: %s: Sprachteil schon da oder Platz im Kopf belegt' % f)
    segs = [bytes(d[p:p + l]) for p, l in ne_segs(d)]
    parts = [(l,) + ne_lang(build, name, l, d, segs) for l in langs]
    d += bytes(-len(d) % 16)
    pos = len(d) + 8 * len(parts)
    struct.pack_into('<2sHI', d, NL_POS, NL_SIG, len(parts), len(d))
    for l, p, n in parts:
        d += struct.pack('<2sHI', l.upper().encode(), len(p), pos)
        pos += len(p)
        print('  %s: %s, %d Stellen, %d Byte' % (l, name.upper(), n, len(p)))
    for l, p, n in parts:
        d += p
    open(f, 'wb').write(d)


# ---- Treiber und IFS-Module ------------------------------------------------------

def drivers(build, langs, files):
    """FXR_LANG an fertige Treiber haengen (Kopf hat Platz fuer res_off, mkfx).
    Alle drv_*.po gelten fuer alle: Texte aus drvlib.h & Co. nur einmal"""
    import mkfx
    bad, lists = [], {f: [] for f in files}
    data = {f: bytearray(open(f, 'rb').read()) for f in files}
    for lang in langs:
        trans, src, hit, size = {}, {}, set(), 0
        for p in sorted(os.listdir('nls/' + lang)):
            if p.startswith('drv_'):
                for a, b in po_read('nls/%s/%s' % (lang, p)).items():
                    if trans.setdefault(a, b) != b:
                        bad.append('%s: zwei Uebersetzungen: %s' % (p, po_enc(a)))
                    if len(b) > len(a):
                        bad.append('%s: %d statt %d Zeichen: %s' % (p, len(b), len(a), po_enc(a)))
                    src.setdefault(a, p)
        order = sorted(trans, key=len, reverse=True)
        for f, d in data.items():
            fx = struct.unpack_from('<I', d, 0x3C)[0]
            sig, _, ioff, isize = struct.unpack_from('<2sHHH', d, fx)
            if sig != b'CH' or ioff - fx < 22:
                sys.exit('nls.py: %s: kein FX-Treiber mit Platz fuer res_off' % f)
            img, used, ent = bytes(d[ioff:ioff + isize]), bytearray(isize), []
            for a in order:
                i = img.find(a + b'\0')
                while i >= 0:
                    v = img[i - 1] if i else 0
                    if not any(used[i:i + len(a)]) and (v == 0 or len(a) >= 12 or len(a) >= 6 and not 32 <= v < 127):
                        used[i:i + len(a) + 1] = b'\1' * (len(a) + 1)
                        hit.add(a)
                        if trans[a] != a:
                            ent.append((i, trans[a] + b'\0'))
                    i = img.find(a + b'\0', i + 1)
            if ent:
                l = b''.join(struct.pack('<HH', a, len(n)) + n for a, n in sorted(ent)) + b'\xff\xff'
                out = '%s/nls/%s.%s' % (build, os.path.basename(f), lang)
                open(out, 'wb').write(l)
                lists[f].append((lang.upper(), out))
                size += len(l)
        # steht nur in der lesenden Fassung von EXFAT.IFS (Bau ohne EXFAT_RW)
        if os.environ.get('EXFAT_RW') == '1':
            hit.add(b' (nur lesend)')
        bad += ['%s: in keinem Treiber: %s' % (src[a], po_enc(a)) for a in order if a not in hit]
        print('  %s: Treiber und Module, %d Texte, %d Byte' % (lang, len(hit), size))
        rest = [po_enc(s) for g in ('drivers', 'net', 'ifs') for p in sorted(os.listdir(g))
                if p[-2:] in ('.c', '.h') for s in lits_of(g + '/' + p)
                if is_text(s) and s not in trans and not re.search(rb'\b(mov|push|pop|out|in|rep|cli|cld|xchg|abcdef|rr_moved)\b|abcdef|,16mov', s)]
        if rest:
            print('  noch deutsch: ' + ', '.join(rest))
    if bad:
        sys.exit('nls.py: Treiber\n  ' + '\n  '.join(bad))
    for f, d in data.items():
        if not lists[f]:
            continue
        fx = struct.unpack_from('<I', d, 0x3C)[0]
        d += bytes(-len(d) % 16)
        flags = struct.unpack_from('<H', d, fx + 14)[0]
        struct.pack_into('<H', d, fx + 14, flags | 0x20)        # FX_FLAG_RES
        struct.pack_into('<I', d, fx + 18, len(d))
        d += mkfx.res_part([], lists[f])[0]
        if len(d) > mkfx.FILE_MAX:
            sys.exit('nls.py: %s: mit Sprachen %d Byte' % (f, len(d)))
        open(f, 'wb').write(d)


# ---- Kernel --------------------------------------------------------------------

def kernel(build, langs):
    """nls_ktab (kernel/cfgboot.c) fuellen: Texte in DGROUP und IDATA"""
    img, grp, box = bytearray(open(build + '/kernel.bin', 'rb').read()), {}, {}
    for l in open(build + '/kernel.map', errors='replace'):
        m = re.match(r'(CGROUPD|DGROUP)\s+([0-9a-f]{4}):([0-9a-f]{4})\s+([0-9a-f]{8})\s*$', l)
        if m:
            a = int(m[2], 16) * 16 + int(m[3], 16)
            grp[2 if m[1] == 'CGROUPD' else 1] = (a, a + int(m[4], 16))
        m = re.match(r'(CGROUP[34])\s+([0-9a-f]{4}):([0-9a-f]{4})\s', l)
        if m:
            box[m[1]] = int(m[2], 16) * 16 + int(m[3], 16)
    cut = box['CGROUP4'] - box['CGROUP3']       # Box-Code: BOXCODE.BIN (build.sh)
    grp = {k: (a - cut, min(e - cut, len(img))) for k, (a, e) in grp.items()}
    size = int(re.search(r'#define NLS_KTAB (\d+)', open('kernel/cfgboot.c', encoding='latin-1').read())[1])
    tab = img.find(b'NLS-KTAB\0')
    if tab < 0 or not grp[2][0] <= tab < grp[2][1]:
        sys.exit('nls.py: nls_ktab nicht in IDATA')
    out, bad = b'', []
    for lang in langs:
        d, n, used, rest = b'', 0, bytearray(len(img)), []
        files = sorted(f for f in os.listdir('nls/' + lang) if f.startswith('kernel_'))
        todo = []
        for f in files:
            po = po_read('nls/%s/%s' % (lang, f))
            todo += [(a, b, f) for a, b in po.items()]
            rest += [s for s in lits_of('kernel/%s.c' % f[7:-3])
                     if is_text(s) and s not in po and not re.search(rb'\b(push|mov) ', s)]
        for a, b, f in sorted(set(todo), key=lambda t: -len(t[0])):
            hit = 0
            if len(b) > len(a) or len(b) > 254:
                bad.append('%s: %d statt %d Zeichen: %s' % (f, len(b), len(a), po_enc(a)))
            for g, (s, e) in sorted(grp.items()):
                i = img.find(a + b'\0', s, e)
                while i >= 0:
                    if not any(used[i:i + len(a)]) and (i == s or not 32 <= img[i - 1] < 127):
                        used[i:i + len(a) + 1] = b'\1' * (len(a) + 1)
                        hit += 1
                        n += 1
                        d += struct.pack('<BBH', g, len(b) + 1, i - s) + b + b'\0'
                    i = img.find(a + b'\0', i + 1, e)
            # derselbe Text in zwei Dateien: einmal reicht
            if not hit and not any(a == x and f != y for x, _, y in todo):
                bad.append('%s: nicht im Kernel: %s' % (f, po_enc(a)))
        out += struct.pack('<2sH', lang.upper().encode(), len(d)) + d
        print('  %s: Kernel, %d Stellen, %d Byte' % (lang, n, len(d)))
        if rest:
            print('  noch deutsch: ' + ', '.join(po_enc(s) for s in rest))
    out += b'\0\0'
    if len(out) > size:
        bad.append('nls_ktab zu klein (%d Byte noetig, NLS_KTAB in kernel/cfgboot.c)' % len(out))
    if bad:
        sys.exit('nls.py: Kernel\n  ' + '\n  '.join(bad))
    img[tab:tab + size] = out.ljust(size, b'\0')
    open(build + '/kernel.bin', 'wb').write(img)


def main():
    if len(sys.argv) > 4 and sys.argv[1] == 'drv':
        return drivers(sys.argv[2], sys.argv[3].split(','), sys.argv[4:])
    if len(sys.argv) == 4 and sys.argv[1] == 'kernel':
        return kernel(sys.argv[2], sys.argv[3].split(','))
    if len(sys.argv) == 5 and sys.argv[1] == 'ne':
        return ne_add(sys.argv[2], sys.argv[3].split(','), sys.argv[4])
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
