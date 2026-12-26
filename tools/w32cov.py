#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Abdeckung der Win32-API (Win32s, docs/WIN32S.md)

    w32cov.py [-d DLL] [-v] PROGRAMM.EXE ...

Zaehlt die Importe von 32-Bit-Programmen gegen das, was es gibt: Exporte
von build/kernel32.dll, crtdll.dll und comctl32.dll, die Liste in gui/w32sig.h und die Tabellen in
gui/w32*.c. Liest nur die
Importtabellen. -v nennt, was fehlt, -d beschraenkt auf eine DLL.
"""
import glob
import re
import struct
import sys


class PE:
    def __init__(self, path):
        d = self.d = open(path, 'rb').read()
        p = struct.unpack_from('<I', d, 60)[0] if d[:2] == b'MZ' else 0
        if d[p:p + 4] != b'PE\0\0':
            raise ValueError(path + ': kein PE')
        n, opt = struct.unpack_from('<H', d, p + 6)[0], struct.unpack_from('<H', d, p + 20)[0]
        self.base = struct.unpack_from('<I', d, p + 52)[0]
        self.dirs = [struct.unpack_from('<II', d, p + 120 + 8 * i) for i in range(16)]
        self.sec = [struct.unpack_from('<IIII', d, p + 24 + opt + 40 * i + 8) for i in range(n)]

    def off(self, rva):
        for vs, va, rs, fp in self.sec:
            if va <= rva < va + max(vs, rs):
                return rva - va + fp
        return rva

    def u4(self, rva):
        return struct.unpack_from('<I', self.d, self.off(rva))[0]

    def text(self, rva):
        o = self.off(rva)
        return self.d[o:self.d.index(b'\0', o)].decode('latin-1')

    def imports(self):
        """-> [(DLL, Name oder #Nummer)]"""
        p, out = self.dirs[1][0], []
        while p and self.u4(p + 12):
            dll = self.text(self.u4(p + 12)).upper().removesuffix('.DLL')
            t = self.u4(p) or self.u4(p + 16)
            while (v := self.u4(t)):
                out.append((dll, '#%d' % (v & 0xFFFF) if v >> 31 else self.text(v + 2)))
                t += 4
            p += 20
        return out

    def exports(self):
        p = self.dirs[0][0]
        return {self.text(self.u4(self.u4(p + 32) + 4 * i)) for i in range(self.u4(p + 24))} if p else set()

    def ordinals(self):
        p = self.dirs[0][0]
        return [self.u4(p + 16) + i for i in range(self.u4(p + 20)) if self.u4(self.u4(p + 28) + 4 * i)]


def vorhanden():
    k32 = PE('build/kernel32.dll').exports()
    da = {('KERNEL32', n) for n in k32}
    for d in ('CRTDLL', 'COMCTL32', 'OLE32', 'VERSION', 'OLEAUT32', 'OLEDLG', 'WSOCK32'):
        da |= {(d, n) for n in PE('build/%s.dll' % d.lower()).exports()}
    da |= {('COMCTL32', '#' + n) for n in re.findall(r'^export \w+\.(\d+)=', open('build/cc.lnk').read(), re.M)}
    for d in ('OLEAUT32', 'OLEDLG', 'WSOCK32'):                # Programme binden sie ueber Nummern
        da |= {(d, '#%d' % n) for n in PE('build/%s.dll' % d.lower()).ordinals()}
    # win32/k32user.c: USER32-Funktionen, die KERNEL32.DLL selbst rechnet
    for n in k32:
        if n.startswith(('LZ', 'CopyLZ', 'GetExpanded')):
            da.add(('LZ32', n))
        if n.startswith('SH'):
            da.add(('SHELL32', n))
    for m in re.finditer(r'\bWINAPIV? (\w+)\(', open('win32/k32user.c', encoding='utf-8').read()):
        if m[1] in k32:
            da.add(('USER32', m[1]))
    # win32/k32w95.c, k32lazy.c: Funktionen anderer DLLs; der Lader nimmt sie fuer jede
    t = open('win32/k32w95.c', encoding='utf-8').read() + open('win32/k32lazy.c', encoding='utf-8').read()
    for m in re.finditer(r'^(?:LAZY\d+\(|NOWIDE\(\w+, -?\w+, |K32 .*\bWINAPIV? )(\w+)', t, re.M):
        da |= {(d, m[1]) for d in ('USER32', 'GDI32', 'SHELL32', 'ADVAPI32')}
    for f in ['gui/w32sig.h'] + sorted(glob.glob('gui/w32*.c')):
        dll = {'w32user': 'USER32', 'w32msg': 'USER32', 'w32gdi': 'GDI32'}.get(f[4:-2], '')
        for l in open(f, encoding='utf-8'):
            if m := re.search(r'^(?:static )?const struct w32imp __far w32_(\w*)tab\b', l):
                dll = {"": "KERNEL32", "dlg": "COMDLG32", 'adv': 'ADVAPI32',
                       'dde': 'USER32', 'u95': 'USER32', 'g95': 'GDI32', 'shl': 'SHELL32', 'mm': 'WINMM', 'mpr': 'MPR', 'spl': 'WINSPOOL.DRV'}.get(m[1], dll)
            if m := re.match(r'\s*[LD]\("(\w+)"\)', l):
                dll = m[1]
            elif m := re.match(r'\s*[XF]\("(\w+)"', l):
                da.add((dll, m[1]))
    return da


if __name__ == '__main__':
    arg, nur, viel = sys.argv[1:], None, False
    while arg and arg[0].startswith('-'):
        if arg[0] == '-v':
            viel = True
            arg = arg[1:]
        else:
            nur = arg[1].upper()
            arg = arg[2:]
    if not arg:
        sys.exit(__doc__)
    da, alle = vorhanden(), set()
    for f in arg:
        i = {x for x in PE(f).imports() if nur in (None, x[0])}
        alle |= i
        print('%-24s %4d von %4d' % (f.split('/')[-1], len(i & da), len(i)))
    for d in sorted({x[0] for x in alle}):
        i = {x for x in alle if x[0] == d}
        print('  %-22s %4d von %4d' % (d, len(i & da), len(i)))
        if viel and i - da:
            print('      ' + ' '.join(sorted(x[1] for x in i - da)))
