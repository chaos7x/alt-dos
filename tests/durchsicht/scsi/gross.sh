# SPDX-License-Identifier: GPL-2.0-or-later
# gross.sh NAME TREIBER [MB] : grosse Auftraege am SCSI-Controller der VM
# (MPTSCSI, PVSCSI, MEGASAS, VIOSCSI, NCR8XX), an AHCI oder IDE (OPT=/NODMA: PIO; SYS=datei: dieser Treiber): zwei Kopien gleichzeitig zwischen FAT16
# und HPFS, dazu Lese- und Schreibfehler, die je dreimal kommen - so oft, wie
# der Treiber es versucht. Danach muss der Kernel einzeln zum Ziel kommen;
# verglichen werden alle Dateien, geprueft beide Dateisysteme.
. "$(dirname "$0")/../umgebung.sh"; N=$1; DR=$2; MB=${3:-32}
case $DR in MPTSCSI) C=mptsas1068 ;; NCR8XX) C=lsi53c895a ;; VIOSCSI) C=virtio-scsi-pci ;; *) C=${DR,,} ;; esac
DEV="-device $C -device scsi-hd,drive=d0,scsi-id=0 -device scsi-hd,drive=d1,scsi-id=1"
[ $DR = IDE ] && DEV="-device ide-hd,drive=d0,bus=ide.1,unit=0 -device ide-hd,drive=d1,bus=ide.1,unit=1"
[ $DR = AHCI ] && DEV="-device ich9-ahci,id=a -device ide-hd,drive=d0,bus=a.0 -device ide-hd,drive=d1,bus=a.3"
cd "$(mktemp -d "$PWD/g_$N.XXXX")" || exit 1; pwd; mkdir q q/Q
cp --sparse=always $BAUM/build/atdos-hd.img hd.img; I=hd.img@@32256
head -c 24000123 /dev/urandom > q/G1.BIN; for i in 1 2 3 4 5 6; do head -c $((3000000+i*777)) /dev/urandom > q/Q/F$i.BIN; done
python3 -I - <<'P'
import struct
c=260;s=c*16*63
for name,typ in (('d0.img',6),('d1.img',7)):
  with open(name,'wb') as f:
    f.truncate(s*512); m=bytearray(512)
    def chs(l): cy,r=divmod(l,16*63); h,x=divmod(r,63); return bytes([h,(x+1)|(cy>>8)<<6,cy&255])
    m[446:462]=b'\0'+chs(63)+bytes([typ])+chs(s-1)+struct.pack('<II',63,s-63); m[510:]=b'\x55\xaa'; f.write(m)
P
mkfs.fat -F16 -h 63 --offset 63 d0.img $(( (260*16*63-63)/2 )) >/dev/null
J=d0.img@@32256; mcopy -i $J q/G1.BIN ::/; mmd -i $J ::/Q ::/Z; mcopy -i $J q/Q/* ::/Q/
python3 $BAUM/tools/mkhpfs.py d1.img --sectors $((260*16*63-63)) --offset 63 >/dev/null || exit 1
# Fehlerstellen: 5 im gelesenen Teil, 5 im freien (dort landet die Kopie)
python3 -I - > dbg.txt <<'P'
for t,a in (('read',(3000,9000,20001,40002,60003)),('write',(90001,95002,100003,105001,110000))):
    for s in a:
        for k in range(3): print('[inject-error]\nevent = "none"\niotype = "%s"\nerrno = "5"\nsector = "%d"\nonce = "on"\n'%(t,s))
P
[ -n "$SYS" ] && mcopy -o -i $I "$SYS" ::/DOS/SYSTEM/$DR.SYS
mmd -i $I ::/O; mtype -i $I ::/CONFIG.SYS | grep -v -i "^\(REM \)\?[A-Z]*=$DR" | sed 's/^REM IFS=HPFS/IFS=HPFS/' > cfg
printf "BASEDEV=$DR.SYS $OPT\r\n" >> cfg; mcopy -o -i $I cfg ::/CONFIG.SYS
printf '%s\r\n' '@ECHO OFF' 'COPY D:\G1.BIN E:\ > C:\O\C1.TXT' 'MD E:\Q' 'ECHO x > C:\O\A' \
  'DETACH XCOPY D:\Q E:\Q' 'COPY E:\G1.BIN D:\Z > C:\O\C2.TXT' 'SLEEP 12' 'DMESG > C:\O\DM.TXT' 'ECHO x > C:\O\DONE' 'SHUTDOWN' > a.cmd
mcopy -o -i $I a.cmd ::/AUTOEXEC.CMD
qemu-system-i386 -m $MB -display none -monitor unix:mon,server,nowait -qmp unix:qmp,server,nowait -drive file=hd.img,format=raw,if=ide,cache=unsafe \
  -drive id=d0,if=none,format=raw,file.driver=blkdebug,file.config=dbg.txt,file.image.driver=file,file.image.filename=d0.img \
  -drive id=d1,file=d1.img,format=raw,if=none $DEV -boot c > q.log 2>&1 & P=$!
t0=$(date +%s.%N)
for w in A DONE; do for i in $(seq 400); do mtype -i $I ::/O/$w >/dev/null 2>&1 && { echo "$w nach $(echo "$(date +%s.%N)-$t0" | bc) s"; break; }; kill -0 $P 2>/dev/null || break; sleep .2; done; done
sleep 4; echo "info blockstats" | socat - unix:mon | tr -d '\r' | grep "^d[01]" | grep -o "^d.\|[rw][dr]_bytes=[0-9]*\|[rw][dr]_operations=[0-9]*" | tr '\n' ' '; echo
python3 -I - <<'P'                      # sind die Fehler auch angekommen?
import json,socket
k=socket.socket(socket.AF_UNIX); k.connect('qmp'); f=k.makefile('rw'); f.readline()
for c in ('qmp_capabilities','query-blockstats'):
    f.write(json.dumps({'execute':c})); f.flush(); r=json.loads(f.readline())
for b in r['return']:
    if b.get('device')=='d0': t=b['stats']; print('Fehler eingestreut: lesen %d, schreiben %d'%(t['failed_rd_operations'],t['failed_wr_operations']))
P
echo "screendump s.ppm" | socat - unix:mon >/dev/null; sleep .5; kill $P; wait $P 2>/dev/null; cat q.log
mkdir o r; mcopy -n -i $I '::/O/*' o/; mcopy -n -i $J ::/Z/G1.BIN r/; cmp q/G1.BIN r/G1.BIN && echo "G1 zurueck gleich"
python3 $BAUM/tools/hpfsck.py d1.img --offset 63 | tail -3
dd if=d0.img of=p.img bs=32256 skip=1 status=none; fsck.fat -n p.img | tail -2; rm -f p.img
python3 -I - <<'P'                      # steht jede Datei am Stueck (ab Sektorgrenze) auf E:?
import glob
d=open('d1.img','rb').read()
for f in ['q/G1.BIN']+sorted(glob.glob('q/Q/*')):
    b=open(f,'rb').read(); n=sum(d.find(b[i:i+512])<0 for i in range(0,len(b),65536)); n+=d.find(b[-300:])<0
    print(f[2:],'auf HPFS gleich' if not n else 'UNGLEICH: %d Stichproben fehlen'%n)
P
zeig o/DM.TXT | grep -i "fehler\|verloren" | head; zeig o/C1.TXT; zeig o/C2.TXT
