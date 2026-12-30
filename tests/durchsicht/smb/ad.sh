# SPDX-License-Identifier: GPL-2.0-or-later
# ad.sh NAME : DOMJOIN, LOGON, GPUPDATE, NET USER an einer Samba-Domaene, mit Umlauten in Name,
# Kennwort, Gruppe und Richtlinie; zuletzt mit unlesbarem SYSVOL. Braucht root, samba-ad-dc und
# winbind (python3-samba laeuft unter Ubuntu nur mit python3.12: PY=). Belegt 53, 88, 389, 445.
# KARTE=ne2000 fuer 5.x. Nicht neben smb.sh laufen lassen (winbind stoert dessen Anmeldung).
. "$(dirname "$0")/../umgebung.sh"; v=$1; A=$BAUM/build/atdos-hd.img; P=$A@@32256; PY=${PY:-/usr/bin/python3.12}
S=$(mktemp -d "$W/ad.XXXX"); chmod 755 "$S"; mkdir "$S/h" "$S/m"; chmod 777 "$S/h" "$S/m"
st() { $PY /usr/bin/samba-tool "$@" -s "$S/d/etc/smb.conf"; }
$PY /usr/bin/samba-tool domain provision --realm=ATDOS.TEST --domain=ATDOS --server-role=dc --dns-backend=SAMBA_INTERNAL \
  --adminpass=Geheim.123 --host-name=dc1 --host-ip=10.0.2.2 --targetdir="$S/d" --option="interfaces=lo" \
  --option="bind interfaces only=yes" --use-rfc2307 > "$S/prov.log" 2>&1 || { tail -3 "$S/prov.log"; exit 1; }
cat > "$S/d/etc/smb.conf" <<C
[global]
 netbios name = DC1
 realm = ATDOS.TEST
 workgroup = ATDOS
 server role = active directory domain controller
 interfaces = lo
 bind interfaces only = yes
 dns forwarder = 127.0.0.9
 lock directory = $S/d
 pid directory = $S/d
 ncalrpc dir = $S/d/nc
 state directory = $S/d/state
 cache directory = $S/d/cache
 private dir = $S/d/private
 ntp signd socket directory = $S/d/ntp
 log file = $S/samba.log
 idmap_ldb:use rfc2307 = yes
[sysvol]
 path = $S/d/state/sysvol
 read only = no
[heim]
 path = $S/h
 read only = no
 force user = root
[Meine Daten]
 path = $S/m
 read only = no
 force user = root
C
st user create jürgen 'Größe.123' --home-drive=H: --home-directory='\\dc1.atdos.test\heim' --given-name=Jürgen --surname=Müller
st user create kurt 'Gehäuse.9' --home-drive=H: --home-directory='\\dc1.atdos.test\fehlt'
st group add Köche; st group addmembers Köche jürgen
$PY - "$S" <<'C'
import sys, struct, os, ldb
from samba.samdb import SamDB
from samba.param import LoadParm
from samba.auth import system_session
S = sys.argv[1]; lp = LoadParm(); lp.load(S + '/d/etc/smb.conf')
db = SamDB(url=S + '/d/private/sam.ldb', session_info=system_session(), lp=lp); b = str(db.domain_dn())
def setze(dn, **k):
    m = ldb.Message(ldb.Dn(db, dn))
    for a, w in k.items(): m[a] = ldb.MessageElement(w, ldb.FLAG_MOD_REPLACE, a)
    db.modify(m)
setze('CN=kurt,CN=Users,' + b, **{'msDS-SupportedEncryptionTypes': '4'})       # nur RC4
# macht sonst samba_spnupdate, das mit python3.13 nicht laeuft
setze('CN=DC1,OU=Domain Controllers,' + b, servicePrincipalName=['%s/%s' % (x, y) for x in ('HOST', 'ldap') for y in ('dc1', 'dc1.atdos.test')])
g = '{31B2F340-016D-11D2-945F-00C04FB984F9}'                                    # Default Domain Policy
setze('CN=%s,CN=Policies,CN=System,%s' % (g, b), displayName='Größe der Fenster')
p = S + '/d/state/sysvol/atdos.test/Policies/' + g + '/'
def u(s): return (s + '\0').encode('utf-16-le')
def e(k, n, t, d): z = ';'.encode('utf-16-le'); return '['.encode('utf-16-le') + u(k) + z + u(n) + z + struct.pack('<I', t) + z + struct.pack('<I', len(d)) + z + d + ']'.encode('utf-16-le')
def pol(k): return struct.pack('<II', 0x67655250, 1) + e(k, 'Zahl', 4, struct.pack('<I', 7)) + e(k, 'Text', 1, u('Käse'))
for o, k in (('USER', 'Software\\Policies\\Probe'), ('MACHINE', 'Software\\Policies\\Rechner')):
    n = [x for x in os.listdir(p) if x.upper() == o]; q = p + (n[0] if n else o); os.makedirs(q, exist_ok=True)
    open(q + '/Registry.pol', 'wb').write(pol(k))
    if o == 'USER':
        os.makedirs(q + '/Preferences/Drives')
        open(q + '/Preferences/Drives/Drives.xml', 'w').write('<?xml version="1.0" encoding="utf-8"?><Drives><Drive name="M:"><Properties action="U" letter="M" label="Größe" path="\\\\dc1.atdos.test\\Meine Daten"/></Drive></Drives>')
C
chmod -R a+rX "$S/d/state/sysvol"
(exec 3<>/dev/tcp/127.0.0.1/445) 2>/dev/null && { echo "Port 445 ist belegt"; exit 1; }
setsid samba -F --no-process-group -s "$S/d/etc/smb.conf" > "$S/samba.out" 2>&1 & B=$!
trap 'kill $(cat "$S/d/samba.pid") 2>/dev/null; sleep 1' EXIT
KN=RTL8139 KQ=rtl8139; [ "$KARTE" = ne2000 ] && { KN=NE2000; KQ=ne2k_isa,iobase=0x300,irq=10; }
mtype -i $P ::/CONFIG.SYS | tr -d '\r' | sed "s/^REM DEVICE=$KN.SYS.*/DEVICE=$KN.SYS/;s!^REM DEVICE=TCPIP.SYS.*!DEVICE=TCPIP.SYS /DNS:10.0.2.2!;s/^DEVICE=SB16.SYS/REM X/;s/\$/\r/" > "$S/config.sys"
wert() { echo "ECHO == $1 >> ERG.TXT"; echo "$2 >> ERG.TXT"; }
l() { echo "ECHO == LOGON $1 >> ERG.TXT"; echo "LOGON $1 $3 < $2 >> ERG.TXT"
  for i in 3 1 0; do echo "IF ERRORLEVEL $i ECHO ab $i >> ERG.TXT"; done; }
{ echo '@ECHO OFF'; echo 'C:'; echo 'CD \O'
  wert KINIT 'KINIT Administrator@ATDOS.TEST < \A.PW'; wert DOMJOIN 'DOMJOIN ATPC'
  l kurt '\K.PW'; wert 'Policy nach kurt' 'REG QUERY HKCU\Software\Policies\Probe'; echo 'NET USE M: /DELETE'
  l jürgen '\J.PW'
  wert KLIST KLIST; wert 'NET USE' 'NET USE'
  wert 'NET USER' 'NET USER jürgen /DOMAIN'; wert 'NET GROUP' 'NET GROUP Köche /DOMAIN'; wert 'alle' 'NET USER /DOMAIN'
  echo 'SLEEP 3'; wert 'GPUPDATE /R' 'GPUPDATE /R'; echo 'SLEEP 3'; wert 'GPUPDATE /V' 'GPUPDATE /V'
  echo 'COPY \K.PW H:\TRENN.TXT'; echo 'SLEEP 4'; wert 'nach Abbruch (Kerberos)' 'COPY \J.PW H:\NACH.TXT'
  echo 'SMBCLI \\10.0.2.2\heim -U Administrator%Geheim.123 -c "put C:\A.PW WEITER.TXT" >> ERG.TXT'; echo 'SLEEP 4'
  wert 'SYSVOL weg' 'GPUPDATE'; wert 'Policy danach' 'REG QUERY HKCU\Software\Policies\Probe'
  wert 'Rechner danach' 'REG QUERY HKLM\Software\Policies\Rechner'
  echo 'ECHO x > FERTIG.TXT'; } | iconv -f utf-8 -t cp437 | sed 's/$/\r/' > "$S/n.cmd"
printf 'Geheim.123\r\n' > "$S/a.pw"; printf 'Größe.123\r\n' | iconv -f utf-8 -t cp437 > "$S/j.pw"; printf 'Gehäuse.9\r\n' | iconv -f utf-8 -t cp437 > "$S/k.pw"
cat > "$S/s.txt" <<C
p $S/config.sys CONFIG.SYS
p $S/n.cmd N.CMD
p $S/a.pw A.PW
p $S/j.pw J.PW
p $S/k.pw K.PW
w ${START:-28}
t c:\\n
w ${ZEIT:-95}
s bild
w 7
C
( for i in $(seq 300); do [ -f "$S/h/WEITER.TXT" ] && { mv "$S/d/state/sysvol/atdos.test/Policies" "$S/weg"; break; }; kill -0 $B 2>/dev/null || break; sleep .5; done ) &
# Abbruch: die Sitzungen am Server beenden, der Kunde muss sich neu anmelden
( for i in $(seq 600); do [ -f "$S/h/TRENN.TXT" ] && { sleep 1; kill $(smbstatus -s "$S/d/etc/smb.conf" -p 2>/dev/null | awk '$1 ~ /^[0-9]+$/ {print $1}'); break; }; kill -0 $B 2>/dev/null || break; sleep .3; done ) &
python3 -I "$D/k.py" ad_$v $A "$S/s.txt" -m ${SPEICHER:-16} -netdev user,id=n -device $KQ,netdev=n
O=r_ad_$v/o; echo "== $v"; cmp "$S/j.pw" "$S/h/NACH.TXT" && echo "nach Abbruch: gleich"; zeig $O/ERG.TXT; ls $O; tail -3 "$S/samba.log" 2>/dev/null
