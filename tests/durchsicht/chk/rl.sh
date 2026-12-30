# SPDX-License-Identifier: GPL-2.0-or-later
# rl.sh NAME : CONVERT /GROW, FAT16 <-> FAT32, /LFN, DEFRAG, UNDELETE auf acht Laufwerken
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}
[ -d w2 ] || python3 "$T/mkhx.py" || exit 1       # Inhalt der Platten
[ -f r1.img ] || python3 "$T/mkr.py" || exit 1
cp --sparse=always r1.img r1_$v.img; cp --sparse=always r2.img r2_$v.img
KEYS=${KEYS-j} CFG='1i IFS=HPFS.IFS\r\nIFS=EXT.IFS\r' bash "$D/ft.sh" rl$v $BAUM/build/atdos-hd.img "$T/r.cmd" 400 -drive file=r1_$v.img,format=raw,if=ide,index=1 -drive file=r2_$v.img,format=raw,if=ide,index=2
for f in D1 D2 E1 E2 E3 E4 F0 F1 F2 F3 F4 F5 G1 D3 H1 H2 I1 I2 J1 J2 J3; do echo "-- $f"; zeig r_rl$v/o/$f.TXT | grep -v "Arbeitssp\|verfügbar\|jeder Zu\|insgesamt\|Prozent" | tail -7; done
