# SPDX-License-Identifier: GPL-2.0-or-later
# zahlen.sh NAME : DIR /O:D mit Zeiten nach 16 Uhr, MIDI-Spur ueber 32 KB,
# Warteschlange hinter einem gelesenen Eintrag, unmoegliches Datum
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}; I=$BAUM/build/atdos-hd.img
[ ipc.exe -nt "$T/ipc.c" ] || bash "$D/sdkprog.sh" "$T/ipc.c" || exit 1
S=$(mktemp -d "$PWD/z_$v.XXXX"); cp --sparse=always "$I" $S/hd.img; P=$S/hd.img@@32256
python3 - $S <<'P'
import sys,os,struct
d=sys.argv[1]                           # Spur 1 rund 10 s, Spur 2 eine Note von 16 s
t=b'\0\xc0\x00'
for i in range(5000): t+=b'\0\x90'+bytes([60+i%12,64])+b'\1\x80'+bytes([60+i%12,0])
t+=b'\0\xff\x2f\0'
open(d+'/lang.mid','wb').write(b'MThd'+struct.pack('>IHHH',6,1,2,250)+b'MTrk'+struct.pack('>I',len(t))+t+
    b'MTrk\0\0\0\x0d\0\x91\x40\x40\xbf\x20\x81\x40\0\0\xff\x2f\0')
print('MIDI-Spur', len(t), 'Byte')
P
mmd -i $P ::ZT
n=1; for z in 202612011700 202612021000 202612021800 202612050900; do echo x > $S/f$n.txt; touch -t $z $S/f$n.txt; mcopy -m -i $P $S/f$n.txt ::ZT/; n=$((n+1)); done
mcopy -i $P ::CONFIG.SYS $S/c; ON=SB16.SYS python3 -I "$D/schalter.py" $S/c; mcopy -o -i $P $S/c ::CONFIG.SYS; mcopy -i $P $S/lang.mid ::LANG.MID
printf 'DIR /O:D C:\\ZT > C:\\O\\DIR\nDEVLOAD /L > C:\\O\\DEV\nC:\\IPC > C:\\O\\IPC\nECHO x > C:\\O\\M1\nPLAY /Q /FM C:\\LANG.MID > C:\\O\\PLAY\nECHO x > C:\\O\\M2\n' > $S/a.txt
cp ipc.exe $S/ipc.exe
PUT=$S/ipc.exe bash "$D/ft.sh" z_$v $S/hd.img $S/a.txt 60 -audiodev none,id=a -device sb16,audiodev=a -device adlib,audiodev=a -rtc base=2026-12-30T12:00:00
o=r_z_$v; zeig $o/o/DIR; zeig $o/o/IPC; zeig $o/o/PLAY
mcopy -m -i $o/hd.img@@32256 ::O/M1 $S/m1; mcopy -m -i $o/hd.img@@32256 ::O/M2 $S/m2
echo "MIDI spielte $(( $(stat -c %Y $S/m2) - $(stat -c %Y $S/m1) )) s"
