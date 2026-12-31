# SPDX-License-Identifier: GPL-2.0-or-later
# prog.sh NAME QUELLE.c : baut ein Win16-Programm mit der Protokollschicht aus
# gui/demo/ (braucht einen gebauten Baum in $QUELL) und startet es unter $BAUM
# in QEMU; Protokolle und C:\O -> r_NAME/. NETZ=1: mit RTL8139 und TCPIP
# (Adresse vom DHCP-Server in QEMU), KARTE=ne2000 fuer 5.x
. "$(dirname "$0")/../umgebung.sh"; v=$1; Q=$(realpath "$T/$2" 2>/dev/null || realpath "$OLDPWD/$2"); G=$QUELL/build
V=$(mktemp -d "$PWD/r_$v.XXXX"); ln -sfn "$V" "r_$v"; cd "$V"; P=hd.img@@32256; mkdir o
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -wcd=303 -i=$WATCOM/h/win -i=$QUELL/gui/demo -fo=prog.o "$Q" || exit 1
python3 $QUELL/tools/w16imp.py prog.o $G/w16log.o $G/w16crt.o > prog.lnk
wlink option quiet format windows name prog.exe option stack=8192, heapsize=4096 option nodefaultlibs file $G/w16crt.o,prog.o,$G/w16log.o @prog.lnk || exit 1
cp --sparse=always $BAUM/build/atdos-hd.img hd.img; mmd -i $P ::O; mcopy -o -i $P prog.exe ::PROG.EXE
printf '[display]\r\nBitsPerPixel=%s\r\nwidth=640\r\nheight=480\r\n' ${BPP:-4} > S.INI; mcopy -o -i $P S.INI ::DOS/SYSTEM.INI
printf '@ECHO OFF\r\nGUI C:\\PROG.EXE /X\r\nECHO x > C:\\FERTIG.TXT\r\nSHUTDOWN /NOW\r\n' > A.CMD; mcopy -o -i $P A.CMD ::AUTOEXEC.CMD
ND=rtl8139; [ "$KARTE" = ne2000 ] && { K=NE2000.SYS; ND=ne2k_isa,iobase=0x300,irq=10; }
[ "$NETZ" ] && { mtype -i $P ::CONFIG.SYS | tr -d '\r' | sed 's/^REM DEVICE='${K=RTL8139.SYS}'.*/DEVICE='$K'/;s/^REM DEVICE=TCPIP.SYS.*/DEVICE=TCPIP.SYS/;s/$/\r/' > C.SYS
  mcopy -o -i $P C.SYS ::CONFIG.SYS; NQ="-netdev user,id=n -device $ND,netdev=n"; }
timeout ${MAX:-170} qemu-system-i386 -m ${MB:-16} -drive file=hd.img,format=raw,if=ide,cache=unsafe -boot c -display none -no-reboot $NQ > q.txt 2>&1 & Q=$!
while kill -0 $Q 2>/dev/null; do sleep 2; mdir -b -i $P ::FERTIG.TXT 2>/dev/null | grep -q FERTIG && { sleep 3; break; }; done
kill $Q 2>/dev/null; wait $Q 2>/dev/null; mcopy -n -i $P '::O/*' o/ 2>/dev/null; mcopy -n -i $P '::PROG*.LOG' .; cat PROG*.LOG; ls -l o
