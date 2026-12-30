# SPDX-License-Identifier: GPL-2.0-or-later
# fdisk.sh NAME [GB] : FDISK auf einer leeren zweiten Platte (Vorgabe 100 GB,
# duenn belegt): 2-GB-FAT, ext2, erweiterte Partition; FORMAT, SYS, CFDISK
. "$(dirname "$0")/../umgebung.sh"
N=$1; Z=$(mktemp -d "$PWD/p_$N.XXXX")
truncate -s ${2:-100}G $Z/d2.img
python3 "$D/k.py" f$N $BAUM/build/atdos-hd.img ${DREH:-$T/fdisk.txt} \
    -drive file=$Z/d2.img,format=raw,if=ide,index=1,cache=unsafe
python3 - $Z/d2.img <<'P'
import struct,sys
f=open(sys.argv[1],'rb'); m=f.read(512)
for i in range(4):
    b=m[446+16*i:462+16*i]; s,n=struct.unpack_from('<II',b,8); print(i+1,hex(b[0]),hex(b[4]),s,n,n>>11,'MB')
P
for f in r_f$N/o/*.TXT; do echo "-- $f"; zeig $f; done
