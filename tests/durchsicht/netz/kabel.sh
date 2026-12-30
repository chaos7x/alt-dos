# SPDX-License-Identifier: GPL-2.0-or-later
# kabel.sh NAME : Gast an einem Kabel mit gegen.py (DHCP, Router mit zwei
# Praefixen, DNS ohne Antwort, Umzug einer Adresse auf eine andere Karte)
. "$(dirname "$0")/../umgebung.sh"; N=$1; A=$BAUM/build/atdos-hd.img
S=$(mktemp -d "$W/k_$N.XXXX"); P=${PORT:-$((20000 + $$ % 20000))}; Q=$((P + 1))
KN=RTL8139 KQ=rtl8139; [ "$KARTE" = ne2000 ] && { KN=NE2000; KQ=ne2k_isa,iobase=0x300,irq=10; }
mtype -i $A@@32256 ::/CONFIG.SYS | tr -d '\r' | sed "s/^REM DEVICE=$KN.SYS.*/DEVICE=$KN.SYS/;s!^REM DEVICE=TCPIP.SYS.*!DEVICE=TCPIP.SYS!;s/^DEVICE=SB16.SYS/REM X/;s/\$/\r/" > $S/config.sys
cat > $S/s.txt <<C
p $S/config.sys CONFIG.SYS
w 24
t ping -n 2 10.9.9.9 > c:\\o\\p1.txt
w 4
t ipconfig /all > c:\\o\\ip.txt
w 1
t ipconfig /all
w 1
s ip
t ping -n 1 tot
w 2
k ctrl-c
t ping -n 1 gut > c:\\o\\dns.txt
w 14
t ping -n 2 10.9.9.9 > c:\\o\\p2.txt
w 6
t ipconfig /all > c:\\o\\ip2.txt
w 7
C
python3 -I "$T/gegen.py" $P $Q 70 > $S/gegen.txt & G=$!
python3 -I "$D/k.py" kabel_$N $A $S/s.txt -netdev socket,id=n,udp=127.0.0.1:$P,localaddr=127.0.0.1:$Q -device $KQ,netdev=n
wait $G; O=r_kabel_$N/o
echo "== $N"; for f in p1 dns p2 ip ip2; do echo "-- $f"; zeig $O/$f.txt; done; cat $S/gegen.txt; ls $PWD/r_kabel_$N/*.png
