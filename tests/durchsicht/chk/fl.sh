# SPDX-License-Identifier: GPL-2.0-or-later
# fl.sh NAME : CHKDSK auf FAT mit Schleifen, kaputten und 30 Ebenen tiefen Ordnern
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}
[ -f f.img ] || python3 "$T/mkf.py" || exit 1
cp --sparse=always f.img f_$v.img
KEYS=${KEYS-n} bash "$D/ft.sh" fl$v $BAUM/build/atdos-hd.img "$T/f.cmd" 200 -drive file=f_$v.img,format=raw,if=ide,index=1
for f in D0 D1 D2 E1 E2 F1 F2; do echo "-- $f"; zeig r_fl$v/o/$f.TXT | grep -v "Arbeitssp\|verfügbar\|jeder Zu\|insgesamt\|Prozent" | tail -14; done
for i in 0 1 2; do python3 -I "$D/part.py" f_$v.img $i x_$v.img; fsck.fat -n x_$v.img | head -8; done
