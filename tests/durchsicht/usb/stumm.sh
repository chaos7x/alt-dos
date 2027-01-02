# SPDX-License-Identifier: GPL-2.0-or-later
# stumm.sh MACKE UHCI|EHCI|XHCI : Start mit einem USB-Speicher, der nicht oder
# nur halb antwortet (fakestick.py, dort die Macken). Zeigt die Startzeit, die
# Befehle, die das Geraet sah, und die Meldungen. SYS=datei: diese USBSTOR.SYS.
# DL=1: USBSTOR.SYS erst mit DEVLOAD laden; die Meldung und DEVLOAD /L kommen dazu.
. "$(dirname "$0")/../umgebung.sh"; B=$1; HC=${2:-XHCI}
case $HC in UHCI) C=piix3-usb-uhci ;; EHCI) C=usb-ehci ;; XHCI) C=qemu-xhci ;; esac
cd "$(mktemp -d "$PWD/s_${B%=*}.XXXX")" || exit 1; pwd
cp --sparse=always ${HD:-$BAUM/build/atdos-hd.img} hd.img; I=hd.img@@32256
truncate -s 64M st.img; mkfs.fat -F16 st.img >/dev/null; echo hallo > H.TXT; mcopy -i st.img H.TXT ::/
mmd -i $I ::/O; [ -n "$SYS" ] && mcopy -o -i $I "$SYS" ::/DOS/SYSTEM/USBSTOR.SYS
mtype -i $I ::/CONFIG.SYS > cfg; printf "DEVICE=USBD.SYS\r\nDEVICE=$HC.SYS\r\n${DL:+REM }DEVICE=USBSTOR.SYS\r\nSET PROCFS=C:\\\\PROC\r\n" >> cfg; mcopy -o -i $I cfg ::/CONFIG.SYS
printf '%s\r\n' '@ECHO OFF' 'TYPE C:\PROC\UPTIME > C:\O\U0' ${DL:+'DEVLOAD USBSTOR.SYS > C:\O\DL' 'DEVLOAD /L > C:\O\DLL'} 'TYPE E:\H.TXT > C:\O\H' 'COPY E:\H.TXT E:\H2.TXT > C:\O\C' 'TYPE C:\PROC\UPTIME > C:\O\U1' \
  'DIR E: > C:\O\D' 'TYPE C:\PROC\UPTIME > C:\O\U2' 'DMESG > C:\O\DM' 'ECHO x > C:\O\DONE' > a.cmd; mcopy -o -i $I a.cmd ::/AUTOEXEC.CMD
PO=$((20000 + RANDOM % 20000)); python3 -I "$T/fakestick.py" $PO st.img "$B" > stick.txt 2>&1 & S=$!; sleep 1
qemu-system-i386 -m 32 -display none -monitor unix:mon,server,nowait -drive file=hd.img,format=raw,if=ide,cache=unsafe \
  -device $C,id=u -chardev socket,id=c,host=127.0.0.1,port=$PO -device usb-redir,chardev=c,bus=u.0 -boot c > q.log 2>&1 & P=$!
for i in $(seq ${MAX:-600}); do mtype -i $I ::/O/DONE >/dev/null 2>&1 && break; kill -0 $P 2>/dev/null || break; sleep .5; done
echo "screendump s.ppm" | socat - unix:mon >/dev/null; sleep 1; kill $P $S 2>/dev/null; wait $P 2>/dev/null; cat q.log
mkdir o; mcopy -n -i $I '::/O/*' o/ 2>/dev/null
echo "Sekunden nach dem Start: AUTOEXEC $(cut -d' ' -f1 o/U0), Datei gelesen und kopiert $(cut -d' ' -f1 o/U1), DIR $(cut -d' ' -f1 o/U2)"
[ -n "$DL" ] && zeig o/DL && zeig o/DLL | grep -i usbstor
echo "Datei: $(tr -d '\r\n' < o/H)"; cut -c8- stick.txt | uniq -c | head -${ZEIL:-25}; zeig o/DM | grep -i "usb\|^.\?E:"
