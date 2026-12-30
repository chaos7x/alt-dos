# SPDX-License-Identifier: GPL-2.0-or-later
# backup.sh NAME : BACKUP mit zusammengeschriebenen Schaltern, Kurznamen,
# einer CD mit aehnlichen Ordnernamen und einem Lesefehler in einer Datei
. "$(dirname "$0")/../umgebung.sh"
N=$1; Z=$(mktemp -d "$PWD/p_$N.XXXX")
platte() {      # Datei MB : eine FAT16-Partition ab Sektor 63
    truncate -s $2M $1
    python3 - $1 <<'P'
import os,struct,sys
n=os.path.getsize(sys.argv[1])//512-63
f=open(sys.argv[1],'r+b'); f.seek(446); f.write(struct.pack('<8BII',0,1,1,0,6,15,63,255,63,n)); f.seek(510); f.write(b'\x55\xaa')
P
    mkfs.fat -F 16 -s 4 -h 63 --offset 63 $1 $((($2 * 2048 - 63) / 2)) > /dev/null
}
platte $Z/d.img 64; platte $Z/e.img 64
head -c 60000 /dev/urandom > $Z/fehl.bin; echo gut > $Z/gut.txt
mcopy -i $Z/e.img@@32256 $Z/fehl.bin ::/FEHL.BIN; mcopy -i $Z/e.img@@32256 $Z/gut.txt ::/GUT.TXT
S=$(python3 - $Z <<'P'
import sys
z=sys.argv[1]; d=open(z+'/e.img','rb').read(); print(d.index(open(z+'/fehl.bin','rb').read(512))//512)
P
)
printf '[inject-error]\nevent = "read_aio"\nsector = "%d"\nerrno = "5"\nonce = "off"\n' $((S + 80)) > $Z/bd.cfg
mkdir -p "$Z/cd/Eigene Dateien" "$Z/cd/Eigene Bilder" "$Z/cd/Eigene Musik/Tiefer Ordner eins" "$Z/cd/Eigene Texte"
for i in Dateien Bilder Musik Texte; do echo $i > "$Z/cd/Eigene $i/Inhalt von $i.txt"; done
echo t > "$Z/cd/Eigene Musik/Tiefer Ordner eins/Ein langes Lied.txt"
genisoimage -quiet -J -o $Z/cd.iso $Z/cd
bash "$D/ft.sh" b$N $BAUM/build/atdos-hd.img "$T/backup.cmd" ${FRIST:-90} \
    -drive file=$Z/d.img,format=raw,if=ide,index=1,cache=unsafe \
    -drive file=$Z/cd.iso,format=raw,if=ide,index=2,media=cdrom \
    -drive file=blkdebug:$Z/bd.cfg:$Z/e.img,format=raw,if=ide,index=3,cache=unsafe,rerror=report
zeig r_b$N/o/ERG.TXT
