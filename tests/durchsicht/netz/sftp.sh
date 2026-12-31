# SPDX-License-Identifier: GPL-2.0-or-later
# sftp.sh NAME : SFTP gegen einen eigenen OpenSSH-Server auf dem Wirt
# (Pakete openssh-server, openssh-sftp-server; root): mget mit 300 Dateien,
# cd in einen Pfad ueber 300 Zeichen. KARTE=ne2000 fuer 5.x; NUTZER=NAME
# statt Schluessel ein Konto mit dem Kennwort j (6.8 und 5.x ohne SFTP -i)
. "$(dirname "$0")/../umgebung.sh"; N=$1; A=$BAUM/build/atdos-hd.img; [ -f $A ] || A=$BAUM/build/dos5-hd.img
S=$(mktemp -d "$W/s_$N.XXXX"); P=${PORT:-$((20000 + $$ % 20000))}
KN=RTL8139 KQ=rtl8139; [ "$KARTE" = ne2000 ] && { KN=NE2000; KQ=ne2k_isa,iobase=0x300,irq=10; }
ssh-keygen -q -t ed25519 -N '' -f $S/host; ssh-keygen -q -t ed25519 -N '' -C test -f $S/key
L=$(printf 'langer-ordnername-%.0s' 1 2 3 4 5 6); TIEF=$S/d/$L/$L/$L; mkdir -p $TIEF $S/d/viele; echo unten > $TIEF/unten.txt
for i in $(seq 1000 1299); do echo $i > $S/d/viele/datei-nummer-$i.txt; done
mkdir -p /run/sshd; [ -n "$NUTZER" ] && { chmod 755 $S; KENN=yes KEYS='j ret'; }
cat > $S/cfg <<C
Port $P
ListenAddress 127.0.0.1
HostKey $S/host
AuthorizedKeysFile $S/key.pub
PasswordAuthentication ${KENN:-no}
PermitRootLogin yes
StrictModes no
PidFile none
Subsystem sftp internal-sftp
C
/usr/sbin/sshd -D -f $S/cfg -E $S/log & G=$!; trap 'kill $G' EXIT
printf 'cd %s\r\nmget datei*.txt\r\ncd %s\r\ncd %s\r\ncd %s\r\npwd\r\nget unten.txt\r\nbye\r\n' $S/d/viele $S/d/$L $L $L > $S/BEF
cp $S/key $S/KEY
ANM="-i C:\\\\KEY"; [ -n "$NUTZER" ] && ANM=
printf 'MD C:\\S\nCD C:\\S\nIPCONFIG /WAIT:20 > NUL\nSFTP -P %s '"$ANM"' -b C:\\BEF %s@10.0.2.2 > C:\\O\\LOG\nECHO RC %%ERRORLEVEL%% > C:\\O\\RC\nDIR > C:\\O\\D\n' $P "${NUTZER:-$(id -un)}" > $S/a.txt
CFG="s/^REM DEVICE=$KN.SYS.*/DEVICE=$KN.SYS\r/;s/^REM DEVICE=TCPIP.SYS.*/DEVICE=TCPIP.SYS\r/" PUT="$S/KEY $S/BEF" KEYS=${KEYS-j} bash "$D/ft.sh" sftp_$N $A $S/a.txt ${FRIST:-90} -netdev user,id=n -device $KQ,netdev=n
O=r_sftp_$N/o; echo "== $N"; zeig $O/RC; grep -ac 'datei-nummer' $O/D; zeig $O/D | tail -3; zeig $O/LOG | grep -av 'datei-nummer' | cut -c1-200 | tail -12; tail -3 $S/log
