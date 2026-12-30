# SPDX-License-Identifier: GPL-2.0-or-later
# packdisk.sh NAME : PACKDISK /CHECK /F mit unlesbarem FAT-Sektor darf den
# Container nicht aendern. Lauf 1 legt ihn an, Lauf 2 prueft ihn am defekten
# Laufwerk
. "$(dirname "$0")/../umgebung.sh"
N=$1; Z=$(mktemp -d "$PWD/d_$N.XXXX")
cat > $Z/1.cmd <<'C'
PACKDISK /CREATE C:\O\P.000 8 > C:\O\ERG.TXT
LOOP X: C:\O\P.000 >> C:\O\ERG.TXT
MD X:\DOS
COPY C:\DOS\*.EXE X:\DOS > NUL
DIR X:\DOS\A*.* >> C:\O\ERG.TXT
LOOP X: /D >> C:\O\ERG.TXT
C
cat > $Z/2.cmd <<'C'
PACKDISK /CHECK D:\P.000 /F > C:\O\ERG.TXT
ECHO rc %ERRORLEVEL% >> C:\O\ERG.TXT
C
bash "$D/ft.sh" c$N $BAUM/build/atdos-hd.img $Z/1.cmd ${FRIST:-150}
zeig r_c$N/o/ERG.TXT; cp r_c$N/o/P.000 $Z/
truncate -s 64M $Z/d.img
python3 - $Z/d.img <<'P'
import os,struct,sys
n=os.path.getsize(sys.argv[1])//512-63
f=open(sys.argv[1],'r+b'); f.seek(446); f.write(struct.pack('<8BII',0,1,1,0,6,15,63,255,63,n)); f.seek(510); f.write(b'\x55\xaa')
P
mkfs.fat -F 16 -s 4 -h 63 --offset 63 $Z/d.img 65504 > /dev/null
mcopy -i $Z/d.img@@32256 $Z/P.000 ::/
S=$(python3 - $Z <<'P'
import sys,struct
z=sys.argv[1]; p=open(z+'/P.000','rb').read(); d=open(z+'/d.img','rb').read()
w=lambda o:struct.unpack_from('<H',p,o)[0]
print(d.index(p[:512])//512 + w(39) + w(14))    # erster FAT-Sektor innen
P
)
printf '[inject-error]\nevent = "read_aio"\nsector = "%d"\nerrno = "5"\nonce = "off"\n' $S > $Z/bd.cfg
for l in heil defekt; do
    q=$Z/d.img; [ $l = defekt ] && q=blkdebug:$Z/bd.cfg:$Z/d.img
    bash "$D/ft.sh" c$N$l $BAUM/build/atdos-hd.img $Z/2.cmd 90 -drive file=$q,format=raw,if=ide,index=1,cache=unsafe,rerror=report
    zeig r_c$N$l/o/ERG.TXT
    mcopy -o -i $Z/d.img@@32256 ::/P.000 $Z/$l.000; cmp $Z/P.000 $Z/$l.000 && echo "Container unveraendert"
done
