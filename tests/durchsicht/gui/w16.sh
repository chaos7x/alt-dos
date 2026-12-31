# SPDX-License-Identifier: GPL-2.0-or-later
# w16.sh NAME REIHE ... : Reihen der Win16-Testreihe (R_KRNL, R_USER ...) in
# QEMU, je Reihe ein Lauf nebeneinander; danach Vergleich mit den Werten
# von Windows 3.11. MB = Speicher (16), BPP = 4 oder 8, WININI = WIN.INI fuer
# den Lauf (etwa [Compatibility], dann WinFlags in der Kopfzeile ansehen)
# ARG = Zusatz auf der Befehlszeile (R_OL2: " /3" = nur Teil 3)
# QX = weitere Schalter fuer QEMU; R_MM bekommt SB16 und AdLib von selbst
# SCHRIFT = TrueType-Datei fuer den Lauf (R_GAP braucht Arial, nur unter /tmp)
. "$(dirname "$0")/../umgebung.sh"; v=$1; shift; MB=${MB:-16}
V=$(mktemp -d "$PWD/r_$v.XXXX"); ln -sfn "$V" "r_$v"; mkdir "$V/log"
ein() {
    mkdir "$V/$1"; cd "$V/$1"; P=hd.img@@32256
    cp --sparse=always $BAUM/build/atdos-hd.img hd.img; cp $BAUM/build/w16ref.img a.img
    printf '[display]\r\nBitsPerPixel=%s\r\nwidth=640\r\nheight=480\r\n' ${BPP:-4} > S.INI; mcopy -o -i $P S.INI ::DOS/SYSTEM.INI
    [ -z "$WININI" ] || mcopy -o -i $P "$WININI" ::DOS/WIN.INI
    [ -z "$SCHRIFT" ] || { mmd -i $P ::DOS/FONTS; mcopy -o -i $P "$SCHRIFT" ::DOS/FONTS/ARIAL.TTF; } 2>/dev/null
    X=" /X"; [ $1 = R_DISP ] && X=
    X="$X$ARG"
    printf '@ECHO OFF\r\nGUI A:\\%s.EXE%s\r\nECHO x > C:\\FERTIG.TXT\r\nSHUTDOWN /NOW\r\n' $1 "$X" > A.CMD; mcopy -o -i $P A.CMD ::AUTOEXEC.CMD
    [ $1 = R_MM ] && [ -z "$QX" ] && QX="-audiodev none,id=a -device sb16,audiodev=a -device adlib,audiodev=a"
    timeout ${MAX:-100} qemu-system-i386 -m $MB -drive file=hd.img,format=raw,if=ide,cache=unsafe -drive file=a.img,format=raw,if=floppy \
        -boot c -display none $QX -monitor unix:mon,server,nowait -no-reboot > q.txt 2>&1 & Q=$!
    s=0; while kill -0 $Q 2>/dev/null; do sleep 2; s=$((s+2)); mdir -b -i $P ::FERTIG.TXT 2>/dev/null | grep -q FERTIG && { sleep 3; break; }; done
    kill $Q 2>/dev/null; wait $Q 2>/dev/null; mcopy -n -o -i a.img "::$1*.LOG" "$V/log/" 2>/dev/null
    echo "$1: $s s, $(ls "$V/log" | grep -c "^$1")"' Protokoll'
}
for r; do ( ein $r ) & done; wait
python3 "$QUELL/tools/w16cmp.py" "$QUELL/tests/win16/soll" "$V/log" | tail -${ZEILEN:-12}
