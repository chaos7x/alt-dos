# SPDX-License-Identifier: GPL-2.0-or-later
# abst.py AUSGABE.raw SOLL.raw KANAELE : Abstand in dB (16 Bit), Versatz bis 40
# Abtastwerte wird gesucht, 1500 am Rand zaehlen nicht (Einschwingen)
import sys
import numpy as np
c = int(sys.argv[3])
a, b = (np.fromfile(f, '<i2').astype(float) for f in sys.argv[1:3])
a, b = (x[:len(x) // c * c].reshape(-1, c) for x in (a, b))
best = -999, 0
for d in range(-40, 41):
    x, y = a[max(0, d):], b[max(0, -d):]
    n = min(len(x), len(y)) - 1500
    if n > 4000:
        x, y = x[1500:n], y[1500:n]
        best = max(best, (10 * np.log10((y ** 2).mean() / max(((x - y) ** 2).mean(), 1e-9)), d))
print('   Abstand %.1f dB, Versatz %d, Laenge %d/%d' % (*best, len(a), len(b)))
