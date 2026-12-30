# SPDX-License-Identifier: GPL-2.0-or-later
# unterdos.sh NAME : AT-DOS-Programme unter reinem DOS (FreeDOS vom Abbild
# der DOS-Box): MOVE ueber Laufwerke, Packprogramme schreiben und loeschen
. "$(dirname "$0")/../umgebung.sh"
N=$1; Z=$(mktemp -d "$PWD/u_$N.XXXX")
cp $BAUM/build/freedos.img $Z/a.img; chmod u+w $Z/a.img
truncate -s 32M $Z/c.img
python3 - $Z/c.img <<'P'
import os,struct,sys
n=os.path.getsize(sys.argv[1])//512-63
f=open(sys.argv[1],'r+b'); f.seek(446); f.write(struct.pack('<8BII',0,1,1,0,4,15,63,3,63,n)); f.seek(510); f.write(b'\x55\xaa')
P
mkfs.fat -F 16 -s 4 -h 63 -g 16/63 --offset 63 $Z/c.img 32736 > /dev/null
I=$Z/c.img@@32256; A=$Z/a.img
mdel -i $A ::/BOXSHELL.COM ::/ATBOX.SYS ::/COUNTRY.SYS ::/CONFIG.SYS
printf 'FILES=20\r\nSHELL=A:\\COMMAND.COM A:\\ /E:512 /P=A:\\AUTOEXEC.BAT\r\n' > $Z/config.sys
for i in $(seq 400); do echo "Zeile $i"; done > $Z/t.txt
sed 's/$/\r/' > $Z/autoexec.bat <<'C'
@ECHO OFF
SET PATH=C:\
C:
ECHO == MOVE auf anderes Laufwerk > C:\ERG.TXT
MOVE C:\M.TXT A:\ >> C:\ERG.TXT
IF EXIST C:\M.TXT ECHO Quelle noch da >> C:\ERG.TXT
IF EXIST A:\M.TXT ECHO Ziel da >> C:\ERG.TXT
ECHO == Packen >> C:\ERG.TXT
GZIP C:\G.TXT >> C:\ERG.TXT
ZIP C:\Z.ZIP C:\T.TXT >> C:\ERG.TXT
ZIP C:\Z.ZIP C:\T2.TXT >> C:\ERG.TXT
LHA m C:\L.LZH C:\T2.TXT >> C:\ERG.TXT
TAR -cf C:\T.TAR C:\T.TXT >> C:\ERG.TXT
COMPRESS C:\T.TXT C:\T.TX_ >> C:\ERG.TXT
EXPAND C:\T.TX_ C:\T3.TXT >> C:\ERG.TXT
DIR /B C:\ >> C:\ERG.TXT
ECHO x > C:\DONE
C
mcopy -i $A $Z/config.sys ::/CONFIG.SYS; mcopy -i $A $Z/autoexec.bat ::/AUTOEXEC.BAT
for t in move gzip zip lha tar compress expand; do mcopy -i $I $BAUM/build/task_$t.exe ::/${t^^}.EXE; done
for t in M G T T2; do mcopy -i $I $Z/t.txt ::/$t.TXT; done
qemu-system-i386 -m 8 -display none -monitor unix:$Z/mon,server,nowait -drive file=$A,format=raw,if=floppy \
    -drive file=$Z/c.img,format=raw,if=ide,cache=unsafe -boot a & P=$!
for i in $(seq ${FRIST:-60}); do mtype -i $I ::/DONE > /dev/null 2>&1 && break; sleep 1; done
echo "screendump $Z/s.ppm" | socat - unix:$Z/mon > /dev/null; sleep 1
kill $P; wait $P 2> /dev/null
python3 -c "from PIL import Image;Image.open('$Z/s.ppm').save('$Z/s.png')"
mcopy -i $I ::/ERG.TXT ::/Z.ZIP ::/T.TAR ::/L.LZH ::/T3.TXT $Z/
zeig $Z/ERG.TXT; unzip -tq $Z/Z.ZIP; tar -tf $Z/T.TAR; cmp $Z/T3.TXT $Z/t.txt && echo EXPAND gut; echo $Z/s.png
