# SPDX-License-Identifier: GPL-2.0-or-later
# farbe.sh NAME : Farbtiefe zur Laufzeit wechseln (farbe.c), danach muessen
# 16-Farben-DIBs und Vollpinsel ihre Farben behalten. Eine Zeile je Wechsel.
# QEMU, rund 60 s; KARTE="-vga vmware" (mit VMSVGA.SYS) statt der Vorgabe
. "$(dirname "$0")/../umgebung.sh"; v=$1
B=$(mktemp -d "$PWD/b_$v.XXXX"); cd "$B"; I=$B/hd.img; P=$I@@32256
GUI=1 bash "$D/sdkprog.sh" "$T/farbe.c" || exit 1
cp --sparse=always $BAUM/build/atdos-hd.img $I; mcopy -o -i $P farbe.exe ::FARBE.EXE
printf '[display]\r\nBitsPerPixel=4\r\nwidth=640\r\nheight=480\r\n' > S.INI; mcopy -o -i $P S.INI ::DOS/SYSTEM.INI
case "$KARTE" in *vmware*) mcopy -i $P ::CONFIG.SYS C.SYS; ON=VMSVGA.SYS python3 "$D/schalter.py" C.SYS; mcopy -o -i $P C.SYS ::CONFIG.SYS;; esac
{ printf 'w 14\nt gui c:\\farbe.exe\nw 9\ns b0\n'; for i in $(seq 12); do printf 'k spc\nw 2\ns vor\nv 20 0\nw 1\ns b%d\n' $i; done; } > st
# zweimal ablichten: -vga vmware stellt den Modus erst mit dem naechsten Bild um
python3 "$D/k.py" $v $I st ${KARTE:--vga std}
python3 - r_$v <<'Z'
import sys
from PIL import Image
T=['4 (Start)',32,16,8,32,8,16,4,16,4,8,4,32]
S=[0,0x800000,0x8000,0x808000,0x80,0x800080,0x8080,0xC0C0C0,0x808080,0xFF0000,0xFF00,0xFFFF00,0xFF,0xFF00FF,0xFFFF,0xFFFFFF]
for n,t in enumerate(T):
    b=Image.open('%s/b%d.png'%(sys.argv[1],n)).convert('RGB'); f=[]
    for z,y in ('DIB',108),('Pinsel',124):
        for i,s in enumerate(S):
            p=b.getpixel((i*16+8,y))
            if max(abs(a-c) for a,c in zip(p,(s>>16,s>>8&255,s&255)))>8: f.append('%s %06X=%02X%02X%02X'%((z,s)+p))
    print('Bit',t,b.size,'ok' if not f else '%d falsch: %s'%(len(f),' '.join(f[:6])))
Z
