#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
wrapcheck.py - Spruenge ueber die 64-KB-Grenze eines Codesegments finden,
die QEMU 8.2 (TCG) falsch ausfuehrt.

Watcom springt in grossen Objekten gern in den gemeinsamen Schluss einer
weit entfernten Funktion; der 16-Bit-Sprung laeuft dabei ueber Offset
0/10000h um (IP wird gekuerzt - so macht es jede x86-CPU). QEMU 8.2
(target/i386 gen_jmp_rel) kuerzt den neuen EIP aber nicht, wenn das
ungekuerzte Ziel auf derselben 4-KB-Seite liegt wie der Sprung, und landet
dann irgendwo (gefunden 01.12.2026: v86_exc sprang mitten in v86_destroy,
Kernel-Panik beim Ende einer DOS-Box). Echte Hardware, 86Box und KVM sind
nicht betroffen - getestet wird aber laufend in QEMU.

Gefaehrlich ist ein Sprung nur, wenn Quelle und ungekuerztes Ziel auf
derselben Seite liegen; das haengt von der Lage des Segments ab. Das
Programm gibt je Codegruppe aus, um wie viele Byte (Vielfache von 16) die
Gruppe nach hinten rutschen muss, damit kein Sprung mehr gefaehrlich ist.

Aufruf: wrapcheck.py kernel.map wdis-Befehl Gruppe=Objekt[,Objekt...] ...
Ausgabe: je Gruppe "Gruppe Verschiebung Anzahl"
"""
import re
import subprocess
import sys

JMP = re.compile(r'^([0-9A-F]{4,5})\s+((?:[0-9A-F]{2}[ \t])+)\s*(j\w+|call|loop\w*)\s+(\S+)')
LBL = re.compile(r'^([0-9A-F]{4,5})\s+(\S+):\s*$')


def read_map(mapf):
    """Basis der Codegruppen und Adresse jedes Symbols (Offset in der Gruppe)."""
    g, sym = {}, {}
    for l in open(mapf):
        f = l.split()
        if len(f) == 3 and f[0].startswith('CGROUP') and ':' in f[1]:
            s, o = f[1].split(':')
            g[f[0]] = (int(s, 16), int(o, 16))
        elif len(f) == 2 and re.match(r'^[0-9a-f]{4}:[0-9a-f]{4}[*+]?$', f[0]):
            s, o = f[0].rstrip('*+').split(':')
            sym[f[1]] = (int(s, 16), int(o, 16))
    return g, sym


def jumps(obj):
    out = subprocess.run(['wdis', obj], capture_output=True, text=True).stdout
    seg = None
    labels = {}
    js = []
    for l in out.splitlines():
        if l.startswith('Segment:'):
            seg = l.split()[1]
            continue
        m = LBL.match(l)
        if m:
            labels[(seg, m.group(2))] = int(m.group(1), 16)
            continue
        m = JMP.match(l)
        if m:
            a = int(m.group(1), 16)
            n = len(m.group(2).split())
            op = m.group(2).split()[0]
            if n < 3 and op not in ('0F',):      # rel8: nie ueber die Grenze
                continue
            js.append((seg, a, a + n, m.group(4)))
    res = []
    for seg, a, nxt, t in js:
        if t.startswith('0x'):
            v = int(t, 16)
            if v >= 0x80000000:
                v -= 0x100000000
        elif (seg, t) in labels:
            v = labels[(seg, t)]
        else:
            continue                              # extern: Fixup des Linkers
        d = ((v - nxt + 0x8000) & 0xFFFF) - 0x8000
        res.append((seg, nxt, d))
    return res, labels


def main():
    mapf = sys.argv[1]
    base, sym = read_map(mapf)
    # Box-Code (CGROUP3, CGROUP6) steht nicht im Abbild (BOXCODE.BIN) und
    # wird an eine Seitengrenze geladen; was dahinter liegt, rueckt auf
    lin = {k: 0x10000 + s * 16 + o for k, (s, o) in base.items()}
    cut = lin['CGROUP4'] - lin['CGROUP3']
    for k in lin:
        if k in ('CGROUP3', 'CGROUP6'):
            lin[k] = 0
        elif k not in ('CGROUP', 'CGROUP2'):
            lin[k] -= cut
    for a in sys.argv[2:]:
        g, objs = a.split('=')
        gs, go = base[g]
        b = lin[g]
        alljs = []
        for o in objs.split(','):
            js, labels = jumps(o)
            off = None
            for (seg, name), v in labels.items():
                if seg.startswith('KTEXT') and name in sym and sym[name][0] == gs:
                    off = sym[name][1] - v
                    break
            if off is None:
                # ohne oeffentliches Symbol im Codesegment: nur kleine
                # Stuecke (Rest liegt in ITEXT) - die laufen nie ueber 64 KB
                if any(seg.startswith('KTEXT') and not 0 <= nxt + d < 0x10000
                       for seg, nxt, d in js):
                    sys.exit('wrapcheck: keine Lage fuer ' + o)
                continue
            for seg, nxt, d in js:
                if seg.startswith('KTEXT'):
                    alljs.append((off + nxt, d))
        shift = 0
        while True:
            bad = 0
            for nxt, d in alljs:
                t = nxt + d
                if 0 <= t < 0x10000:
                    continue
                if ((b + shift + nxt) >> 12) == ((b + shift + t) >> 12):
                    bad += 1
            if not bad or shift >= 4096:
                break
            shift += 16
        nwrap = sum(1 for nxt, d in alljs if not 0 <= nxt + d < 0x10000)
        print('%s %d %d' % (g, shift, nwrap))


if __name__ == '__main__':
    main()
