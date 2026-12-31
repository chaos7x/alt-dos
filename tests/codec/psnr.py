# SPDX-License-Identifier: GPL-2.0-or-later
# zwei rohe Dateien vergleichen: Laenge und Abstand in dB (0 = kein Unterschied)
import sys, math
import numpy as np
a, b = (np.fromfile(f, dtype=np.uint8).astype(np.int32) for f in sys.argv[1:3])
n = min(len(a), len(b))
d = a[:n] - b[:n]
m = float((d * d).mean()) if n else 0
print('Laenge', 'gleich' if len(a) == len(b) else 'ANDERS %d %d' % (len(a), len(b)),
      '- Abstand', 'keiner' if m == 0 else '%.1f dB' % (10 * math.log10(65025 / m)),
      '- groesste Abweichung', int(abs(d).max()) if n else 0)
