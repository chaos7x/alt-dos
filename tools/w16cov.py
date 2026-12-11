#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Abdeckung der Win16-API (docs/WIN16-TEST.md, Stufe 1).
#
#   w16cov.py                    Uebersicht je Modul + fehlende SDK-Exporte
#   w16cov.py -v                 dazu alle Exporte, die nur eine Konstante liefern
#   w16cov.py --ne DATEI...      Importe echter NE-Programme/DLLs pruefen
#   w16cov.py --check31 DATEI... bricht ab, wenn eine NE-Datei etwas importiert,
#                                das nicht im Windows-3.1-SDK steht (R_*.EXE
#                                muessen unter echtem Windows 3.1 laden)
#   w16cov.py --make-list WINE OWLIB
#                                tools/w16exports.txt neu erzeugen aus den
#                                16-Bit-Specs von wine-20020228 (X11-Lizenz,
#                                nur Namen und Nummern) und den Import-
#                                bibliotheken von Open Watcom (lib286/win)
#
# "umgesetzt" = gui/*.c hat eine API-Funktion dafuer (ueber tools/mkexp.py);
# "Konst"     = deren Rumpf ist leer oder gibt nur eine Konstante zurueck
#               (Stummel oder fester Wert wie GetVersion).
# Fremde Programme bleiben unter /tmp/claude-0, nie ins Repository.
import os, re, struct, subprocess, sys, tempfile

TOP = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
LIST = os.path.join(TOP, 'tools', 'w16exports.txt')

# ---------------------------------------------------------------- Liste

WINE_SPECS = {
    'KERNEL': 'dlls/kernel/kernel.spec', 'USER': 'dlls/user/user.spec',
    'GDI': 'dlls/gdi/gdi.spec', 'KEYBOARD': 'dlls/user/keyboard.spec',
    'COMMDLG': 'dlls/commdlg/commdlg.spec', 'SHELL': 'dlls/shell32/shell.spec',
    'OLECLI': 'dlls/olecli/olecli.spec', 'OLESVR': 'dlls/olesvr/olesvr.spec',
    'MMSYSTEM': 'dlls/winmm/mmsystem.spec', 'LZEXPAND': 'dlls/lzexpand/lzexpand.spec',
    'VER': 'dlls/version/ver.spec', 'WIN87EM': 'dlls/kernel/win87em.spec',
    'TOOLHELP': 'dlls/kernel/toolhelp.spec', 'SOUND': 'dlls/winmm/sound.spec',
    'SYSTEM': 'dlls/kernel/system.spec', 'DDEML': 'dlls/user/ddeml.spec',
    'WINSOCK': 'dlls/winsock/winsock.spec', 'DISPLAY': 'dlls/user/display.spec',
    'MOUSE': 'dlls/user/mouse.spec', 'WING': 'dlls/gdi/wing.spec',
    'STRESS': 'dlls/kernel/stress.spec',
}
OW_LIBS = ('windows', 'commdlg', 'shell', 'toolhelp', 'ver', 'lzexpand',
           'mmsystem', 'ddeml', 'olecli', 'olesvr', 'winsock', 'stress')


def omf_impdefs(path):
    """IMPDEF-Saetze (COMENT A0/01) einer OMF-Bibliothek."""
    d = open(path, 'rb').read()
    i, pg, out = 0, 16, []
    while i + 3 <= len(d):
        t = d[i]
        ln = struct.unpack_from('<H', d, i + 1)[0]
        r = d[i + 3:i + 3 + ln - 1]
        if t == 0xF0:                           # Bibliothekskopf: Seitengroesse
            pg = ln + 3
            i = pg
            continue
        if t == 0xF1:
            break
        if t == 0x88 and len(r) > 3 and r[1] == 0xA0 and r[2] == 1:
            p = 4
            n = r[p]; nm = r[p + 1:p + 1 + n].decode('latin-1'); p += 1 + n
            n = r[p]; mod = r[p + 1:p + 1 + n].decode('latin-1'); p += 1 + n
            if r[3]:
                out.append((mod.upper(), struct.unpack_from('<H', r, p)[0], nm))
        i += 3 + ln
        if t in (0x8A, 0x8B):                   # MODEND: auf Seitengrenze
            i = (i + pg - 1) // pg * pg
    return out


def make_list(wine, owlib):
    sdk = {}
    for l in OW_LIBS:
        for m, o, nm in omf_impdefs(os.path.join(owlib, l + '.lib')):
            sdk.setdefault((m, o), nm)
    ent = {}
    for mod, f in WINE_SPECS.items():
        for l in open(os.path.join(wine, f), encoding='latin-1'):
            l = l.split('#')[0]
            m = re.match(r'\s*(\d+)\s+(\w+)\s+(?:-\w+\s+)*(\S+)', l)
            if not m or m.group(2) in ('equate', 'variable'):
                continue
            nm = re.sub(r'\(.*', '', m.group(3)) or '?'
            ent[(mod, int(m.group(1)))] = (nm, 'stub' if m.group(2) == 'stub' else 'echt')
    keys = sorted(set(ent) | set(sdk))
    with open(LIST, 'w') as f:
        f.write('# Win16-Exporte: Modul Nummer Name SDK Wine\n'
                '# SDK  = in den Importbibliotheken von Open Watcom (Windows-3.1-SDK)\n'
                '# Wine = echt/stub in den 16-Bit-Specs von wine-20020228 (X11-Lizenz),\n'
                '#        - = dort nicht vorhanden. Erzeugt von tools/w16cov.py --make-list.\n')
        for k in keys:
            nm, w = ent.get(k, (sdk.get(k, '?'), '-'))
            f.write('%s %d %s %s %s\n' % (k[0], k[1], nm, 'ja' if k in sdk else 'nein', w))
    print('%d Eintraege nach %s' % (len(keys), LIST))


def read_list():
    out = {}
    for l in open(LIST):
        if l.startswith('#') or not l.strip():
            continue
        m, o, n, sdk, w = l.split()
        out[(m, int(o))] = (n, sdk == 'ja', w)
    return out

# ---------------------------------------------------------- Umsetzung

STUB_RET = re.compile(r'^\s*(return\s*(\(\s*\w+\s*\)\s*)?'
                      r'(-?(0x[0-9a-fA-F]+|\d+)[uUlL]*|TRUE|FALSE|NULL)\s*;)?\s*$')


def c_bodies():
    """API-Funktionen in gui/*.c -> Rumpf ohne Kommentare."""
    res = {}
    for fn in sorted(os.listdir(os.path.join(TOP, 'gui'))):
        if not fn.endswith('.c'):
            continue
        s = open(os.path.join(TOP, 'gui', fn), encoding='latin-1').read()
        s = re.sub(r'/\*.*?\*/', ' ', s, flags=re.S)
        s = re.sub(r'//[^\n]*', ' ', s)
        for m in re.finditer(r'^[A-Za-z][\w \*]*\bAPIC?\s+(\w+)\s*\(', s, re.M):
            j = s.find(')', m.end())
            k = j + 1
            while k < len(s) and s[k] in ' \t\r\n':
                k += 1
            if k >= len(s) or s[k] != '{':
                continue                        # nur Vorausdeklaration
            depth, e = 0, k
            while e < len(s):
                if s[e] == '{':
                    depth += 1
                elif s[e] == '}':
                    depth -= 1
                    if depth == 0:
                        break
                elif s[e] in '"\'':
                    q = s[e]
                    e += 1
                    while e < len(s) and s[e] != q:
                        e += 2 if s[e] == '\\' else 1
                e += 1
            res[m.group(1)] = (s[k + 1:e], fn)
    return res


# KERNEL-Konstanten und Daten, die gui/exports.c (exp_find) selbst liefert
KERNEL_SPECIAL = (113, 114, 173, 174, 178, 179, 181, 182, 183, 190, 193, 194, 195, 332)


def implemented():
    """(Modul, Nummer) -> (C-Funktion, Stummel?) ueber tools/mkexp.py."""
    with tempfile.TemporaryDirectory() as td:
        subprocess.run([sys.executable, os.path.join(TOP, 'tools', 'mkexp.py'),
                        os.path.join(TOP, 'gui'), td], check=True,
                       stdout=subprocess.DEVNULL)
        exp = open(os.path.join(td, 'exp_all.h')).read()
    bodies = c_bodies()
    out, cur = {}, None
    for l in exp.splitlines():
        m = re.match(r'static const struct ex __far t_(\w+)\[\]', l)
        if m:
            cur = m.group(1)
            continue
        m = re.match(r'\s+X\((\d+), (\w+)\)', l)
        if m and cur:
            b = bodies.get(m.group(2))
            stub = bool(b and STUB_RET.match(b[0]))
            out[(cur, int(m.group(1)))] = (m.group(2), stub)
    for o in KERNEL_SPECIAL:
        out[('KERNEL', o)] = ('exp_find', False)
    return out

# ------------------------------------------------------------ Bericht


def report(verbose):
    lst, imp = read_list(), implemented()
    mods = sorted(set(k[0] for k in lst) | set(k[0] for k in imp))
    print('%-9s %6s %6s %6s %6s %6s %6s' % ('Modul', 'SDK', 'umges', 'Konst', 'fehlt',
                                             'Wine', 'umges'))
    tot = [0] * 6
    miss = []
    for m in mods:
        sdk = [k for k in lst if k[0] == m and lst[k][1]]
        wine = [k for k in lst if k[0] == m and lst[k][2] == 'echt']
        a = [k for k in sdk if k in imp]
        st = [k for k in a if imp[k][1]]
        f = [k for k in sdk if k not in imp]
        w = [k for k in wine if k in imp]
        miss += f
        row = [len(sdk), len(a), len(st), len(f), len(wine), len(w)]
        tot = [x + y for x, y in zip(tot, row)]
        print('%-9s %6d %6d %6d %6d %6d %6d' % ((m,) + tuple(row)))
    print('%-9s %6d %6d %6d %6d %6d %6d' % (('Summe',) + tuple(tot)))
    print('\nSDK = Windows-3.1-SDK, Konst = umgesetzt, gibt aber nur eine Konstante '
          'zurueck (Stummel oder fester Wert), '
          'Wine = echte Funktionen in wine-20020228')
    if miss:
        print('\nFehlende SDK-Exporte:')
        for k in sorted(miss):
            print('  %s.%d %s' % (k[0], k[1], lst[k][0]))
    st = sorted(k for k in imp if imp[k][1] and k in lst and lst[k][1])
    print('\nNur Konstante unter den SDK-Exporten: %d' % len(st))
    if verbose:
        for k in st:
            print('  %s.%d %s (%s)' % (k[0], k[1], lst[k][0], imp[k][0]))

# ----------------------------------------------------------- NE-Importe


def ne_imports(path):
    """(Modul, Nummer oder Name) aller Importe einer NE-Datei."""
    d = open(path, 'rb').read()
    if d[:2] != b'MZ':
        raise ValueError('keine EXE')
    ne = struct.unpack_from('<H', d, 0x3C)[0]
    if d[ne:ne + 2] != b'NE':
        raise ValueError('kein NE-Format')
    nseg, nmod = struct.unpack_from('<HH', d, ne + 0x1C)
    segtab, _, _, modtab, imptab = struct.unpack_from('<HHHHH', d, ne + 0x22)
    shift = struct.unpack_from('<H', d, ne + 0x32)[0] or 9
    mods = []
    for i in range(nmod):
        o = struct.unpack_from('<H', d, ne + modtab + 2 * i)[0]
        n = d[ne + imptab + o]
        mods.append(d[ne + imptab + o + 1:ne + imptab + o + 1 + n].decode('latin-1').upper())
    out = set()
    for s in range(nseg):
        sec, ln, fl, _ = struct.unpack_from('<HHHH', d, ne + segtab + 8 * s)
        if not sec or not fl & 0x100:
            continue
        p = (sec << shift) + (ln or 0x10000)
        cnt = struct.unpack_from('<H', d, p)[0]
        for r in range(cnt):
            _, typ, _, mi, val = struct.unpack_from('<BBHHH', d, p + 2 + 8 * r)
            if typ & 3 == 1:
                out.add((mods[mi - 1], val))
            elif typ & 3 == 2:
                n = d[ne + imptab + val]
                out.add((mods[mi - 1], d[ne + imptab + val + 1:ne + imptab + val + 1 + n]
                         .decode('latin-1').upper()))
    return mods, out


def ne_report(files):
    lst, imp = read_list(), implemented()
    builtin = set(k[0] for k in imp)
    for f in files:
        try:
            mods, im = ne_imports(f)
        except (ValueError, struct.error, IndexError) as e:
            print('%s: %s' % (f, e))
            continue
        byname = dict(((m, v[0].upper()), (m, o)) for (m, o), v in lst.items())
        im = set(byname.get(k, k) if isinstance(k[1], str) else k for k in im)
        ours = [k for k in im if k[0] in builtin]
        bad = sorted((k for k in ours if k not in imp), key=str)
        stub = sorted((k for k in ours if k in imp and imp[k][1]), key=str)
        print('%s: %d Importe aus %s; eingebaut %d, davon fehlen %d, nur Konstante %d'
              % (os.path.basename(f), len(im), ','.join(mods), len(ours), len(bad), len(stub)))
        for tag, ks in (('fehlt  ', bad), ('Konst. ', stub)):
            for k in ks:
                nm = lst.get(k, ('?',))[0] if isinstance(k[1], int) else k[1]
                print('  %s %s.%s %s' % (tag, k[0], k[1], nm))


def check31(files):
    lst, bad = read_list(), 0
    byname = dict(((m, v[0].upper()), (m, o)) for (m, o), v in lst.items())
    for f in files:
        _, im = ne_imports(f)
        for k in sorted(im, key=str):
            k2 = byname.get((k[0], k[1].upper()), k) if isinstance(k[1], str) else k
            if not lst.get(k2, (0, False))[1]:
                print('%s: %s.%s nicht im Windows-3.1-SDK' % (os.path.basename(f), k[0], k[1]))
                bad += 1
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    a = sys.argv[1:]
    if a[:1] == ['--check31']:
        check31(a[1:])
    elif a[:1] == ['--make-list'] and len(a) == 3:
        make_list(a[1], a[2])
    elif a[:1] == ['--ne']:
        ne_report(a[1:])
    else:
        report('-v' in a)
