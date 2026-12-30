# SPDX-License-Identifier: GPL-2.0-or-later
# hl.sh NAME : HPFS, volle Platte und volle Verzeichnisse in QEMU
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}
[ -f h.img ] || python3 "$T/mkh.py" || exit 1
bash "$D/sdkprog.sh" "$T/voll.c" || exit 1
cp h.img h_$v.img
CFG='1i IFS=HPFS.IFS\r' PUT="voll.exe" bash "$D/ft.sh" h$v $BAUM/build/atdos-hd.img "$T/h.cmd" 150 -drive file=h_$v.img,format=raw,if=ide,index=1
for f in RD BOX V D1; do echo "-- $f"; zeig r_h$v/o/$f.TXT; done
python3 -I "$QUELL/tools/hpfsck.py" h_$v.img --offset 63 | tail -8
