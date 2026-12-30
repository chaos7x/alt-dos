# SPDX-License-Identifier: GPL-2.0-or-later
# es08.sh NAME : Start von FAT16, FAT32 und HPFS, wenn das BIOS bei INT 13h/08h
# ES:DI veraendert (es08.asm auf Diskette). Bilder r_es_NAME_*/start.png
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}; H=$BAUM/build
nasm -o es08.img "$T/es08.asm" && truncate -s 1474560 es08.img
N=${FAELLE:-hd hpfs f32}   # Auswahl; 5.x kennt kein FAT32: FAELLE="hd hpfs"
case $N in *f32*)
F=$(mktemp "$W/f32.XXXX"); truncate -s 300M "$F"; python3 -I - "$H/mbr.bin" "$F" <<'P'
import sys, struct                      # MBR von AT-DOS, eine Partition 0Ch
b = bytearray(open(sys.argv[1], 'rb').read())
b[446:462] = struct.pack('<8B2I', 0x80, 1, 1, 0, 0x0C, 254, 255, 255, 63, 300 * 2048 - 63)
open(sys.argv[2], 'r+b').write(b)
P
mkfs.fat -F32 -h 63 --offset 63 "$F" $(( (300 * 2048 - 63) / 2 )) >/dev/null
printf 'w 22\nt format d: /fs:fat32 /s\nw 3\ns frage\nt j\nw 4\nk ret\nw 25\ns start\n' > f32.txt
python3 -I "$D/k.py" es_${v}_format "$H/atdos-hd.img" f32.txt -drive file="$F",format=raw,if=ide,index=1 2>/dev/null;;
esac
printf 'w 20\ns start\n' > start.txt
for i in $N; do
  [ $i = f32 ] && I=$F || I=$H/atdos-$i.img
  python3 -I "$D/k.py" es_${v}_$i "$I" start.txt -drive file=es08.img,format=raw,if=floppy -boot a
done
