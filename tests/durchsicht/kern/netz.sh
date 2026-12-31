# SPDX-License-Identifier: GPL-2.0-or-later
# netz.sh NAME : 40 Programmstarts von einem Netzlaufwerk (FX und NE im Wechsel, BEFEHL=), danach
# muss es noch lesbar sein und der Server keine Datei mehr offen haben.
# EIGEN=DATEI: diese Befehle statt der Starts, SERVER=ORDNER: dessen Inhalt auf die Freigabe
# KARTE=ne2000 fuer 5.x (dort auch BEFEHL="NFX NFX"), ZEIT= Sekunden fuer die Starts
# Braucht root und samba (smbd auf 127.0.0.1:445, Kennwort nur fuer den Test)
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}; A=$BAUM/build/atdos-hd.img; P=$A@@32256
S=$(mktemp -d "$W/smb.XXXX"); mkdir "$S/d" "$S/l"; chmod 755 "$S"; chmod 777 "$S/d"
id atprobe >/dev/null 2>&1 || useradd -M -s /usr/sbin/nologin atprobe
cat > "$S/smb.conf" <<C
[global]
 workgroup = TEST
 interfaces = lo
 bind interfaces only = yes
 pid directory = $S/l
 lock directory = $S/l
 state directory = $S/l
 cache directory = $S/l
 private dir = $S/l
 ncalrpc dir = $S/l/nc
 log file = $S/smb.log
[daten]
 path = $S/d
 read only = no
 force user = root
C
printf 'geheim123\ngeheim123\n' | smbpasswd -c "$S/smb.conf" -s -a atprobe >/dev/null
mcopy -n -i $P ::/DOS/COMMAND/UPTIME.EXE "$S/d/NFX.EXE"; mcopy -n -i $P ::/DEMO/HELLO.COM "$S/d/NCOM.COM"
cp $BAUM/build/${NE:-os2neu.exe} "$S/d/NNE.EXE"
echo lesbar > "$S/d/T.TXT"; chmod 666 "$S"/d/*
(exec 3<>/dev/tcp/127.0.0.1/445) 2>/dev/null && { echo "Auf Port 445 laeuft schon ein Server, erst beenden (sonst antwortet mal der eine, mal der andere)"; exit 1; }
smbd -F -s "$S/smb.conf" >/dev/null 2>&1 & B=$!; trap 'kill $B 2>/dev/null' EXIT
N=RTL8139 Q=rtl8139; [ "$KARTE" = ne2000 ] && { N=NE2000; Q=ne2k_isa,iobase=0x300,irq=10; }
mtype -i $P ::/CONFIG.SYS | tr -d '\r' | sed "s/^REM DEVICE=$N.SYS.*/DEVICE=$N.SYS/;s!^REM DEVICE=TCPIP.SYS.*!DEVICE=TCPIP.SYS!;s/^DEVICE=SB16.SYS/REM X/;s/\$/\r/" > "$S/config.sys"
{ printf '@ECHO OFF\r\nN:\r\n'
  set -- ${BEFEHL:-NFX NNE}
  for i in $(seq ${LAEUFE:-40}); do printf "$1 > C:\\\\O\\\\L$i.TXT\r\n"; set -- "$@" "$1"; shift; done
  printf 'TYPE T.TXT > C:\\O\\TYPE.TXT\r\nDIR N: > C:\\O\\DIR.TXT\r\nC:\r\nECHO x > C:\\O\\FERTIG.TXT\r\n'; } > "$S/n.cmd"
[ -n "$EIGEN" ] && sed 's/$/\r/' "$EIGEN" > "$S/n.cmd"
[ -n "$SERVER" ] && cp -r "$SERVER"/. "$S/d/" && chmod -R a+rwX "$S/d"
cat > "$S/s.txt" <<C
p $S/config.sys CONFIG.SYS
p $S/n.cmd N.CMD
w ${START:-25}
t net use n: \\\\10.0.2.2\\daten geheim123 /user:atprobe
w 6
t c:\\n
w ${ZEIT:-60}
s bild
C
( sleep $((${START:-25} + 6 + ${ZEIT:-60})); smbstatus -s "$S/smb.conf" -L > "$S/offen.txt" 2>/dev/null ) & W2=$!
python3 -I "$D/k.py" netz_$v $A "$S/s.txt" -netdev user,id=n -device $Q,netdev=n
wait $W2; kill $B; wait $B 2>/dev/null
O=r_netz_$v/o; echo "== $v: gelaufen $(find $O/ -name 'L*.TXT' -size +0 | wc -l) von ${LAEUFE:-40}, am Server noch offen: $(grep -c "$S/d" "$S/offen.txt")"
zeig $O/TYPE.TXT; ls $O | tail -3; cat "$S/offen.txt" | head
