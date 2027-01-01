# SPDX-License-Identifier: GPL-2.0-or-later
# stick.sh NAME UHCI|OHCI|EHCI|XHCI [MB] : USB-Stick (FAT32) in QEMU: auf ihn
# und von ihm kopieren, Zeiten, Zahl der Auftraege, Vergleich, fsck.fat.
# FEHLER=n: dazu Lese- und Schreibfehler, jeder n-mal (4 = so oft, wie
# USBSTOR.SYS einen Befehl versucht). WEG=s: s Sekunden nach Beginn des Kopierens auf den
# Stick wird er abgezogen und 3 s spaeter wieder gesteckt. HD= anderes Abbild,
# SPC= Sektoren je Cluster, SYS=datei: diese USBSTOR.SYS, OPT= Schalter des Host-Treibers.
. "$(dirname "$0")/../umgebung.sh"; N=$1; HC=$2; MB=${3:-32}
case $HC in UHCI) C=piix3-usb-uhci ;; OHCI) C=pci-ohci ;; EHCI) C=usb-ehci ;; XHCI) C=qemu-xhci ;; esac
cd "$(mktemp -d "$PWD/u_$N.XXXX")" || exit 1; pwd; mkdir q q/Q
cp --sparse=always ${HD:-$BAUM/build/atdos-hd.img} hd.img; I=hd.img@@32256
head -c 6000123 /dev/urandom > q/G1.BIN; for i in 1 2 3 4 5 6; do head -c $((400000+i*7777)) /dev/urandom > q/Q/F$i.BIN; done
python3 -I -c "
import struct
f=open('st.img','wb'); f.truncate(614400*512); m=bytearray(512)
m[446:462]=b'\x80\1\1\0\x0c\xfe\xff\xff'+struct.pack('<II',63,614400-63); m[510:]=b'\x55\xaa'; f.write(m)"
mkfs.fat -F32 -s ${SPC:-8} -h 63 --offset 63 st.img $(( (614400-63)/2 )) >/dev/null
J=st.img@@32256; mcopy -i $J q/G1.BIN ::/; mmd -i $J ::/W; mcopy -i $I q/G1.BIN ::/G2.BIN; mmd -i $I ::/Q ::/O; mcopy -i $I q/Q/* ::/Q/
: > dbg.txt; [ -n "$FEHLER" ] && python3 -I - $FEHLER > dbg.txt <<'P'
import sys
for t,a in (('read',(4000,7001,9500,12003)),('write',(16500,18001,20002,23003,25000))):
    for s in a:
        for k in range(int(sys.argv[1])): print('[inject-error]\nevent = "none"\niotype = "%s"\nerrno = "5"\nsector = "%d"\nonce = "on"\n'%(t,s))
P
[ -n "$SYS" ] && mcopy -o -i $I "$SYS" ::/DOS/SYSTEM/USBSTOR.SYS
mtype -i $I ::/CONFIG.SYS > cfg; printf "DEVICE=USBD.SYS\r\nDEVICE=$HC.SYS $OPT\r\nDEVICE=USBSTOR.SYS\r\nSET PROCFS=C:\\\\PROC\r\n" >> cfg; mcopy -o -i $I cfg ::/CONFIG.SYS
printf '%s\r\n' '@ECHO OFF' 'SLEEP 2' 'TYPE C:\PROC\UPTIME > C:\O\U0' 'COPY E:\G1.BIN NUL > C:\O\C1.TXT' 'TYPE C:\PROC\UPTIME > C:\O\U1' 'ECHO x > C:\O\A' \
  'COPY C:\G2.BIN E:\W > C:\O\C2.TXT' 'TYPE C:\PROC\UPTIME > C:\O\U2' 'XCOPY C:\Q E:\W > C:\O\C3.TXT' 'TYPE C:\PROC\UPTIME > C:\O\U3' \
  'COPY E:\G1.BIN C:\O\R1.BIN > C:\O\C4.TXT' 'SLEEP 6' 'DIR E:\W > C:\O\C5.TXT' 'DMESG > C:\O\DM.TXT' 'ECHO x > C:\O\DONE' > a.cmd
mcopy -o -i $I a.cmd ::/AUTOEXEC.CMD
qemu-system-i386 -m $MB -display none -monitor unix:mon,server,nowait -qmp unix:qmp,server,nowait -drive file=hd.img,format=raw,if=ide,cache=unsafe \
  -drive id=st,if=none,format=raw,cache=unsafe,file.driver=blkdebug,file.config=dbg.txt,file.image.driver=file,file.image.filename=st.img \
  -device $C,id=u -device usb-storage,bus=u.0,drive=st,id=s1 -boot c > q.log 2>&1 & P=$!
m() { echo "$1" | socat - unix:mon | tr -d '\r'; }
w() { for i in $(seq 900); do mtype -i $I ::/O/$1 >/dev/null 2>&1 && return; kill -0 $P 2>/dev/null || return; sleep .2; done; echo "$1 kommt nicht"; }
w A; if [ -n "$WEG" ]; then sleep $WEG; m "device_del s1" >/dev/null; cp st.img st2.img; sleep 3
  m "drive_add 0 if=none,id=s2,format=raw,file=st2.img,cache=unsafe" | tail -1; m "device_add usb-storage,bus=u.0,drive=s2,id=s3" | tail -1; echo abgezogen; J=st2.img@@32256; fi
w DONE; sleep 2; m "info blockstats" | grep "^s[t2]" | grep -o "^s.\|[rw][dr]_bytes=[0-9]*\|[rw][dr]_operations=[0-9]*\|failed[a-z_]*=[1-9][0-9]*" | tr '\n' ' '; echo
python3 -I - <<'P'
import json,socket
k=socket.socket(socket.AF_UNIX); k.connect('qmp'); f=k.makefile('rw'); f.readline()
for c in ('qmp_capabilities','query-blockstats'):
    f.write(json.dumps({'execute':c})); f.flush(); r=json.loads(f.readline())
for b in r['return']:
    t=b['stats']
    if b.get('device')=='st' and t['failed_rd_operations']+t['failed_wr_operations']: print('Fehler eingestreut: lesen %d, schreiben %d'%(t['failed_rd_operations'],t['failed_wr_operations']))
P
m "screendump s.ppm" >/dev/null; sleep .5; kill $P 2>/dev/null; wait $P 2>/dev/null; cat q.log
mkdir o r; mcopy -n -i $I '::/O/*' o/; mcopy -n -i $J '::/W/*' r/
python3 -I - <<'P'
U=[float(open('o/U%d'%i,encoding='cp437').read().split()[0]) for i in range(4)]
print('lesen 6 MB %.2f s, schreiben 6 MB %.2f s, 6 Dateien 2,5 MB %.2f s'%tuple(U[i+1]-U[i] for i in range(3)))
P
cmp q/G1.BIN o/R1.BIN && echo "gelesen gleich"; cmp q/G1.BIN r/G2.BIN && echo "geschrieben gleich"
for f in q/Q/*; do cmp -s $f r/${f##*/} || echo "${f##*/} UNGLEICH"; done
dd if=${J%@@*} of=p.img bs=32256 skip=1 status=none; fsck.fat -n p.img | tail -4; rm -f p.img
zeig o/DM.TXT | grep -i "usb-sp\|fehler\|verloren\|abgez" | head; for k in 2 3 5; do zeig o/C$k.TXT | tail -4; done
