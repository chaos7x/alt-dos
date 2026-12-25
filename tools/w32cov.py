#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Abdeckung der Win32-API (Win32s, docs/WIN32S.md)

    w32cov.py [-d DLL] [-v] PROGRAMM.EXE ...

Zaehlt die Importe von 32-Bit-Programmen gegen das, was es gibt: Exporte
von build/kernel32.dll und die Tabelle in gui/w32api.c. Liest nur die
Importtabellen. -v nennt, was fehlt, -d beschraenkt auf eine DLL.
"""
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


def vorhanden():
    da = {('KERNEL32', n) for n in PE('build/kernel32.dll').exports()}
    dll = ''
    for l in open('gui/w32api.c', encoding='utf-8'):
        if m := re.match(r'\s*D\("(\w+)"\)', l):
            dll = m[1]
        elif m := re.match(r'\s*F\("(\w+)"', l):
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
