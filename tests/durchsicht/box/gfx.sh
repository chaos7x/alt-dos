# SPDX-License-Identifier: GPL-2.0-or-later
# gfx.sh NAME ANZEIGE KARTE TREIBER.SYS [BITS BREITE HOEHE] : R_CTL, R_GDI, R_USER
# (docs/WIN16-TEST.md) auf dem P3B-F in 86Box mit dem Grafiktreiber. Danach die
# LOG-Dateien zweier Laeufe mit tools/w16cmp.py oder cmp vergleichen.
# REIHEN="R_GD2 R_PAL" waehlt andere Reihen,
# TR = eigene Treiberdatei, R3=0 nur Ring 0, NVR = fertiges nvr-Verzeichnis
. "$(dirname "$0")/../umgebung.sh"; N=$1; DP=$2; K=$3; SYS=$4; BIT=${5:-8}; BR=${6:-800}; HO=${7:-600}; TR=${TR:--}
[ "$TR" = - ] || TR=$(realpath "$TR"); V=$(mktemp -d "$PWD/g_$N.XXXX") || exit 1; ln -sfn "$V" g_$N
[ -n "$NVR" ] && cp -rL "$NVR" "$V/nvr"; cd "$V"; pwd; mkdir o; P=hd.img@@32256
sed "s/^gfxcard = .*/gfxcard = $K/;s/^mem_size.*/mem_size = 65536/" "$T/p3.cfg" > 86box.cfg
cp --sparse=always $BAUM/build/atdos-hd.img hd.img; mmd -i $P ::T
[ "$TR" = - ] || mcopy -o -i $P $TR ::DOS/SYSTEM/$SYS
REIHEN=${REIHEN:-R_CTL R_GDI R_USER}; mmd -i $P ::T/GDI ::T/TXT ::T/MF
for f in $(printf '%s.EXE ' $REIHEN) R_TEST.FON; do mcopy -o -i $BAUM/build/w16ref.img ::$f o/$f; mcopy -o -i $P o/$f ::T; rm o/$f; done
mtype -i $P ::CONFIG.SYS > C; sed -i "s/^REM DEVICE=$SYS/DEVICE=$SYS/;s/^BASEDEV=NCR/REM &/;s/^DEVICE=SB16/REM &/" C; mcopy -o -i $P C ::CONFIG.SYS
printf '[display]\r\nBitsPerPixel=%s\r\nwidth=%s\r\nheight=%s\r\n' $BIT $BR $HO > S; mcopy -o -i $P S ::DOS/SYSTEM.INI
{ printf '@ECHO OFF\r\nPATH C:\\DOS\\COMMAND;C:\\DOS;C:\\\r\nCD \\T\r\nSET GUITRACE=1\r\n'; [ "$R3" = 0 ] && printf 'SET GUIRING3=0\r\n'
for r in $REIHEN; do printf 'GUI C:\\T\\%s.EXE /X\r\n' $r; done; printf 'DMESG > C:\\T\\DM.TXT\r\nECHO x > C:\\FERTIG.TXT\r\n'; } > A; mcopy -o -i $P A ::AUTOEXEC.CMD
Xvfb :$DP -screen 0 1280x1024x24 >/dev/null 2>&1 & XV=$!; sleep 1; export DISPLAY=:$DP; mkfifo fifo; tail -f fifo > >(SDL_AUDIODRIVER=dummy script -qfc "echo \$\$ > box.pid; exec $BOX86 -P $PWD -R $ROMS" /dev/null > out.txt 2>&1) & TP=$!
R=nein; for i in $(seq 100); do sleep 3; [ $i -lt 12 ] && [ -z "$NVR" ] && xdotool key F1 2>/dev/null
 [ $((i%4)) = 0 ] && import -window root o/b$i.png 2>/dev/null
 mdir -b -i $P ::FERTIG.TXT 2>/dev/null | grep -q FERTIG && { R=fertig; sleep 2; break; }; done
echo exit > fifo; sleep 3; kill $(cat box.pid) $TP $XV 2>/dev/null; mcopy -n -i $P '::T/*.TXT' '::T/*.LOG' o/ 2>/dev/null
echo "== $N $R $((i*3))s"; iconv -f cp437 -t utf8 o/DM.TXT | grep GTEST | tail -1; grep -a 'DDI\|2D-Ein\|Fehler' o/GUI.LOG | head -4; ls o | tr '\n' ' '
