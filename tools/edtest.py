#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Ausgabe von tools/edtest.c mit Python (cryptography) nachrechnen."""
import sys
from cryptography.hazmat.primitives.asymmetric import ed25519, x25519
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat
R = (Encoding.Raw, PublicFormat.Raw)
n = f = 0
for l in sys.stdin:
    if '|' not in l:
        print(l.strip()); f += 1; continue
    s, m, pk, sig, x = map(bytes.fromhex, l.strip().split('|'))
    k = ed25519.Ed25519PrivateKey.from_private_bytes(s)
    n += 1
    if k.public_key().public_bytes(*R) != pk or k.sign(m) != sig or \
       x25519.X25519PrivateKey.from_private_bytes(s).public_key().public_bytes(*R) != x:
        print('falsch:', l[:64]); f += 1
print(n, 'geprueft,', f, 'Fehler')
sys.exit(f != 0)
