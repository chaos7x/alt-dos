#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
mknative.py - eigene Schnittstelle der Oberflaeche (docs/GUI-NATIV.md)

Liest gui/native.txt (je Zeile ein Kernfunktionsname, Nummer = Reihenfolge,
nur hinten anhaengen; eine Zeile "# @FEST Pruefsumme" haelt fest, was bis
dorthin freigegeben ist - Nummern, Wortzahlen, Zeiger) und sucht den Prototyp "... API Name(...)" in gui/*.c.
Daraus die Wortzahl (Pascal: WORD/short/Handle/BYTE 1, DWORD/LONG/Zeiger 2)
und die Lage der Zeiger (deren Selektor muss beim Aufruf im gemeinsamen
Segment liegen).

Ausgabe in Zielverzeichnis:
  guinat.h   GA_Name (Nummer), GA_NW_Name (Worte) - fuer Server und Kunden
  gnatab.c   Tabelle der Funktionen fuer den Server (eigene Uebersetzungs-
             einheit: Funktionen als void __far __pascal NAME(void))

Aufruf: mknative.py gui/native.txt gui Zielverzeichnis
"""
import glob
import re
import sys
import zlib


def load_protos(src):
    text = ''
    for f in sorted(glob.glob(src + '/*.c')):
        text += open(f, encoding='latin-1').read() + '\n'
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    return text


def args_of(text, name):
    m = re.search(r'\bAPI\s+' + name + r'\s*\(([^)]*)\)', text)
    if not m:
        return None
    a = m.group(1).strip()
    if a in ('', 'void'):
        return []
    return [x.strip() for x in a.split(',')]


def classify(arg):
    """-> (Worte, Zeiger?)"""
    t = re.sub(r'\s*\b\w+$', '', arg).strip() or arg   # Name weg, Typ bleibt
    if t == 'LPVOID':                       # durchgereicht (lpCreateParams)
        return 2, False
    if '*' in arg or re.match(r'(const\s+)?LP\w+', t):
        return 2, True
    if re.match(r'(const\s+)?(unsigned\s+)?(DWORD|LONG|long|WNDPROC|FARPROC)\b', t):
        return 2, False
    return 1, False


def main():
    names = []
    fest = []                           # (Anzahl Namen, Pruefsumme)
    for l in open(sys.argv[1]):
        m = re.match(r'#\s*@FEST\s+(\w+)', l)
        if m:
            fest.append((len(names), m.group(1)))
        l = l.split('#')[0].strip()
        if l:
            names.append(l)
    text = load_protos(sys.argv[2])
    out = sys.argv[3]
    hdr = ['/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */',
           '/* erzeugt von tools/mknative.py aus gui/native.txt - nicht aendern */',
           '#ifndef GUINAT_H', '#define GUINAT_H']
    tab = ['/* erzeugt von tools/mknative.py aus gui/native.txt - nicht aendern */',
           '/* SPDX-License-Identifier: GPL-2.0-or-later */', '']
    ents = []
    bad = []
    sig = []
    for i, n in enumerate(names, 1):
        a = args_of(text, n)
        if a is None:
            bad.append(n)
            continue
        nw = 0
        pm = 0
        for x in a:
            w, p = classify(x)
            if p:
                pm |= 1 << nw                     # Wort mit dem Selektor
            nw += w
        if nw > 15:
            # CreateFont & Co.: Zeigermaske hat 16 Bit, Worte bis 31 erlaubt
            pass
        hdr.append('#define GA_%s %d' % (n, i))
        hdr.append('#define GA_NW_%s %d' % (n, nw))
        tab.append('extern void __far __pascal %s(void);' % n.upper())
        sig.append('%d %s %d %04X' % (i, n, nw, pm & 0xFFFF))
        ents.append('    { %s, %d, 0x%04X },' % (n.upper(), nw, pm & 0xFFFF))
    if bad:
        sys.exit('mknative: kein Prototyp "API Name(" fuer ' + ', '.join(bad))
    for n, want in fest:
        have = '%08X' % zlib.crc32('\n'.join(sig[:n]).encode())
        if have != want.upper():
            sys.exit('mknative: die ersten %d Funktionen sind freigegeben und '
                     'haben sich geaendert (%s statt %s) - fertige Programme '
                     'riefen die falsche; nur hinten anhaengen' % (n, have, want))
    hdr.append('#define GA_COUNT %d' % len(names))
    hdr.append('#endif')
    tab.append('')
    tab.append('struct gnat { void (__far __pascal *f)(void); unsigned char nw; unsigned short pm; };')
    tab.append('const struct gnat __far gnat[] = {')
    tab.append('    { 0, 0, 0 },')
    tab += ents
    tab.append('};')
    tab.append('const unsigned gnat_n = %d;' % len(names))
    open(out + '/guinat.h', 'w').write('\n'.join(hdr) + '\n')
    open(out + '/gnatab.c', 'w').write('\n'.join(tab) + '\n')


if __name__ == '__main__':
    main()
