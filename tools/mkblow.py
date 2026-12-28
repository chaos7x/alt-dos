#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Anfangswerte von Blowfish (P, S0..S3): die Nachkommastellen von Pi in
Hexadezimal, 1042 Doppelworte. Ausgabe als NASM-Tabelle fuer
apps/blow386.asm (build.sh legt sie nach build/blowpi.inc)."""
N = 18 + 4 * 256
BITS = N * 32 + 64


def atan_inv(x):                        # arctan(1/x) als Festkommazahl
    t = s = (1 << BITS) // x
    n, v = 3, -1
    while t:
        t //= x * x
        s += v * (t // n)
        n, v = n + 2, -v
    return s


pi = 4 * (4 * atan_inv(5) - atan_inv(239))      # Machin
f = (pi & ((1 << BITS) - 1)) >> 64
w = [(f >> (32 * (N - 1 - i))) & 0xFFFFFFFF for i in range(N)]
assert w[0] == 0x243F6A88 and w[17] == 0x8979FB1B and w[18] == 0xD1310BA6 and w[-1] == 0x3AC372E6
print("; erzeugt von tools/mkblow.py")
for i in range(0, N, 6):
    print("        dd " + ", ".join("0x%08X" % v for v in w[i:i + 6]))
