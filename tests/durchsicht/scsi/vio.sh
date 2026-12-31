# SPDX-License-Identifier: GPL-2.0-or-later
# vio.sh NAME blk|scsi|pvscsi|mptscsi|megasas|nvme [modern] [SEKUNDEN] : Platte an
# VirtIO bzw. einem SCSI-Controller der VM in QEMU, waehrend
# des Kopierens steht der Wirt still (Vorgabe 14 s); Daten danach vergleichen
. "$(dirname "$0")/../umgebung.sh"; N=$1; HD=$BAUM/build/atdos-hd.img; T=$2; X=$3; S=${4:-14}; cd "$(mktemp -d "$PWD/v_$N.XXXX")" || exit 1; pwd; mkdir q
cp --sparse=always $HD hd.img; I=hd.img@@32256
python3 -I - <<'P'
import struct
c=64;s=c*16*63
with open('d.img','wb') as f:
    f.truncate(s*512); m=bytearray(512)
    def chs(l): cy,r=divmod(l,16*63); h,x=divmod(r,63); return bytes([h,(x+1)|(cy>>8)<<6,cy&255])
    m[446:462]=b'\0'+chs(63)+bytes([6])+chs(s-1)+struct.pack('<II',63,s-63); m[510:]=b'\x55\xaa'; f.write(m)
P
mkfs.fat -F16 -h 63 --offset 63 d.img $(( (64*16*63-63)/2 )) >/dev/null
for i in 1 2 3 4 5 6; do head -c 1500000 /dev/urandom > q/F$i.BIN; done; J=d.img@@32256; mmd -i $J ::/Q; mcopy -i $J q/* ::/Q/
mmd -i $I ::/O ::/Q; DR=${T^^}.SYS; case $T in blk|scsi) DR=VIO$DR ;; esac; mtype -i $I ::/CONFIG.SYS | grep -v -i "^DEVICE=.*VIO" > cfg; { cat cfg; printf "DEVICE=$DR\r\n"; } > cfg2; mcopy -o -i $I cfg2 ::/CONFIG.SYS
printf '%s\r\n' '@ECHO OFF' 'ECHO x > C:\O\A' 'COPY D:\Q\*.BIN C:\Q > C:\O\C1.TXT' 'ECHO x > C:\O\B' 'MD D:\Z' 'COPY C:\Q\*.BIN D:\Z > C:\O\C2.TXT' 'DMESG > C:\O\DM.TXT' 'ECHO x > C:\O\DONE' > a.cmd; mcopy -o -i $I a.cmd ::/AUTOEXEC.CMD
o=""; [ "$X" = modern ] && o=",disable-legacy=on,disable-modern=off"
case $T in blk) dv="-device virtio-blk-pci,drive=d$o" ;; scsi) dv="-device virtio-scsi-pci$o -device scsi-hd,drive=d" ;;
nvme) dv="-device nvme,serial=x,drive=d" ;;
mptscsi) dv="-device mptsas1068 -device scsi-hd,drive=d" ;; *) dv="-device $T -device scsi-hd,drive=d" ;; esac
qemu-system-i386 -m 16 -display none -monitor unix:mon,server,nowait -drive file=hd.img,format=raw,if=ide,cache=unsafe -drive id=d,file=d.img,format=raw,if=none,cache=writeback $dv -boot c > q.log 2>&1 & P=$!
hmp(){ echo "$1" | socat - unix:mon > /dev/null; }
w(){ for i in $(seq ${2:-150}); do mtype -i $I ::/O/$1 >/dev/null 2>&1 && { echo "$1 nach $i s"; return; }; kill -0 $P || break; sleep 1; done; echo "$1 fehlt"; }
sleep 2; hmp "block_set_io_throttle d 0 0 0 60 0 0"
w A; sleep 3; hmp "block_set_io_throttle d 1 0 0 0 0 0"; sleep $S; hmp "block_set_io_throttle d 0 0 0 60 0 0"
w B; sleep 5; hmp "block_set_io_throttle d 1 0 0 0 0 0"; sleep $S; hmp "block_set_io_throttle d 0 0 0 0 0 0"
w DONE; sleep 2; hmp "screendump s.ppm"; sleep .5; kill $P; wait $P 2>/dev/null; python3 -c "from PIL import Image;Image.open('s.ppm').save('s.png')"
mkdir o r z; mcopy -n -i $I '::/O/*' o/; mcopy -n -i $I '::/Q/*' r/; mcopy -n -i $J '::/Z/*' z/
for f in q/*; do b=${f#q/}; cmp -s $f r/$b && a=gleich || a="UNGLEICH"; cmp -s $f z/$b && e=gleich || e=UNGLEICH; echo "$b lesen $a schreiben $e"; done
dd if=d.img of=p.img skip=63 2>/dev/null; fsck.fat -n p.img | tail -4
