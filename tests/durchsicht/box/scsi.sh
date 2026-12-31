# SPDX-License-Identifier: GPL-2.0-or-later
# scsi.sh NAME ANZEIGE [TREIBER.SYS=ZIELNAME ...] : P3B-F in 86Box mit AHA-2940U
# und T130B, je eine Platte, dazu Audio-CDs an SCSI und IDE; liest und schreibt
# auf beiden Karten zugleich und vergleicht. OPT = Schalter fuer NCR5380.SYS
# (mit /PIO TB=6000 setzen, 3,7 ms je Byte), MAX = Wartezeit in 3-s-Schritten
. "$(dirname "$0")/../umgebung.sh"; N=$1; DP=$2; shift 2; HD=$BAUM/build/atdos-hd.img; ON=${ON-AIC7XXX.SYS NCR5380.SYS}; AN=$ON
F=(); for f in "$@"; do F+=("$(realpath "${f%=*}")=${f#*=}"); done; set -- "${F[@]}"
cd "$(mktemp -d "$PWD/s_$N.XXXX")" || exit 1; pwd; mkdir o; P=hd.img@@32256; cp --sparse=always $HD hd.img
for x in ide scsi; do head -c 2116800 /dev/urandom > $x.bin; printf 'FILE "%s.bin" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n' $x > $x.cue; done
sed 's/^mem_size.*/mem_size = 65536/' "$T/p3ide.cfg" > 86box.cfg
cat >> 86box.cfg <<'C'
hdd_02_fn = a.img
hdd_02_parameters = 63, 16, 64, 0, scsi
hdd_02_scsi_location = 0:01
hdd_03_fn = t.img
hdd_03_parameters = 63, 16, 64, 0, scsi
hdd_03_scsi_location = 1:01
[Storage controllers]
scsicard_1 = aha2940u
scsicard_2 = t130b
C
cat > cd.txt <<'C'
cdrom_01_image_path = V/ide.cue
cdrom_01_parameters = 1, atapi
cdrom_01_ide_channel = 1:0
cdrom_02_image_path = V/scsi.cue
cdrom_02_parameters = 1, scsi
cdrom_02_scsi_location = 0:05
C
sed -i '/^fdd_01_type/r cd.txt' 86box.cfg
sed -i "s#= V/#= $PWD/#" 86box.cfg
cat > mk.py <<'P'
import struct,sys
c=64;s=c*16*63
for n in('a.img','t.img'):
  with open(n,'wb') as f:
    f.truncate(s*512); m=bytearray(512)
    def chs(l): cy,r=divmod(l,16*63); h,x=divmod(r,63); return bytes([h,(x+1)|(cy>>8)<<6,cy&255])
    m[446:462]=b'\0'+chs(63)+bytes([6])+chs(s-1)+struct.pack('<II',63,s-63); m[510:]=b'\x55\xaa'; f.write(m)
P
python3 -I mk.py; for x in a t; do mkfs.fat -F16 -n PL${x^^} -h 63 --offset 63 $x.img $(( (64*16*63-63)/2 )) >/dev/null; for i in 1 2 3 4; do head -c $([ $x = t ] && echo ${TB:-1500000} || echo 1500000) /dev/urandom > q$x$i.bin; done; mmd -i $x.img@@32256 ::/Q; mcopy -i $x.img@@32256 q$x?.bin ::/Q/; echo > KENN$x.TXT; mcopy -i $x.img@@32256 KENN$x.TXT ::/; done
for f in "$@"; do mcopy -o -i $P ${f%=*} ::DOS/SYSTEM/${f#*=}; done
mcopy -o -i $P ::CONFIG.SYS C.SYS; [ -n "$AN" ] && ON="$AN" python3 "$D/schalter.py" C.SYS; [ -n "$OPT" ] && sed -i "s#^BASEDEV=NCR5380.SYS#BASEDEV=NCR5380.SYS $OPT#" C.SYS; mcopy -o -i $P C.SYS ::CONFIG.SYS; mmd -i $P ::OUT ::Z ::QA ::QT
printf '%s\r\n' '@ECHO OFF' 'FOR %%L IN (D E F G H) DO IF EXIST %%L:\KENNA.TXT COPY %%L:\Q\*.* C:\QA' 'FOR %%L IN (D E F G H) DO IF EXIST %%L:\KENNA.TXT MD %%L:\Z' 'FOR %%L IN (D E F G H) DO IF EXIST %%L:\KENNA.TXT COPY C:\QA\*.* %%L:\Z' 'ECHO x > C:\FA.TXT' > PA.CMD
printf '%s\r\n' '@ECHO OFF' 'PATH C:\DOS\COMMAND;C:\DOS;C:\' 'START CMD /C C:\PA.CMD' 'FOR %%L IN (D E F G H) DO DIR %%L:\ >> C:\OUT\DIR.TXT' 'FOR %%L IN (D E F G H) DO IF EXIST %%L:\SPUR01.WAV COPY %%L:\SPUR01.WAV C:\Z\%%L.WAV' 'FOR %%L IN (D E F G H) DO IF EXIST %%L:\KENNT.TXT COPY %%L:\Q\*.* C:\QT' 'FOR %%L IN (D E F G H) DO IF EXIST %%L:\KENNT.TXT MD %%L:\Z' 'FOR %%L IN (D E F G H) DO IF EXIST %%L:\KENNT.TXT COPY C:\QT\*.* %%L:\Z' 'DEVLOAD /L > C:\OUT\DEV.TXT' 'DMESG > C:\OUT\DM.TXT' 'ECHO x > C:\FERTIG.TXT' > A.CMD
mcopy -o -i $P PA.CMD ::; mcopy -o -i $P A.CMD ::AUTOEXEC.CMD
Xvfb :$DP -screen 0 1280x1024x24 >/dev/null 2>&1 & XV=$!; sleep 1; export DISPLAY=:$DP; mkfifo fifo; tail -f fifo > >(SDL_AUDIODRIVER=dummy script -qfc "echo \$\$ > box.pid; exec $BOX86 -P $PWD -R $ROMS" /dev/null > out.txt 2>&1) & TP=$!
R=nein; for i in $(seq ${MAX:-90}); do sleep 3; [ $i -lt 14 ] && xdotool key F1 2>/dev/null; kill -0 $(cat box.pid) 2>/dev/null || { R=weg; break; }
 a=$(mdir -b -i $P ::FERTIG.TXT 2>/dev/null; mdir -b -i $P ::FA.TXT 2>/dev/null); [[ $a == *FERTIG* && $a == *FA.TXT* ]] && { R=fertig; sleep 6; break; }; done
import -window root o/bild.png; echo exit > fifo; sleep 3; kill $(cat box.pid) $TP $XV 2>/dev/null
mcopy -s -n -i $P '::OUT/*' o/ 2>/dev/null; mkdir o/z o/qa o/qt; mcopy -n -i $P '::Z/*' o/z/; mcopy -n -i $P '::QA/*' o/qa/;  mcopy -n -i $P '::QT/*' o/qt/
echo "== $N: $R nach $((i*3)) s"; iconv -f cp437 -t utf8 o/DM.TXT | grep -aiE 'aic7|adaptec|ncr|scsi-id|cd-rom'
for w in o/z/*; do tail -c +45 $w > w.raw; for s in ide scsi; do n=$(stat -c %s w.raw); cmp -s -n $n w.raw $s.bin && [ $n -gt 0 ] && echo "$(basename $w) = $s.bin ($n Byte)"; done; ls -l $w | awk '{print $5,$9}'; done
for x in a t; do mkdir z$x; mcopy -n -i $x.img@@32256 '::/Z/*' z$x/; for f in q$x?.bin; do u=$(echo $f|tr a-z A-Z); r=$(cmp -s $f o/q$x/$f || cmp -s $f o/q$x/$u && echo ok || echo FEHLER); s=$(cmp -s $f z$x/$f || cmp -s $f z$x/$u && echo ok || echo FEHLER); echo "$f lesen $r schreiben $s"; done; dd if=$x.img of=p.img skip=63 2>/dev/null; fsck.fat -n p.img | tail -1; done
rm -f w.raw p.img
