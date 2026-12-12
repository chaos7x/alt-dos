# SPDX-License-Identifier: GPL-2.0-or-later
"""Stichproben von SET PROFILE=ON (P:\\PROFILE, je 4 Byte CS, IP; aelteste
zuerst) auswerten: Leerlauf je 2 s und die haeufigsten Stellen.

    python3 tools/profsym.py PROFILE.BIN [von bis] [--gui build/gui.map]

GUI.EXE: LDT-Index (Selektor >> 3) - 1 = Segmentnummer der Map
(Segment 1 ist DGROUP), angezeigt das naechste globale Symbol davor -
statische Funktionen stehen nicht in der Map, dort mit wdis nachsehen
(GETBITMAPBITS kann fast_row sein). Kernel und andere Programme roh als
CS:IP (Kernel: build/kernel.map, KCODE 0008 = CGROUP).
0008:idle_wait (HLT) = Leerlauf, meist Warten auf die Platte."""
import re, struct, sys, bisect, collections

def main():
    a = [x for x in sys.argv[1:] if not x.startswith('--')]
    gmap = 'build/gui.map'
    if '--gui' in sys.argv:
        gmap = sys.argv[sys.argv.index('--gui') + 1]
        a.remove(gmap)
    d = open(a[0], 'rb').read()
    s = [struct.unpack('<HH', d[i:i + 4]) for i in range(0, len(d) - 3, 4)]
    idle = None
    km = open('build/kernel.map').read()
    m = re.search(r'^0000:([0-9a-f]{4})\S*\s+idle_wait_', km, re.M)
    if m:
        idle = int(m.group(1), 16)
    busy = lambda cs, ip: not (cs == 8 and idle is not None and idle <= ip < idle + 8)
    print('beschaeftigt je 2 s:', [sum(busy(*x) for x in s[k:k + 200])
                                   for k in range(0, len(s), 200)])
    lo, hi = (int(a[1]), int(a[2])) if len(a) > 2 else (0, len(s))
    syms = collections.defaultdict(list)
    try:
        for sg, of, nm in re.findall(r'^([0-9a-f]{4}):([0-9a-f]{4})[+*]?\s+(\S+)',
                                     open(gmap).read(), re.M):
            syms[int(sg, 16)].append((int(of, 16), nm))
    except OSError:
        pass
    for k in syms:
        syms[k].sort()
    c = collections.Counter()
    for cs, ip in s[lo:hi]:
        if not busy(cs, ip):
            c['(Leerlauf)'] += 1
        elif cs & 4 and syms.get((cs >> 3) - 1):
            t = syms[(cs >> 3) - 1]
            i = bisect.bisect_right([o for o, _ in t], ip) - 1
            c['GUI ' + (t[i][1] if i >= 0 else '?')] += 1
        else:
            c['%04x:%04x' % (cs, ip & 0xFFF0)] += 1
    for k, v in c.most_common(30):
        if v:
            print('%5d %s' % (v, k))

main()
