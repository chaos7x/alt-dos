# SPDX-License-Identifier: GPL-2.0-or-later
# w311ein.sh WINDOWS-ORDNER DOS-DISKETTE.img ZIEL : richtet das eigene
# Windows 3.11 (Dateien aller Disketten oder der CD in einem Ordner) in QEMU
# ein, rund eine Minute, ohne Eingabe. Es entstehen ZIEL/win.img (Platte,
# C:\WINDOWS) und ZIEL/boot.img (Startdiskette) fuer w311.sh. Windows und
# DOS (Diskette 1 von MS-DOS 6.22) liegen nicht bei und kommen nie ins
# Repository. Braucht mtools, qemu-system-i386, socat, python3.
set -e
I=$(realpath "$1"); D=$(realpath "$2"); mkdir -p "$3"; cd "$3"
export MTOOLS_SKIP_CHECK=1; P=win.img@@32256; q() { sed 's/$/\r/'; }
cp "$D" boot.img; chmod u+w boot.img
for f in SETUP.EXE BUSETUP.EXE PACKING.LST FORMAT.COM; do mdel -i boot.img ::$f 2>/dev/null || true; done
q > CONFIG.SYS <<'X'
DEVICE=C:\INST\HIMEM.SYS /TESTMEM:OFF
DOS=HIGH
FILES=40
BUFFERS=20
STACKS=9,256
COUNTRY=049,850,A:\COUNTRY.SYS
SHELL=A:\COMMAND.COM A:\ /E:1024 /P
X
q > A.BAT <<'X'
@ECHO OFF
PROMPT $P$G
SET TEMP=C:\T
PATH C:\WINDOWS;A:\
C:
CD \INST
SETUP /H:T.SHH
ECHO x > C:\FERTIG.TXT
X
q > T.SHH <<'X'
[sysinfo]
showsysinfo=no
[configuration]
machine = ibm_compatible
display = vga
mouse = ps2mouse
keyboard = t4s0enha
language = deu
kblayout = gerdll
[windir]
c:\windows
[userinfo]
"Test"
"Test"
[dontinstall]
games
screensavers
[options]
[printers]
"HP LaserJet Series II",LPT1:
[endinstall]
configfiles = save
endopt      = exit
X
mcopy -o -i boot.img CONFIG.SYS ::; mcopy -o -i boot.img A.BAT ::AUTOEXEC.BAT
rm -f win.img; truncate -s $((262080*512)) win.img
python3 - <<'X'
import struct
f = open('win.img', 'r+b'); b = bytearray(512)      # 260/16/63, eine FAT16-Partition
b[446:462] = bytes([0x80, 1, 1, 0, 6, 15, 0x3F | (259 >> 8) << 6, 259 & 255]) + struct.pack('<II', 63, 262080 - 63)
b[510:] = b'\x55\xaa'; f.write(b)
X
mformat -i $P -T $((262080-63)) -h 16 -s 63 -H 63 -c 4 -v WIN311 ::
mmd -i $P ::INST ::T; mcopy -i $P "$I"/* ::INST/; mcopy -o -i $P T.SHH ::INST/T.SHH
rm -f mon; qemu-system-i386 -m 16 -drive file=win.img,format=raw,if=ide,cache=unsafe -drive file=boot.img,format=raw,if=floppy \
    -boot a -display none -monitor unix:mon,server,nowait > q.txt 2>&1 & Q=$!
trap 'kill $Q 2>/dev/null' EXIT
t() { for k; do echo "sendkey $k"; sleep .3; done | timeout 9 socat - unix:mon > /dev/null; }
b() { echo "screendump $PWD/$1.ppm" | timeout 3 socat - unix:mon > /dev/null; sleep .3; }
# Zwei Meldungen am Ende (Startdateien auf A: aendern? nein, also Tab;
# Hinweis auf CONFIG.WIN): steht das Bild 10 s still, bestaetigen
n=0; a=; g=0; s=0
while ! mdir -b -i $P ::FERTIG.TXT 2>/dev/null | grep -q FERTIG; do
    sleep 2; s=$((s+2)); [ $s -lt ${MAX:-600} ] || { echo "Zeit abgelaufen, siehe bild.ppm"; exit 1; }
    b bild; c=$(cksum < bild.ppm); [ "$c" = "$a" ] && g=$((g+1)) || g=0; a=$c
    [ $g -lt 5 ] || { n=$((n+1)); g=0; cp bild.ppm halt$n.ppm; [ $n = 1 ] && t tab ret || t ret; }
done
echo "fertig nach $s s, $n Meldungen"
