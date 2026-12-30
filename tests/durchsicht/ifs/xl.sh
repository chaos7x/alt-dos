# SPDX-License-Identifier: GPL-2.0-or-later
# xl.sh NAME : exFAT mit einer 5-GB-Datei; nur mit einem Bau aus
# EXFAT_RW=1 ./build.sh sinnvoll (sonst nur lesend)
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}
[ -f x.img ] || python3 "$T/mkx.py" || exit 1
cp --sparse=always x.img x_$v.img
CFG='1i IFS=EXFAT.IFS\r' bash "$D/ft.sh" x$v $BAUM/build/atdos-hd.img "$T/x.cmd" 200 -drive file=x_$v.img,format=raw,if=ide,index=1
for f in D0 D1 X4 X5 X6 D2; do echo "-- $f"; zeig r_x$v/o/$f.TXT; done
dd if=x_$v.img of=xp_$v.img bs=1M skip=1 count=6144 conv=sparse status=none; fsck.exfat -n xp_$v.img
