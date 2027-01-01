# SPDX-License-Identifier: GPL-2.0-or-later
# stick.sh NAME ANZEIGE [uhci|ohci] : USB-Stick (FAT32, 8 Sektoren je Cluster) am P3B-F in
# 86Box: lesen, darauf kopieren, zurueck, CHKDSK; Zeiten aus PROCFS, Inhalte und
# fsck.fat. uhci = PIIX4 am Board, ohci = PCI-Karte OPTi 82C861. BAUM= waehlt den Bau.
. "$(dirname "$0")/../umgebung.sh"; N=us_$1; H=${3:-uhci}; PO=1; [ $H = ohci ] && PO=3
python3 -I -c "
import struct
f=open('$N.img','wb'); f.truncate(614400*512); m=bytearray(512)
m[446:462]=b'\x80\1\1\0\x0c\xfe\xff\xff'+struct.pack('<II',63,614400-63); m[510:]=b'\x55\xaa'; f.write(m)"
mkfs.fat -F32 -s 8 -h 63 --offset 63 $N.img $(( (614400-63)/2 )) >/dev/null
head -c 4000123 /dev/urandom > $N.bin; mcopy -i $N.img@@32256 $N.bin ::/G1.BIN
p() { echo "TYPE C:\\PROC\\UPTIME > C:\\OUT\\U$1.TXT"; }
{ echo 'SLEEP 5'; p 0; echo 'COPY D:\G1.BIN NUL'; p 1; echo 'COPY D:\G1.BIN C:\OUT\R.BIN'; p 2; echo 'COPY C:\OUT\R.BIN D:\G2.BIN'; p 3
  echo 'XCOPY C:\DOS\COMMAND D:\CC /I'; p 4; echo 'CHKDSK D: > C:\OUT\K.TXT'; } > $N.txt
printf '%s\n' '[USB flash drives]' 'usb_flash_01_fn = d.img' "usb_flash_01_port = $PO" > $N.cf2
[ $H = ohci ] && printf '%s\n' '[Ports (COM & LPT)]' 'usb_card = opti_82c861' >> $N.cf2
CFG2=$PWD/$N.cf2 PLATTE=$PWD/$N.img ON="USBD.SYS ${H^^}.SYS USBSTOR.SYS" ZEILE='SET PROCFS=C:\PROC' bash "$T/lauf.sh" $N $2 p3ide.cfg $PWD/$N.txt 500 | grep -i "==\|usb"
python3 -I - r_$N/o <<'P'
import sys
U=[float(open(sys.argv[1]+'/U%d.TXT'%i,encoding='cp437').read().split()[0]) for i in range(5)]
print('lesen nach NUL %.2f s, Stick nach C: %.2f s, C: auf Stick %.2f s, Ordner auf Stick %.2f s'%tuple(U[i+1]-U[i] for i in range(4)))
P
J=r_$N/d.img@@32256; mcopy -n -o -i $J ::/G2.BIN $N.x; cmp $N.bin r_$N/o/R.BIN && cmp $N.bin $N.x && echo "Kopien gleich"
mkdir r_$N/a r_$N/b; mcopy -i $J '::/CC/*' r_$N/a/; mcopy -i $BAUM/build/atdos-hd.img@@32256 '::/DOS/COMMAND/*' r_$N/b/; diff -rq r_$N/a r_$N/b && echo "$(ls r_$N/a | wc -l) Dateien gleich"
dd if=r_$N/d.img of=$N.p bs=32256 skip=1 status=none; fsck.fat -n $N.p | tail -3; tail -5 r_$N/o/K.TXT | iconv -f cp437; rm -f $N.*
