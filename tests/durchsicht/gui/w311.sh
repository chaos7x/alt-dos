# SPDX-License-Identifier: GPL-2.0-or-later
# w311.sh NAME REIHE ... : Reihen der Win16-Testreihe unter echtem Windows 3.11,
# LOG-Dateien nach r_NAME. Windows und DOS liegen nicht bei:
#   W311=win.img   Platte mit C:\WINDOWS (einmal mit w311ein.sh angelegt)
#   DOS=boot.img   DOS-Startdiskette mit COMMAND.COM und COUNTRY.SYS
. "$(dirname "$0")/../umgebung.sh"; v=$1; shift
export MTOOLS_SKIP_CHECK=1
V=$(mktemp -d "$PWD/r_$v.XXXX"); ln -sfn "$V" "r_$v"
ein() {
    mkdir "$V/$1"; cd "$V/$1"; P=hd.img@@32256; k=$(echo $1 | tr A-Z a-z)
    cp --sparse=always "$W311" hd.img; cp "$DOS" a.img; chmod u+w a.img
    mcopy -o -i $P $BAUM/build/$k.exe ::T/$1.EXE; mmd -i $P ::T/GDI ::T/TXT ::T/MF 2>/dev/null
    [ ! -f $BAUM/build/r_test.fon ] || mcopy -o -i $P $BAUM/build/r_test.fon ::T/R_TEST.FON
    [ ! -f $BAUM/build/r_zus.ttf ] || mcopy -o -i $P $BAUM/build/r_zus.ttf ::T/R_ZUS.TTF
    printf '@ECHO OFF\r\nPROMPT $P$G\r\nSET TEMP=C:\\T\r\nPATH C:\\WINDOWS;A:\\\r\nIF EXIST C:\\SHARE.EXE C:\\SHARE.EXE\r\nC:\r\nCD \\T\r\nWIN %s C:\\T\\%s.EXE /X%s\r\nECHO x > C:\\FERTIG.TXT\r\n' "$WMODE" $1 "$ARG" > A.BAT
    mcopy -o -i a.img A.BAT ::AUTOEXEC.BAT
    timeout ${MAX:-150} qemu-system-i386 -m 16 -drive file=hd.img,format=raw,if=ide,cache=unsafe -drive file=a.img,format=raw,if=floppy \
        -boot a -display none $QX -monitor unix:mon,server,nowait > q.txt 2>&1 & Q=$!
    s=0; while kill -0 $Q 2>/dev/null; do sleep 2; s=$((s+2)); mtype -i $P "::T/$1.LOG" 2>/dev/null | grep -aq '^# Ende' && { sleep 2; break; }; done
    [ $s -lt ${MAX:-150} ] || echo "$1: Zeit abgelaufen"
    kill $Q 2>/dev/null; wait $Q 2>/dev/null; mcopy -n -o -i $P "::T/$1*.LOG" "$V/" 2>/dev/null; echo "$1: $s s"
}
for r; do ( ein $r ) & done; wait
