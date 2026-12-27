#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""OS/2-1.x-Schicht (docs/OS2-1X.md): Konstanten in der Eintragstabelle.

    neconst.py MODUL os2/ordinals.txt datei.dll

wlink kann keine Konstanten exportieren (DOSHUGESHIFT, DOSHUGEINCR: der
Lader setzt den Wert selbst ein, kernel/neload.c ENT_CONST). Die DLL
exportiert dafuer Platzhalter; hier werden sie zu Eintraegen der Art FEh.
"""
import sys


def main():
    mod, ordf, dll = sys.argv[1:4]
    con = {}
    for z in open(ordf, encoding='utf-8'):
        w = z.split('#', 1)[0].split()
        if len(w) == 4 and w[0] == mod and w[3][0] == '=':
            con[int(w[1])] = int(w[3][1:])
    if not con:
        return
    b = bytearray(open(dll, 'rb').read())

    def w16(o):
        return b[o] | b[o + 1] << 8

    ne = w16(0x3C)
    et, el = ne + w16(ne + 4), w16(ne + 6)
    nr = w16(ne + 0x2C) | w16(ne + 0x2E) << 16      # Namen, nicht resident
    nl = w16(ne + 0x20)
    if nr != et + el:
        sys.exit('neconst: %s: Namen liegen nicht hinter den Eintraegen' % dll)
    ents, i, o = {}, et, 1                          # Ordinalzahl -> (Art, Bytes)
    while b[i]:
        n, t = b[i], b[i + 1]
        i += 2
        for _ in range(n):
            if t:
                sz = 6 if t == 0xFF else 3
                ents[o] = (t, bytes(b[i:i + sz]))
                i += sz
            o += 1
    for k, v in con.items():
        if k not in ents:
            sys.exit('neconst: %s: Ordinalzahl %d fehlt' % (dll, k))
        ents[k] = (0xFE, bytes([1, v & 255, v >> 8]))
    new, o, top = b'', 1, max(ents)
    while o <= top:
        t = ents[o][0] if o in ents else 0
        n = 1
        while n < 255 and o + n <= top and (ents[o + n][0] if o + n in ents else 0) == t:
            n += 1
        new += bytes([n, t]) + b''.join(ents[k][1] for k in range(o, o + n) if t)
        o += n
    new += b'\0'
    if len(new) > 0xFFFF:
        sys.exit('neconst: %s: Eintragstabelle zu gross' % dll)
    names = bytes(b[nr:nr + nl])
    st, ns, sh = ne + w16(ne + 0x22), w16(ne + 0x1C), w16(ne + 0x32)
    first = min(w16(st + 8 * k) << sh for k in range(ns) if w16(st + 8 * k))
    while et + len(new) + nl > first:                # Segmente einen Sektor weiter
        b[first:first] = bytes(1 << sh)
        first += 1 << sh
        for k in range(ns):
            if w16(st + 8 * k):
                b[st + 8 * k:st + 8 * k + 2] = (w16(st + 8 * k) + 1).to_bytes(2, 'little')
    b[et:first] = (new + names).ljust(first - et, b'\0')
    b[ne + 6:ne + 8] = len(new).to_bytes(2, 'little')
    b[ne + 0x2C:ne + 0x30] = (et + len(new)).to_bytes(4, 'little')
    open(dll, 'wb').write(b)


if __name__ == '__main__':
    main()
