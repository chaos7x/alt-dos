# SPDX-License-Identifier: GPL-2.0-or-later
# speicher.sh NAME : Segmente bei vollem Speicher verkleinern (4 MB), EMS mit
# ueberlappten Bereichen, Groesse in SWAPPATH=, Auslagerungsdatei ohne Platz
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}; I=$BAUM/build/atdos-hd.img
nasm -f bin -o emsueb.com "$T/emsueb.asm" || exit 1
[ speicher.exe -nt "$T/speicher.c" ] || bash "$D/sdkprog.sh" "$T/speicher.c" || exit 1
printf 'p speicher.exe SPEICHER.EXE\np emsueb.com EMSUEB.COM\nw 16\nt c:\\speicher > c:\\o\\sp\nw 6\nt c:\\emsueb > c:\\o\\ems\nw 8\ns ende\n' > sp.txt
sw() {  # FALL ZEILE FREI-KB (0 = alles)
    S=$(mktemp -d "$PWD/sw_$1_$v.XXXX"); cp --sparse=always "$I" $S/hd.img; P=$S/hd.img@@32256
    mcopy -i $P ::CONFIG.SYS $S/c; { grep -avi '^SWAPPATH' $S/c | tr -d '\032'; [ -n "$2" ] && printf 'SWAPPATH=%s\r\n' "$2"; } > $S/d; mcopy -o -i $P $S/d ::CONFIG.SYS
    if [ $3 != 0 ]; then f=$(mdir -i $P ::/ | tr -d ' .,' | sed -n 's/bytesfree//p'); head -c $((f - $3 * 1024)) /dev/zero | mcopy -i $P - ::VOLL.BIN; fi
    timeout 25 qemu-system-i386 -m 4 -display none -drive file=$S/hd.img,format=raw,if=ide,cache=unsafe -boot c 2>/dev/null
    dd if=$S/hd.img of=$S/p.img bs=32256 skip=1 status=none
    o=::SWQ; [ -n "$2" ] || o=::SWAP
    echo "SWAPPATH=${2:-(ohne)}, frei ${3/#0/viel}: $(mdir -a -i $P $o 2>/dev/null | grep -i '^swapper' || echo keine Datei) | $(fsck.fat -n $S/p.img | grep -iv '^fsck\|files\|dirty bit' | head -3 | tr '\n' ' ')"
}
python3 "$D/k.py" sp_$v "$I" sp.txt -m 4 &
sw a 'C:\SWQ 100000' 0 & sw b 'C:\SWQ 65532' 0 & sw c 'C:\SWQ 5000' 0 & sw d 'C:\SWQ 16384' 2048 & sw e '' 6000 & sw f '' 1500 &
wait; cat r_sp_$v/o/sp r_sp_$v/o/ems
