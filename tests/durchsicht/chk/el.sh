# SPDX-License-Identifier: GPL-2.0-or-later
# el.sh NAME : CHKDSK ext3, CONVERT ext2 -> FAT16 und FAT32 -> ext2
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}
[ -d w2 ] || python3 "$T/mkhx.py" || exit 1       # Inhalt der Platten
[ -f e.img ] || python3 "$T/mke.py" || exit 1
cp --sparse=always e.img e_$v.img
KEYS=${KEYS-j} CFG='1i IFS=EXT.IFS\r' bash "$D/ft.sh" el$v $BAUM/build/atdos-hd.img "$T/e.cmd" 300 -drive file=e_$v.img,format=raw,if=ide,index=1
for f in E1 E2 D1 D2 F1 F2; do echo "-- $f"; zeig r_el$v/o/$f.TXT | grep -v "Arbeitssp\|verfügbar\|jeder Zu\|insgesamt\|Prozent" | tail -14; done
for i in 0 1 2; do python3 -I "$D/part.py" e_$v.img $i y_$v.img; fsck.fat -n y_$v.img 2>&1 | tail -2; e2fsck -fn y_$v.img 2>&1 | tail -12; done
