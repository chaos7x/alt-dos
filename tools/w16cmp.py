#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Vergleicht Protokolle der Win16-Vergleichstests (docs/WIN16-TEST.md):
#
#   w16cmp.py SOLL.LOG IST.LOG [...]   je Paar: Soll (Windows 3.1), Ist (AT-DOS)
#   w16cmp.py SOLLDIR ISTDIR           alle R_*.LOG, die in beiden liegen
#
# Zeilen "Schluessel Wert"; "#" = Kommentar; env.* (Bildschirm, Schriften)
# wird nur gegenuebergestellt. tests/win16/abweich.txt nennt gewollte bzw.
# freie Abweichungen ("Schluessel Art Begruendung", Art = gewollt|frei);
# Schluessel duerfen auf * enden. Rueckgabe 1, wenn ungeklaerte Abweichungen
# oder fehlende Faelle bleiben.
#
# Nachrichtenfolgen (R_MSG, Schluessel "*.Seq.<Fall>.<n>"): die Stuecke
# .1, .2 ... werden zu einer Folge "<Fall>" zusammengesetzt. Zeilen
# "Folge:<Muster> Art Begruendung" in abweich.txt nehmen einzelne Eintraege
# ("Fenster:NACHRICHT(Argumente)", z. B. "Folge:*:0009") vor dem Vergleich
# aus beiden Folgen heraus.
import fnmatch, glob, os, re, sys

SEQ = re.compile(r'^(.*\.Seq\..*)\.(\d+)$')

TOP = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
ABW = os.path.join(TOP, 'tests', 'win16', 'abweich.txt')


def read_log(fn):
    d, head = {}, []
    for l in open(fn, encoding='latin-1'):
        l = l.rstrip('\r\n')
        if not l:
            continue
        if l.startswith('#'):
            head.append(l)
            continue
        k, _, v = l.partition(' ')
        m = SEQ.match(k)
        if m:                                   # Stueck einer Folge
            k = m.group(1)
            v = '' if v == '-' else v
            d[k] = (d[k] + ' ' + v).strip() if k in d else v
            continue
        d[k] = v
    return d, head


def read_abw():
    out = []
    if os.path.exists(ABW):
        for l in open(ABW, encoding='utf-8'):
            if l.startswith('#') or not l.strip():
                continue
            w = l.split(None, 2)
            out.append((w[0], w[1], w[2].strip() if len(w) > 2 else ''))
    return out


def find_abw(abw, k):
    for pat, art, why in abw:
        if not pat.startswith('Folge:') and fnmatch.fnmatchcase(k, pat):
            return art, why
    return None


def seq_filter(abw, v):
    pats = [p[6:] for p, _, _ in abw if p.startswith('Folge:')]
    return ' '.join(t for t in v.split()
                    if not any(fnmatch.fnmatchcase(t, q) for q in pats))


def compare(soll, ist, abw):
    s, sh = read_log(soll)
    i, ih = read_log(ist)
    name = os.path.basename(soll)
    print('== %s' % name)
    print('   Soll: %s' % (sh[0][2:] if sh else '?'))
    print('   Ist:  %s' % (ih[0][2:] if ih else '?'))
    if '# Ende' not in ih:
        print('   ACHTUNG: Ist-Protokoll ohne "# Ende" (Abbruch?)')
    same = bad = known = aus = 0
    for k in s:
        if k.startswith('env.'):
            continue
        if k not in i and any(fnmatch.fnmatchcase(k, p) for p in i.get('env.fehlt', '').split()):
            aus += 1                            # Probe hier nicht moeglich
        elif k not in i:
            a = find_abw(abw, k)
            known, bad = (known + 1, bad) if a else (known, bad + 1)
            print('   %-8s %s: Soll %s, fehlt%s' % (a[0] if a else 'FEHLT', k, s[k], ' (%s)' % a[1] if a else ''))
        elif s[k] == i[k]:
            same += 1
        elif '.Seq.' in k and seq_filter(abw, s[k]) == seq_filter(abw, i[k]):
            known += 1                          # nur ausgenommene Eintraege
        else:
            a = find_abw(abw, k)
            if a:
                known += 1
                print('   %-8s %s: Soll %s, Ist %s (%s)' % (a[0], k, s[k], i[k], a[1]))
            else:
                bad += 1
                print('   ANDERS   %s: Soll %s, Ist %s' % (k, s[k], i[k]))
    for k in i:
        if k not in s and not k.startswith('env.'):
            print('   NUR IST  %s %s' % (k, i[k]))
    env = sorted(set(k for k in s if k.startswith('env.')) | set(k for k in i if k.startswith('env.')))
    if env:
        print('   Umgebung (nur zur Ansicht):')
        for k in env:
            print('     %-28s Soll %-10s Ist %s' % (k[4:], s.get(k, '-'), i.get(k, '-')))
    print('   %d gleich, %d gewollt/frei, %d ungeklaert%s' % (same, known, bad,
          ', %d ausgelassen (Schrift fehlt)' % aus if aus else ''))
    return bad


def main(a):
    abw = read_abw()
    pairs = []
    if len(a) == 2 and os.path.isdir(a[0]):
        for f in sorted(glob.glob(os.path.join(a[0], 'R_*.LOG'))):
            g = os.path.join(a[1], os.path.basename(f))
            if os.path.exists(g):
                pairs.append((f, g))
            else:
                print('%s: kein Ist-Protokoll' % os.path.basename(f))
                pairs.append((f, None))
    else:
        pairs = list(zip(a[0::2], a[1::2]))
    bad = 0
    for s, i in pairs:
        if i is None:
            bad += 1
            continue
        bad += compare(s, i, abw)
    print('Summe ungeklaert: %d' % bad)
    return 1 if bad else 0


if __name__ == '__main__':
    if len(sys.argv) < 3:
        print(__doc__ if __doc__ else 'w16cmp.py SOLL IST')
        sys.exit(2)
    sys.exit(main(sys.argv[1:]))
