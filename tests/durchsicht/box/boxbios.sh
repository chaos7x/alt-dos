# SPDX-License-Identifier: GPL-2.0-or-later
# boxbios.sh NAME ANZEIGE [MASCHINE.cfg] : BIOS-Dienste der DOS-Box (boxbios.asm),
# erst die Werte, dann blinkt der Cursor nach Modus 3 (1), hinter dem Bild (2, 3),
# CRTC 0Ah (4), nach Text (7)? Soll: 1 und 7 ja, 2 bis 4 nein. Vorgabe n386.cfg;
# am P3B-F NVR= angeben (nvr eines frueheren Laufs), sonst stoeren die F1 von lauf.sh
. "$(dirname "$0")/../umgebung.sh"; N=$1; export DP=$2; C=$(mktemp -d "$PWD/bb_$N.XXXX")
nasm -f bin -o $C/boxbios.com "$T/boxbios.asm" || exit 1
B='C:\\DOS\\SYSTEM\\BOXBIOS'
{ printf "$B > C:\\\\OUT\\\\V.TXT\nECHO x > C:\\\\OUT\\\\OK.TXT\n"; for i in 1 2 3 4 7; do printf "$B $i\n"; done; } > $C/a.txt
PUT=$C/boxbios.com bash "$T/lauf.sh" "$N" "$DP" "${3:-n386.cfg}" $C/a.txt 300 > $C/log 2>&1 & L=$!
sleep 5; for i in $(seq 100); do sleep 2; mdir -b -i r_$N/hd.img@@32256 ::OUT/OK.TXT >/dev/null 2>&1 && break; done; sleep 4
for n in 1 2 3 4 7; do for k in 0 1 2 3 4; do DISPLAY=:$DP import -window root $C/c$n$k.png; sleep .2; done; DISPLAY=:$DP xdotool key Return; sleep 4; done
wait $L; grep '^==' $C/log; zeig r_$N/o/V.TXT
python3 - $C <<'P'
import sys
from PIL import Image,ImageChops
for n in "12347":                       # nur kleine Unterschiede: der Cursor
    im=[Image.open('%s/c%s%d.png'%(sys.argv[1],n,i)).convert('L') for i in range(5)]
    b=[x for x in (ImageChops.difference(im[0],x).getbbox() for x in im[1:]) if x]
    print('Fall',n,'Cursor blinkt' if b and b[0][2]-b[0][0]<20 else 'Bild wechselt' if b else 'kein Cursor')
P
