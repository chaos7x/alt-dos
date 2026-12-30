# SPDX-License-Identifier: GPL-2.0-or-later
# web.sh NAME : WGET, CURL, FTP, NC gegen dienste.py: Weiterleitungen, 103,
# abgebrochene Verbindung, fehlende Datei, aktives FTP, zu lange Liste
. "$(dirname "$0")/../umgebung.sh"; N=$1; A=$BAUM/build/atdos-hd.img
S=$(mktemp -d "$W/w_$N.XXXX"); P=${PORT:-$((20000 + $$ % 20000))}; Q=$((P + 1)); U=http://10.0.2.2:$P
KN=RTL8139 KQ=rtl8139; [ "$KARTE" = ne2000 ] && { KN=NE2000; KQ=ne2k_isa,iobase=0x300,irq=10; }
mtype -i $A@@32256 ::/CONFIG.SYS | tr -d '\r' | sed "s/^REM DEVICE=$KN.SYS.*/DEVICE=$KN.SYS/;s!^REM DEVICE=TCPIP.SYS.*!DEVICE=TCPIP.SYS!;s/^DEVICE=SB16.SYS/REM X/;s/\$/\r/" > $S/config.sys
i=0; { echo '@ECHO OFF'; echo 'CD \O'; echo 'IPCONFIG /WAIT:20 > IPC'
for c in "WGET -O W1 $U/a/rel" "WGET -O W2 $U/a/hoch" "WGET -O W3 $U/a/dop" "WGET -O W4 $U/hint" "WGET -O W5 $U/reset" "WGET -T 66 -O W6 $U/warte" \
 "CURL -s -L -o C1 $U/a/rel" "CURL -s -L -o C2 $U/a/hoch" "CURL -s -L -o C3 $U/lang" "CURL -s -o C4 $U/hint" "CURL -s -o C5 $U/reset" "CURL -s -m 66 -o C6 $U/warte" "CURL -s -o C7 -d @\\GROSS $U/post" "NC 10.0.2.2 $P < \\REQ > N1"; do
 echo "$c"; echo "ECHO %ERRORLEVEL% ${c%% http*} ${c##*/} >> RC"; done
 echo 'ECHO alt> FEHLT.TXT'; echo "FTP -s:\\FTPCMD 10.0.2.2 $Q > FTPLOG"; echo 'NETSTAT -a > NST'; echo 'ECHO x > FERTIG'; } | sed 's/$/\r/' > $S/n.cmd
printf 'ich\r\nwort\r\nget fehlt.txt\r\nget halb.txt\r\nget da.txt\r\nprompt\r\nmdelete datei059*.txt\r\nsize ende\r\npassive\r\nget aktiv.txt\r\nbye\r\n' > $S/ftpcmd
printf 'GET /reset HTTP/1.0\r\n\r\n' > $S/req; head -c 3000 /dev/zero | tr '\0' a > $S/gross
cat > $S/s.txt <<C
p $S/config.sys CONFIG.SYS
p $S/n.cmd N.CMD
p $S/ftpcmd FTPCMD
p $S/req REQ
p $S/gross GROSS
w 25
t c:\\n
w ${ZEIT:-130}
s bild
C
python3 -I "$T/dienste.py" $P > $S/srv.txt & G=$!; trap 'kill $G' EXIT
python3 -I "$D/k.py" web_$N $A $S/s.txt -netdev user,id=n -device $KQ,netdev=n
O=r_web_$N/o; cd $O; echo "== $N"; ls; for f in *; do case ${f^^} in RC|FTPLOG) echo "-- $f"; zeig $f;; [WCN][0-9]) echo "$f: $(wc -c < $f) $(head -c 40 $f | tr -d '\r\n')";; FEHLT.TXT) echo "FEHLT.TXT: $(zeig $f)";; esac; done; cat $S/srv.txt
