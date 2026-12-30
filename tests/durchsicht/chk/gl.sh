# SPDX-License-Identifier: GPL-2.0-or-later
# gl.sh NAME : CHKDSK, DEFRAG und CONVERT /LFN mit einer 4-GB-Datei
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}
[ -d w2 ] || python3 "$T/mkhx.py" || exit 1       # Inhalt der Platten
[ -f g.img ] || python3 "$T/mkg.py" || exit 1
cp --sparse=always g.img g_$v.img
KEYS=${KEYS-j} bash "$D/ft.sh" gl$v $BAUM/build/atdos-hd.img "$T/g.cmd" 250 -drive file=g_$v.img,format=raw,if=ide,index=1
for f in D1 F1 E0 E1 E2; do echo "-- $f"; zeig r_gl$v/o/$f.TXT | grep -v "Arbeitssp\|verfügbar\|jeder Zu\|insgesamt\|Prozent" | tail -9; done
