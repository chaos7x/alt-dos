# SPDX-License-Identifier: GPL-2.0-or-later
# dos.sh NAME [ANZEIGE MASCHINE.cfg] : DOS-Aufrufe (dostest.asm), DPMI (dpmitest.asm)
# und VGA-Indexregister nach einem Sitzungswechsel (vgaidx.asm) in der DOS-Box.
# Ohne ANZEIGE in QEMU mit allen Faellen, sonst in 86Box (p3.cfg braucht NVR=)
# ohne die Faelle mit Tasten und Diskette. Soll: ueberall "ok"
. "$(dirname "$0")/../umgebung.sh"; N=$1; DP=$2; C=$(mktemp -d "$PWD/d_$N.XXXX") || exit 1
for x in dostest dpmitest vgaidx; do nasm -f bin -o $C/$x.com "$T/$x.asm" || exit 1; done
python3 - $C/kurz.exe <<'P'
import struct,sys                       # Kopf nennt 16 Byte mehr, als da sind
b=bytes.fromhex('0e1fba1000b409cd21b8004ccd219090')+b'EXE kurz: ok\r\n$'
n=32+len(b)+16; h=bytearray(32)
struct.pack_into('<14H',h,0,0x5A4D,n%512,(n+511)//512,0,2,0x40,0x40,0x10,0x400,0,0,0,0x1c,0)
open(sys.argv[1],'wb').write(h+b)
P
if [ -n "$DP" ]; then
  B='C:\\DOS\\SYSTEM\\'; U='C:\\OUT\\'
  printf "CD \\\\\nMD C:\\\\O\nSTART CMD\n${B}VGAIDX > ${U}V.TXT\n${B}DOSTEST > ${U}A.TXT\n${B}KURZ > ${U}K.TXT\n${B}DPMITEST 1 > ${U}D1.TXT\n${B}DPMITEST 3 > ${U}D3.TXT\n${B}DPMITEST > ${U}D.TXT\n" > $C/a.txt
  PUT="$(ls $C/*.com $C/*.exe | tr '\n' ' ')" bash "$T/lauf.sh" "$N" "$DP" "$3" $C/a.txt 360 > $C/log 2>&1 & L=$!
  # START stellt die neue Sitzung nach vorn: zurueck, dann hin und her
  sleep ${WARTE:-45}; for k in 1 2 3; do DISPLAY=:$DP xdotool key alt+Escape; sleep 5; done
  DISPLAY=:$DP import -window root $C/v.png; DISPLAY=:$DP xdotool key Return; wait $L; grep '^==' $C/log
else
  mformat -C -f 1440 -i $C/fl.img ::; dd if=/dev/zero of=$C/z bs=1024 count=1422 2>/dev/null; mcopy -i $C/fl.img $C/z ::Z
  { for x in dostest.com dpmitest.com vgaidx.com kurz.exe; do echo "p $C/$x ${x^^}"; done
    printf 'w 25\nt dostest > c:\\o\\a.txt\nw 6\nt dostest a > c:\\o\\b.txt\nw 4\nt kurz > c:\\o\\k.txt\nw 3\n'
    for a in 1 3 2; do printf "t dpmitest $a > c:\\\\o\\\\d$a.txt\nw 5\n"; done
    printf 't dostest z > c:\\o\\z.txt\nw 2\nk f6\nk ret\nw 2\nt dostest 5 > c:\\o\\f5.txt\nw 2\nr '; printf 'a%.0s' $(seq 240)
    printf '\nk f5\nt ok\nw 2\nt start cmd\nw 3\nk alt-esc\nw 2\n'
    for a in 1 y; do printf "t vgaidx $a > c:\\\\o\\\\v$a.txt\nw 3\nk alt-esc\nw 3\nk alt-esc\nw 3\nk ret\nw 3\n"; done; printf 'w 6\ns ende\n'; } > $C/d.txt
  python3 "$D/k.py" $N $BAUM/build/atdos-hd.img $C/d.txt -drive if=floppy,format=raw,file=$C/fl.img 2>&1 | tail -3
fi
for f in r_$N/o/*; do case $f in *DM.TXT) ;; *) echo "-- ${f##*/}"; zeig $f;; esac; done
