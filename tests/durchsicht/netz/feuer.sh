# SPDX-License-Identifier: GPL-2.0-or-later
# feuer.sh NAME : FIREWALL SAVE mit einer Regeldatei ueber 4 KB
. "$(dirname "$0")/../umgebung.sh"; N=$1; A=$BAUM/build/atdos-hd.img; S=$(mktemp -d "$W/f_$N.XXXX")
KN=RTL8139 KQ=rtl8139; [ "$KARTE" = ne2000 ] && { KN=NE2000; KQ=ne2k_isa,iobase=0x300,irq=10; }
mtype -i $A@@32256 ::/CONFIG.SYS | tr -d '\r' | sed "s/^REM DEVICE=$KN.SYS.*/DEVICE=$KN.SYS/;s!^REM DEVICE=TCPIP.SYS.*!DEVICE=TCPIP.SYS!;s/\$/\r/" > $S/config.sys
python3 -c "open('$S/fw','w').write(''.join('; Zeile %04d mit einer Bemerkung, die bleiben soll\r\n'%i for i in range(150))+'ALLOW NC.EXE TCP 7777\r\n; ENDE\r\n')"
cat > $S/s.txt <<C
p $S/config.sys CONFIG.SYS
p $S/fw FW.INI
w 22
t firewall /load c:\\fw.ini
w 2
t firewall save c:\\fw.ini > c:\\o\\sv.txt
w 2
t copy c:\\fw.ini c:\\o\\fw.ini
w 7
s bild
C
python3 -I "$D/k.py" feuer_$N $A $S/s.txt -netdev user,id=n -device $KQ,netdev=n
cd r_feuer_$N/o; echo "== $N"; zeig sv.txt; wc -c < fw.ini; grep -c Zeile fw.ini; grep '7777\|ENDE' fw.ini
