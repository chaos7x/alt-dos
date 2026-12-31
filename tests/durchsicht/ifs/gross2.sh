# SPDX-License-Identifier: GPL-2.0-or-later
# gross2.sh NAME : HPFS auf grossen Platten, drei Laeufe nebeneinander:
# s FORMAT an der Grenze + SYS, danach Start davon (ATDOS.SYS hinter 32 GB);
# c CONVERT FAT32 -> HPFS mit 40 GB; u 20 GB HPFS, Partition auf 60 GB, UGROW
. "$(dirname "$0")/../umgebung.sh"; N=${1:-neu}; HD=${HD:-$BAUM/build/atdos-hd.img}
printf 'J\r\nJ\r\nJ\r\nJ\r\n' > JA.TXT; C='1i IFS=HPFS.IFS\r'
lauf() { CFG="$C" PUT=JA.TXT bash "$D/ft.sh" $1$N $HD $2 ${FRIST:-150} -m ${MB:-32} -drive file=$3,format=raw,if=ide,index=1,cache=unsafe; for f in $4; do echo "-- $f"; zeig r_$1$N/o/$f.TXT | tail -14; done; python3 -I "$QUELL/tools/hpfsck.py" $3 --offset 63 | tail -3; }
s() {
  g=g2s_$N.img; rm -f $g; python3 -I "$T/mkgross.py" $g 134217727
  dd if=$BAUM/build/mbr.bin of=$g bs=440 count=1 conv=notrunc 2>/dev/null; printf '\x80' | dd of=$g bs=1 seek=446 conv=notrunc 2>/dev/null
  printf '%s\n' 'FORMAT D: /FS:HPFS /Q /BACKUP /V:START < C:\JA.TXT > C:\O\F.TXT' 'SYS D: > C:\O\S.TXT' 'DIR D:\ > C:\O\D.TXT' > s_$N.cmd
  lauf s s_$N.cmd $g "F S D"; python3 -I "$T/hinten.py" $g
  R=r_s$N; qemu-system-i386 -m 32 -display none -monitor unix:$R/mon2,server,nowait -drive file=$g,format=raw,if=ide,cache=unsafe,snapshot=on -boot c >/dev/null 2>&1 & P=$!
  sleep 25; echo "screendump $R/b.ppm" | socat - unix:$R/mon2 >/dev/null; sleep .5; kill $P
  python3 -c "from PIL import Image;Image.open('$R/b.ppm').save('$R/start.png')"; echo "Bild: $W/$R/start.png"
}
c() {
  g=g2c_$N.img; rm -f $g; python3 -I "$T/mkgross.py" $g 83886080; printf '\x0c' | dd of=$g bs=1 seek=450 conv=notrunc 2>/dev/null
  mkfs.fat -F32 -s 64 -h 63 --offset 63 $g 41943040 >/dev/null; rm -rf q_$N; mkdir q_$N; for i in 1 2 3; do head -c ${i}234567 /dev/urandom > q_$N/B$i.BIN; done
  mcopy -i $g@@32256 q_$N/* ::/
  printf '%s\n' 'CONVERT D: /FS:HPFS < C:\JA.TXT > C:\O\C.TXT' 'CHKDSK D: > C:\O\K.TXT' 'COPY D:\*.BIN C:\O > C:\O\P.TXT' > c_$N.cmd
  lauf c c_$N.cmd $g "C K"; for f in q_$N/*; do cmp $f r_c$N/o/${f#*/} && echo gleich; done
}
u() {
  g=g2u_$N.img; rm -f $g; python3 -I "$T/mkgross.py" $g 125829057; printf '\x00\x00\x80\x02' | dd of=$g bs=1 seek=458 conv=notrunc 2>/dev/null
  printf '%s\n' 'FORMAT D: /FS:HPFS /Q /BACKUP /V:KLEIN < C:\JA.TXT > C:\O\F.TXT' 'XCOPY C:\DOS\SYSTEM D:\S\ > C:\O\X.TXT' > u_$N.cmd
  lauf u u_$N.cmd $g F; printf '\xc1\xff\x7f\x07' | dd of=$g bs=1 seek=458 conv=notrunc 2>/dev/null
  printf '%s\n' 'CONVERT D: /GROW < C:\JA.TXT > C:\O\G.TXT' 'XCOPY C:\DOS\COMMAND D:\C\ > C:\O\X.TXT' 'CHKDSK D: > C:\O\K.TXT' > u_$N.cmd
  lauf u u_$N.cmd $g "G K"
}
for x in ${NUR:-s c u}; do $x > aus2_${N}_$x.txt 2>&1 & done; wait
for x in ${NUR:-s c u}; do echo "== $x"; cat aus2_${N}_$x.txt; done
