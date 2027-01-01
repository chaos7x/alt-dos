# SPDX-License-Identifier: GPL-2.0-or-later
# vm.sh NAME TREIBER "QEMU-ARGUMENTE" [SCHALTER] : zwei Platten (d0, d1) und
# eine CD (cd) am Controller einer VM: von CD und Platte lesen, zwischen den
# Platten kopieren, CHKDSK, danach Vergleich und fsck.fat. In den Argumenten
# stehen Controller und Geraete mit drive=d0, drive=d1, drive=cd, z. B.
#   vm.sh pv PVSCSI "-device pvscsi -device scsi-hd,drive=d0,scsi-id=0
#      -device scsi-hd,drive=d1,scsi-id=9 -device scsi-cd,drive=cd,scsi-id=2"
# MB=n setzt den Arbeitsspeicher (Vorgabe 16). SYS=datei nimmt einen frisch gebauten Treiber statt dem im Abbild.
. "$(dirname "$0")/../umgebung.sh"; N=$1; DR=$2; DEV=$3; SW=$4
cd "$(mktemp -d "$PWD/m_$N.XXXX")" || exit 1; pwd; mkdir q
cp --sparse=always $BAUM/build/atdos-hd.img hd.img; I=hd.img@@32256
for d in 0 1; do python3 -I - d$d.img <<'P'
import struct,sys
c=64;s=c*16*63
with open(sys.argv[1],'wb') as f:
    f.truncate(s*512); m=bytearray(512)
    def chs(l): cy,r=divmod(l,16*63); h,x=divmod(r,63); return bytes([h,(x+1)|(cy>>8)<<6,cy&255])
    m[446:462]=b'\0'+chs(63)+bytes([6])+chs(s-1)+struct.pack('<II',63,s-63); m[510:]=b'\x55\xaa'; f.write(m)
P
mkfs.fat -F16 -h 63 --offset 63 d$d.img $(( (64*16*63-63)/2 )) >/dev/null; done
for i in 1 2 3 4; do head -c $((900000+i*777)) /dev/urandom > q/F$i.BIN; done
mmd -i d0.img@@32256 ::/Q; mcopy -i d0.img@@32256 q/* ::/Q/
mkdir c; cp q/F1.BIN c/; genisoimage -quiet -o cd.iso c
[ -n "$SYS" ] && mcopy -o -i $I "$SYS" ::/DOS/SYSTEM/$DR.SYS
mmd -i $I ::/O; mtype -i $I ::/CONFIG.SYS | grep -v -i "^\(REM \)\?[A-Z]*=$DR" > cfg
printf "BASEDEV=$DR.SYS $SW\r\n" >> cfg; mcopy -o -i $I cfg ::/CONFIG.SYS
printf '%s\r\n' '@ECHO OFF' 'COPY D:\Q\*.BIN E:\ > C:\O\C1.TXT' 'MD D:\Z' \
  'COPY E:\*.BIN D:\Z >> C:\O\C1.TXT' 'COPY F:\F1.BIN E:\CD.BIN >> C:\O\C1.TXT' \
  'CHKDSK D: > C:\O\K.TXT' 'CHKDSK E: >> C:\O\K.TXT' 'DEVLOAD /L > C:\O\L.TXT' 'DMESG > C:\O\DM.TXT' 'ECHO x > C:\O\DONE' > a.cmd
mcopy -o -i $I a.cmd ::/AUTOEXEC.CMD
qemu-system-i386 -m ${MB:-16} -display none -monitor unix:mon,server,nowait -drive file=hd.img,format=raw,if=ide,cache=unsafe \
  -drive id=d0,file=d0.img,format=raw,if=none -drive id=d1,file=d1.img,format=raw,if=none \
  -drive id=cd,file=cd.iso,format=raw,if=none,readonly=on $DEV -boot c > q.log 2>&1 & P=$!
for i in $(seq ${FRIST:-90}); do mtype -i $I ::/O/DONE >/dev/null 2>&1 && { echo "fertig nach $i s"; break; }; kill -0 $P 2>/dev/null || break; sleep 1; done
echo "screendump s.ppm" | socat - unix:mon >/dev/null
echo "info blockstats" | socat - unix:mon | tr -d '\r' | sed -n 's/^\(d[01]\).*rd_bytes=\([0-9]*\) wr_bytes=\([0-9]*\) rd_operations=\([0-9]*\) wr_operations=\([0-9]*\).*/\1: \4 Leseauftraege (\2 Byte), \5 Schreibauftraege (\3 Byte)/p'
echo "info irq" | socat - unix:mon | tr -d '\r' | grep "^[0-9]" | tr '\n' ' '; echo; sleep 1; kill $P; wait $P 2>/dev/null; cat q.log
python3 -c "from PIL import Image;Image.open('s.ppm').save('s.png')"
mkdir o r z; mcopy -n -i $I '::/O/*' o/; mcopy -n -i d1.img@@32256 '::/*' r/; mcopy -n -i d0.img@@32256 '::/Z/*' z/
for f in q/*; do b=${f#q/}; cmp -s $f r/$b && a=gleich || a=UNGLEICH; cmp -s $f z/$b && e=gleich || e=UNGLEICH; echo "$b lesen $a schreiben $e"; done
cmp q/F1.BIN r/CD.BIN && echo "CD gleich"
for d in 0 1; do dd if=d$d.img of=p.img skip=63 2>/dev/null; fsck.fat -n p.img | tail -2; done; rm -f p.img
zeig o/DM.TXT | grep -i -A9 "SCSI\|MegaRAID\|LSI\|NVMe" | head -${ZEILEN:-24}
