# SPDX-License-Identifier: GPL-2.0-or-later
# hl.sh NAME : CHKDSK HPFS (Schadliste, falsche Groessen), CONVERT mit defekten Clustern
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}
[ -f h.img ] || python3 "$T/mkhx.py" || exit 1
cp --sparse=always h.img h_$v.img
KEYS=${KEYS-j} CFG='1i IFS=HPFS.IFS\r' bash "$D/ft.sh" hl$v $BAUM/build/atdos-hd.img "$T/h.cmd" 300 -drive file=h_$v.img,format=raw,if=ide,index=1
for f in D0 D1 D2 F1 E1 E2 G1 G2; do echo "-- $f"; zeig r_hl$v/o/$f.TXT | grep -v "Arbeitssp\|verfügbar\|jeder Zu\|insgesamt\|Prozent" | tail -14; done
for o in 63 41023 81983 122943; do echo "== hpfsck $o"; python3 -I "$QUELL/tools/hpfsck.py" h_$v.img --offset $o | tail -8; done
