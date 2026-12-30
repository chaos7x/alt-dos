# SPDX-License-Identifier: GPL-2.0-or-later
# wl.sh NAME : CHKDSK und FORMAT auf Platten mit Lese- und Schreibfehlern
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}
[ -f w.img ] || python3 "$T/mkw.py" || exit 1
cp --sparse=always w.img w_$v.img
KEYS=${KEYS-j} CFG='1i IFS=HPFS.IFS\r\nIFS=EXT.IFS\r' bash "$D/ft.sh" wl$v $BAUM/build/atdos-hd.img "$T/w.cmd" 200 -drive if=ide,index=1,format=raw,file.driver=blkdebug,file.config=$PWD/w.cfg,file.image.filename=$PWD/w_$v.img
for f in D1 E1 F1 G1; do echo "-- $f"; zeig r_wl$v/o/$f.TXT | grep -v "Arbeitssp\|verfügbar\|jeder Zu\|insgesamt\|Prozent" | tail -9; done
for i in 0 1; do python3 -I "$D/part.py" w_$v.img $i zz_$v.img; fsck.fat -n zz_$v.img | tail -5; done
