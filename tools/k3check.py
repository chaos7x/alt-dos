#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Pruefung beim Bauen: wer ruft in den Box-Code (KTEXT3 v86.c, KTEXT6 DEM u. a.)?

Seit 21.12.2026 liegt der Box-Code nur bei Bedarf im Speicher
(docs/BOXCODE-BEDARF.md, kernel/boxcode.c), seit 6.8 mit KTEXT6. Ohne Box
darf ihn niemand rufen. Dieses Skript liest die Segment-Relokationen der
Kernel-EXE (vor dem Eintragen der Selektoren) und die Map:

- Ziele, die auch ohne Box gerufen wuerden (v86_tick, dpmi_trap, v86_poll,
  v86_key, v86_fgbox, v86_idle), duerfen nur aus den Weichen in
  boxcode.c kommen.
- Alle anderen Ziele muessen in der Liste BOX stehen (Wege, die es nur
  mit einer Box gibt). Ein neuer Einsprung in v86.c oder ein Modul aus
  K6MODS bricht den Bau ab, bis er hier eingeordnet ist.
- Aufrufe zwischen KTEXT3 und KTEXT6 sind frei: beide kommen und gehen
  zusammen.

Aufruf: k3check.py kernel.exe kernel.map
"""
import struct
import sys

GUARDED = {'v86_tick_', 'dpmi_trap_', 'v86_poll_', 'v86_key_',
           'v86_fgbox_', 'v86_idle_'}
GUARDS = {'k3_tick_', 'k3_trap_', 'k3_poll_', 'k3_key_', 'k3_fgbox_', 'k3_boxses_'}
# nur mit Box: Box-Start (boxld.c), Ende (task_end), Box-Module (vdd.c,
# dort hinter k3_on), DEM, PROCFS (nur Tasks mit v86), Fehler aus V86
BOX = {'v86_exc_', 'v86_create_', 'v86_disk_', 'v86_copy_', 'v86_destroy_',
       'v86_start_', 'v86_park_', 'v86_replay_', 'v86_xfer_', 'v86_vsvc_',
       'v86_noshare_', 'v86_pfs_',
       # KTEXT6: Box-Start (load_program nach k3_load), geparkte Box
       # (box_reuse), Codepage (BOX_READ aus der Box)
       'load_dos_', 'load_mdos_', 'load_img_', 'dos_line_', 'box_same_',
       'box_cp_',
       # Grafik im Fenster (vio.c, nur Sitzung mit Rohgrafik = laufende Box)
       'vga_gwin_'}


def main():
    d = open(sys.argv[1], 'rb').read()
    nrel, hdr, relo = (struct.unpack('<H', d[6:8])[0],
                       struct.unpack('<H', d[8:10])[0],
                       struct.unpack('<H', d[0x18:0x1A])[0])
    grp, syms = {}, []
    for l in open(sys.argv[2]):
        f = l.split()
        if len(f) == 3 and f[0].startswith('CGROUP') and ':' in f[1]:
            s, o = f[1].split(':')
            grp[f[0]] = (int(s, 16) * 16 + int(o, 16), int(f[2], 16))
        elif len(f) >= 2 and ':' in f[0] and len(f[0]) == 9:
            s, o = f[0].split(':')
            try:
                syms.append((int(s, 16) * 16 + int(o, 16), f[-1]))
            except ValueError:
                pass
    syms.sort()
    c3 = grp.get('CGROUP3')
    if not c3 or not c3[1]:
        return 0
    c6 = grp.get('CGROUP6') or (c3[0] + c3[1], 0)
    segs = {c3[0] >> 4: c3[0]}
    if c6[1]:
        segs[c6[0] >> 4] = c6[0]
    lo, hi = c3[0], c6[0] + c6[1]       # im Abbild hintereinander
    names = {a: n for a, n in syms if lo <= a < hi}

    def owner(a):                       # naechstes Symbol davor
        best = '?'
        for sa, n in syms:
            if sa > a:
                break
            best = n
        return best

    img = hdr * 16
    bad = []
    seen = set()
    for i in range(nrel):
        o, s = struct.unpack('<HH', d[relo + 4 * i:relo + 4 * i + 4])
        at = s * 16 + o                 # Stelle im Abbild (ohne Kopf)
        v = struct.unpack('<H', d[img + at:img + at + 2])[0]
        if v not in segs or lo <= at < hi:
            continue                    # nicht in den Box-Code / von innen
        off = struct.unpack('<H', d[img + at - 2:img + at])[0]
        tgt = names.get(segs[v] + off, '%04Xh' % off)
        who = owner(at)
        seen.add((tgt, who))
        if tgt in GUARDED:
            if who not in GUARDS:
                bad.append('%s ruft %s ohne Weiche (boxcode.c k3_*)' % (who, tgt))
        elif tgt not in BOX:
            bad.append('%s ruft %s: neuer Einsprung in den Box-Code - in '
                       'tools/k3check.py einordnen (nur mit Box?)' % (who, tgt))
    if bad:
        print('FEHLER: Aufrufe in den Box-Code (docs/BOXCODE-BEDARF.md):')
        for b in sorted(set(bad)):
            print('  ' + b)
        return 1
    if '-v' in sys.argv:
        for t, w in sorted(seen):
            print('  %-14s <- %s' % (t, w))
    return 0


if __name__ == '__main__':
    sys.exit(main())
