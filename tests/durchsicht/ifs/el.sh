# SPDX-License-Identifier: GPL-2.0-or-later
# el.sh NAME : ext2/ext3 (volle Platten, Links, Bezeichnung) und CD in QEMU
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}
[ -f cd.iso ] || python3 "$T/mkext.py" || exit 1
bash "$D/sdkprog.sh" "$T/zeit.c" || exit 1
cp e.img e_$v.img; cp g.img g_$v.img
CFG='1i IFS=EXT.IFS\r' PUT="K.TXT LEER zeit.exe" bash "$D/ft.sh" ext$v $BAUM/build/atdos-hd.img "$T/e.cmd" 250 -drive file=e_$v.img,format=raw,if=ide,index=1 -drive file=g_$v.img,format=raw,if=ide,index=2 -drive file=cd.iso,if=ide,index=3,media=cdrom
R=r_ext$v/o
for f in A1 A2 A3 A4 F1 D1 I0 I1 I3 G1 G2 X6; do echo "-- $f"; zeig $R/$f.TXT; done
for k in "e 63 8192" "e 8379 8192" "e 16695 8192" "g 63 32768" "g 32949 8192"; do set -- $k; dd if=$1_$v.img of=x.x bs=512 skip=$2 count=$3 2>/dev/null; echo "== $1 $2"; e2fsck -fn x.x 2>&1 | grep -v "^Pass\|^e2fsck\|^$"; dumpe2fs -h x.x 2>/dev/null | grep "volume name\|state"; done
cmp $R/R1.BIN num | head -1; cmp $R/R2.BIN num|head -1; ls -l $R/R?.BIN | awk '{print $5}'
