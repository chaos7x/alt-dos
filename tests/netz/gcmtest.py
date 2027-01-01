#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# gcmtest.py DATEI: Ausgabe von gcmtest.c gegen python3-cryptography (OpenSSL)
import re, sys, hashlib
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
L = [0, 1, 15, 16, 17, 31, 32, 33, 64, 255, 4096, 4111, 16384, 16400]
key = bytes((i * 11 + 3) & 255 for i in range(32))
iv = bytes((0xF0 + i) & 255 for i in range(12))
soll = []
for kl in (16, 32):
    for i, n in enumerate(L):
        d = bytes((k * 7 + (k >> 8) + i) & 255 for k in range(n + 32))
        c = AESGCM(key[:kl]).encrypt(iv, d[32:], d[:32])
        m = AESGCM(key[:kl]).encrypt(iv, b'', d)
        soll.append(hashlib.sha256(d[:32] + c[:-16]).hexdigest()[:16] + c[-16:].hex() + ' ' + m.hex())
ist = [z.strip() for z in open(sys.argv[1], encoding='cp437') if re.match(r'[0-9a-f]{48}( OPEN)? [0-9a-f]{32}', z)]
f = sum(a != b for a, b in zip(ist, soll)) + abs(len(ist) - len(soll))
print('%d Zeilen, %d Fehler' % (len(ist), f))
sys.exit(f != 0)
