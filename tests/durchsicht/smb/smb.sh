# SPDX-License-Identifier: GPL-2.0-or-later
# smb.sh NAME NR : Netzlaufwerk gegen Samba (NR 1-9 waehlt Adresse und Port, mehrere
# Laeufe duerfen nebeneinander laufen). ENC=1 verschluesselt (Pflicht; CIPHER=AES-256-GCM
# oder AES-128-CCM waehlt das Verfahren), SCHNITT=BYTES trennt
# (SPEICHER=MB) die Verbindung einmal mitten im Kopieren, KARTE=ne2000 fuer 5.x. Braucht root und samba.
. "$(dirname "$0")/../umgebung.sh"; v=$1; N=${2:-1}; A=$BAUM/build/atdos-hd.img; P=$A@@32256
S=$(mktemp -d "$W/smb.XXXX"); mkdir "$S/d" "$S/l" "$S/k" "$S/m"; chmod 755 "$S"; IP=10.77.0.$N; Q=$((4450 + N))
id atprobe >/dev/null 2>&1 || useradd -M -s /usr/sbin/nologin atprobe
mount -t tmpfs -o size=1m,mode=777 tmpfs "$S/k"
cat > "$S/smb.conf" <<C
[global]
 workgroup = TEST
 interfaces = lo
 bind interfaces only = yes
 smb ports = $Q
 pid directory = $S/l
 lock directory = $S/l
 state directory = $S/l
 cache directory = $S/l
 private dir = $S/l
 ncalrpc dir = $S/l/nc
 log file = $S/smb.log
 force user = root
 read only = no
 mangled names = no
${ENC:+ server smb encrypt = required${CIPHER:+
 server smb3 encryption algorithms = $CIPHER}
 server min protocol = SMB3}
[daten]
 path = $S/d
[Meine Daten]
 path = $S/m
[klein]
 path = $S/k
C
printf 'geheim123\ngeheim123\n' | smbpasswd -c "$S/smb.conf" -s -a atprobe >/dev/null
python3 -I - "$S" <<'C'
import sys, os, random
S = sys.argv[1]; d = S + '/d/'
random.seed(5); g = random.randbytes(2500000)
open(S + '/GROSS.BIN', 'wb').write(g); os.utime(S + '/GROSS.BIN', (1783944000,) * 2)
os.mkdir(d + 'V'); os.mkdir(d + 'VIELE'); os.mkdir(d + 'WEG')
for i in '123': open(d + 'WEG/W' + i + '.TXT', 'w').write('weg')
os.mkdir(d + 'VOLL'); open(d + 'VOLL/X', 'w').write('x')
def h(n):
    x = 0
    for c in n.upper(): x = (x * 33 + ord(c)) & 0xFFFF
    return x
c = open(S + '/v.cmd', 'w')
for i in range(20):
    n = 'Langer Dateiname %02d.txt' % i
    open(d + 'V/' + n, 'w').write(n + '\r\n')
    c.write('TYPE N:\\V\\LA%04X~1.TXT >> C:\\O\\KURZ.TXT\n' % h(n))
open(d + 'V/LANGER~1.TXT', 'w').write('der echte\r\n')
for i in range(3000): open(d + 'VIELE/Datei Nummer %04d.txt' % i, 'w').close()
os.utime(d + 'V/Langer Dateiname 00.txt', (1783944000,) * 2)     # 13.07.2026 12:00 UTC = 14:00
C
chmod -R a+rwX "$S/d" "$S/m"
smbd -F -s "$S/smb.conf" >/dev/null 2>&1 & B=$!
python3 -I "$(dirname "$0")/schnitt.py" $IP:445 $Q ${SCHNITT:-0} > "$S/schnitt.txt" & G=$!
trap 'kill $B $G 2>/dev/null; wait 2>/dev/null; umount "$S/k"' EXIT
KN=RTL8139 KQ=rtl8139; [ "$KARTE" = ne2000 ] && { KN=NE2000; KQ=ne2k_isa,iobase=0x300,irq=10; }
mtype -i $P ::/CONFIG.SYS | tr -d '\r' | sed "s/^REM DEVICE=$KN.SYS.*/DEVICE=$KN.SYS/;s!^REM DEVICE=TCPIP.SYS.*!DEVICE=TCPIP.SYS!;s/^DEVICE=SB16.SYS/REM X/;s/\$/\r/" > "$S/config.sys"
r() { printf '%s\n' "$1" "IF ERRORLEVEL 1 ECHO Fehler: $2 >> ERG.TXT" "IF NOT ERRORLEVEL 1 ECHO gut: $2 >> ERG.TXT"; }
{ echo '@ECHO OFF'; echo 'C:'; echo 'CD \O'
  echo 'COPY C:\GROSS.BIN N:\GROSS.BIN'; echo 'COPY N:\GROSS.BIN C:\ZURUECK.BIN'
  echo 'DIR N:\V > DV.TXT'; echo 'TYPE N:\V\LANGER~1.TXT > ECHT.TXT'
  cat "$S/v.cmd"
  echo 'DIR N:\VIELE > VIELE.TXT'
  echo 'RD N:\VOLL > RD.TXT'
  for i in 1 2 3; do echo "DEL N:\\WEG\\W$i.TXT"; done; echo 'RD N:\WEG'       # verschluesselt blieb alles stehen
  r "NET USE O: \"\\\\$IP\\Meine Daten\" geheim123 /USER:atprobe" 'Freigabe mit Leerzeichen'
  echo 'ECHO hallo > O:\DA.TXT'
  echo "NET USE P: \\\\$IP\\klein geheim123 /USER:atprobe"
  echo 'COPY C:\GROSS.BIN P:\GROSS.BIN > PLATTE.TXT'
  echo 'NET USE > USE.TXT'; echo 'COPY \DOS\SYSTEM\NETUSE.LST N.LST'; echo 'NET STATISTICS WORKSTATION > STAT.TXT'
  echo 'NET USE O: /DELETE'; echo 'NET USE P: /DELETE'
  r "SMBCLI \\\\$IP\\daten -U atprobe%geheim123 -c \"get GROSS.BIN CLI.BIN; put CLI.BIN CLI.BIN; dir *.*\" > CLI.TXT" 'SMBCLI get/put'
  r "SMBCLI \\\\$IP\\klein -U atprobe%geheim123 -c \"put CLI.BIN CLI.BIN\" >> CLI.TXT" 'SMBCLI put auf volle Platte'
  echo 'ECHO x > FERTIG.TXT'; } | sed 's/$/\r/' > "$S/n.cmd"
cat > "$S/s.txt" <<C
p $S/config.sys CONFIG.SYS
p $S/n.cmd N.CMD
p $S/GROSS.BIN GROSS.BIN
w ${START:-25}
t net use n: \\\\$IP\\daten geheim123 /user:atprobe
w 6
t c:\\n
w ${ZEIT:-95}
s bild
w 7
C
python3 -I "$D/k.py" smb_$v $A "$S/s.txt" -m ${SPEICHER:-16} -netdev user,id=n -device $KQ,netdev=n
O=r_smb_$v/o; echo "== $v"; zeig $O/ERG.TXT; cat "$S/schnitt.txt"; zeig $O/RD.TXT; zeig $O/PLATTE.TXT; ls $O/FERTIG.TXT
cmp "$S/GROSS.BIN" "$S/d/GROSS.BIN" && echo "Server: gleich"; if [ -e "$S/d/WEG" ]; then echo "Fehler: nicht geloescht: WEG $(ls "$S/d/WEG" | tr '\n' ' ')"; else echo "Server: geloescht"; fi; cmp "$S/GROSS.BIN" "$S/d/CLI.BIN" && echo "SMBCLI: gleich"
mcopy -n -i r_smb_$v/hd.img@@32256 ::/ZURUECK.BIN "$S/z.bin" && cmp "$S/GROSS.BIN" "$S/z.bin" && echo "zurueck: gleich"
echo "Zeit am Server: $(TZ=UTC stat -c %y "$S/d/GROSS.BIN")"; zeig $O/DV.TXT | head -9
echo "Kurznamen: $(sort -u $O/KURZ.TXT | grep -c Langer) von 16, echt: $(zeig $O/ECHT.TXT)"; echo "viele: $(grep -c Datei $O/VIELE.TXT) von 3000"
zeig $O/USE.TXT; zeig $O/N.LST; zeig $O/STAT.TXT | sed -n 3,6p; zeig $O/CLI.TXT; ls "$S/m"
