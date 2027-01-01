# SPDX-License-Identifier: GPL-2.0-or-later
# platte.sh NAME ANZEIGE p3|n4|n16 [TEMPO] : Plattentempo an IDE in 86Box: lesen
# nach NUL, auf derselben Platte kopieren, FC /B; Zeit, CPU-Last und Interrupts
# aus PROCFS. p3 = P3B-F 32 MB (DMA), n4/n16 = 386DX/40 mit 4/16 MB (PIO). TEMPO:
# ramdisk (nur CPU und Befehle) oder 1997_5400rpm. Die Werte wiederholen sich genau,
# BAUM= waehlt den Bau. KARTE=aha154xc (n4/n16), aha2940u, ncr53c875, bt958d (p3, dazu
# ON=TREIBER.SYS): Platte an diesem SCSI-Adapter; PUT="DATEI ..." = andere Treiber.
. "$(dirname "$0")/../umgebung.sh"; N=$1; M=$3; S=${4:-ramdisk}; L="$T/lauf.sh"
G=24000123; C=260; K=1:0; [ $M = p3 ] || { G=4000123; C=100; K=0:0; }
python3 -I - pl_$N.img $C <<'P'
import struct,sys
c=int(sys.argv[2]);s=c*16*63
with open(sys.argv[1],'wb') as f:
    f.truncate(s*512); m=bytearray(512)
    def chs(l): cy,r=divmod(l,16*63); h,x=divmod(r,63); return bytes([h,(x+1)|(cy>>8)<<6,cy&255])
    m[446:462]=b'\0'+chs(63)+bytes([6])+chs(s-1)+struct.pack('<II',63,s-63); m[510:]=b'\x55\xaa'; f.write(m)
P
mkfs.fat -F16 -h 63 --offset 63 pl_$N.img $(( (C*16*63-63)/2 )) >/dev/null
head -c $G /dev/urandom > pl_$N.bin; for i in 1 2; do mcopy -i pl_$N.img@@32256 pl_$N.bin ::/G$i.BIN; done
if [ $M = p3 ]; then cp "$T/p3ide.cfg" pl_$N.cfg; else sed "s/^scsicard_1.*/&\nhdc = ide_isa/; s/^mem_size.*/mem_size = $((${M#n}*1024))/" "$T/n386.cfg" > pl_$N.cfg; fi
printf '%s\n' "hdd_02_fn = d.img" "hdd_02_parameters = 63, 16, $C, 0, ide" "hdd_02_ide_channel = $K" "hdd_02_speed = $S" > pl_$N.cf2
[ -n "$KARTE" ] && { printf '%s\n' "hdd_02_fn = d.img" "hdd_02_parameters = 63, 16, $C, 0, scsi" "hdd_02_scsi_location = 0:01" "hdd_02_speed = $S" > pl_$N.cf2
  [ $M = p3 ] && printf '[Storage controllers]\nscsicard_1 = %s\n' $KARTE > pl_$N.cf3; sed -i '/^hdc = /d' pl_$N.cfg; }
[ $M = p3 ] && echo "hdd_01_speed = ramdisk" >> pl_$N.cf2
[ -f pl_$N.cf3 ] && cat pl_$N.cf3 >> pl_$N.cf2
p() { printf 'TYPE C:\\PROC\\%s > C:\\OUT\\%s.TXT\n' UPTIME U$1 INTERRUPTS I$1; }
{ echo 'SLEEP 5'; p 0; echo 'COPY D:\G1.BIN NUL'; p 1; echo 'COPY D:\G2.BIN D:\G3.BIN'; echo 'CHKDSK D: > C:\OUT\K.TXT'; p 2
  echo 'FC /B D:\G1.BIN D:\G3.BIN > C:\OUT\F.TXT'; p 3; } > pl_$N.txt
CFG2=$PWD/pl_$N.cf2 PLATTE=$PWD/pl_$N.img ZEILE='SET PROCFS=C:\PROC' bash "$L" $N $2 $PWD/pl_$N.cfg $PWD/pl_$N.txt 600 | grep ==
python3 -I - r_$N/o <<'P'
import re,sys
def rd(n): return open(sys.argv[1]+'/%s.TXT'%n,encoding='cp437').read()
U=[list(map(float,rd('U%d'%i).split())) for i in range(4)]
I=[sum(map(int,re.findall(r'(\d+) +\S+ +\w+\.SYS',rd('I%d'%i)))) for i in range(4)]
for i,n in enumerate(('lesen nach NUL','kopieren, CHKDSK','FC /B')):
    t=U[i+1][0]-U[i][0]; w=U[i+1][1]-U[i][1]; print('%-17s %7.2f s, CPU %3d %%, %6d Interrupts'%(n,t,100-100*w/max(t,.01),I[i+1]-I[i]))
print('FC:','gleich' if 'Keine' in rd('F') else rd('F'))
P
mcopy -n -o -i r_$N/d.img@@32256 ::/G3.BIN pl_$N.x; cmp pl_$N.bin pl_$N.x && echo "Kopie gleich"; rm -f pl_$N.*
