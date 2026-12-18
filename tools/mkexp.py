#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Exporttabellen der GUI (exp_*.h, expproto.h im Ausgabeverzeichnis) aus den mit API
# markierten Funktionen in gui/*.c und den Ordinalzahlen in gui/ordinals.txt.
import re, sys, glob, os
gui = sys.argv[1] if len(sys.argv) > 1 else 'gui'
out_dir = sys.argv[2] if len(sys.argv) > 2 else gui
# Zeile: Modul Nummer Name [C-Funktion] - ohne vierte Spalte heisst die
# Funktion wie der Export; eine Funktion darf in mehreren Modulen stehen
ords = {}
for l in open(os.path.join(gui, 'ordinals.txt')):
    if l.startswith('#') or not l.strip():
        continue
    w = l.split()
    m, o, n = w[:3]
    c = w[3].upper() if len(w) > 3 else n
    ords.setdefault(c, []).append((m, int(o), n))
names = []
conv = {}
for f in sorted(glob.glob(os.path.join(gui, '*.c'))):
    for l in open(f, encoding='latin-1'):
        mm = re.match(r'^[A-Za-z][\w \*]*\b(APIC?)\s+(\w+)\s*\(', l)
        if mm and mm.group(2) not in conv:     # Prototyp und Definition
            names.append(mm.group(2))           # nur einmal (Tabelle doppelt)
            conv[mm.group(2)] = mm.group(1)
MODS = ('KERNEL', 'USER', 'GDI', 'KEYBOARD', 'COMMDLG', 'SHELL', 'OLECLI', 'MMSYSTEM', 'OLESVR', 'LZEXPAND', 'VER', 'WIN87EM', 'TOOLHELP',
        'SOUND', 'SYSTEM', 'DDEML', 'WINSOCK', 'DISPLAY', 'MOUSE', 'ATPCL', 'WING', 'COMPOBJ', 'OLE2', 'STORAGE', 'OLE2DISP', 'OLE2NLS', 'TYPELIB', 'MSVIDEO')
out = dict((m, []) for m in MODS)
miss = []
for n in names:
    k = [e for e in ords.get(n.upper(), []) if e[0] in out]
    if not k:
        miss.append(n)
        continue
    for m, o, x in k:
        out[m].append((o, n, x))
# Register-Schnittstellen in Assembler
out['KERNEL'] += [(91, 'InitTask', 'INITTASK'), (102, 'Dos3Call', 'DOS3CALL')]
out['WIN87EM'] += [(1, 'FpMath', '__FPMATH')]
out['KERNEL'] += [(55, 'Catch', 'CATCH'), (56, 'Throw', 'THROW'), (667, 'EntryAddrProc', 'ENTRYADDRPROC')]
out['KERNEL'] += [(103, 'NetBIOSCall', 'NETBIOSCALL'), (108, 'SwitchStackTo', 'SWITCHSTACKTO'),
                  (109, 'SwitchStackBack', 'SWITCHSTACKBACK'), (203, 'DebugBreak', 'DEBUGBREAK'),
                  (327, 'K327', 'K327')]
out['USER'] += [(289, 'keybd_event', 'KEYBD_EVENT'), (299, 'mouse_event', 'MOUSE_EVENT')]
with open(os.path.join(out_dir, 'exp_all.h'), 'w') as f:
    f.write('/* erzeugt von tools/mkexp.py */\n')
    for m in MODS:
        f.write('static const struct ex __far t_%s[] = {\n' % m)
        for o, n, x in sorted(out[m]):
            f.write('    X(%d, %s),\n' % (o, n))
        f.write('    { 0, 0 }\n};\n')
    # Namen je Modul (GetProcAddress mit Namen): Laenge, Name, Ordinalzahl;
    # dazu die Konstanten/Daten aus exp_find (__AHINCR, THHOOK ...), die
    # keine C-Funktion haben
    KCONST = (113, 114, 173, 174, 178, 179, 181, 182, 183, 190, 193, 194, 195, 332)
    nam = dict((m, list(out[m])) for m in MODS)
    for c, l in ords.items():
        for m, o, x in l:
            if m == 'KERNEL' and o in KCONST:
                nam[m].append((o, x, x))
    for m in MODS:
        f.write('static const unsigned char __far n_%s[] = {\n' % m)
        for o, n, x in sorted(nam[m]):
            b = x.upper().encode()
            f.write('    %d, %s, %d, %d,\n' % (len(b), ', '.join(str(c) for c in b), o & 255, o >> 8))
        f.write('    0\n};\n')
    f.write('static const unsigned char __far * const __far modnam[] = {\n')
    for m in MODS:
        f.write('    n_%s,\n' % m)
    f.write('};\n')
    # Modulnamen fern (DGROUP der GUI ist voll)
    for m in MODS:
        f.write('static const char __far m_%s[] = "%s";\n' % (m, m))
    # n = Zahl der Eintraege (exp_find sucht binaer, Tabellen sind sortiert)
    f.write('static const struct { const char __far *name; const struct ex __far *t; WORD n; } __far modtab[] = {\n')
    for m in MODS:
        f.write('    { m_%s, t_%s, %d },\n' % (m, m, len(out[m])))
    f.write('    { 0, 0, 0 }\n};\n')
hdr = open(os.path.join(gui, 'gui.h'), encoding='latin-1').read()
with open(os.path.join(out_dir, 'expproto.h'), 'w') as f:
    f.write('/* erzeugt von tools/mkexp.py */\n')
    for n in names:
        if n not in miss and not re.search(r'APIC?\s+' + n + r'\s*\(', hdr):
            f.write('void %s %s(%s);\n' % (conv[n], n, 'int, ...' if conv[n] == 'APIC' else 'void'))
if miss:
    print('ohne Ordinalzahl:', ' '.join(miss))
print('Exporte: ' + ', '.join('%s %d' % (m, len(out[m])) for m in MODS))
