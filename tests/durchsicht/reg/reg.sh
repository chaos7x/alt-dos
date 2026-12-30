# SPDX-License-Identifier: GPL-2.0-or-later
# reg.sh NAME : Registry ueber drei Neustarts des Dienstes: Werte aller Arten,
# grosse Binaerdaten, NETUSE.LST mit Leerzeichen, falsche Zahlen bei REG ADD
. "$(dirname "$0")/../umgebung.sh"; N=$1; A=$BAUM/build/atdos-hd.img; S=$(mktemp -d "$W/r_$N.XXXX")
python3 - $S <<'P'
import sys
d=sys.argv[1]
b=bytes((i*7+i//256)&255 for i in range(40000))
h=','.join('%02x'%x for x in b).split(',')
z=',\\\r\n  '.join(','.join(h[i:i+24]) for i in range(0,len(h),24))
open(d+'/gross.reg','w',newline='').write('REGEDIT4\r\n\r\n[HKEY_CURRENT_USER\\T]\r\n"Gross"=hex:'+z+'\r\n"Zeilen"=hex(1):65,0d,0a,7a,00\r\n"Danach"="da"\r\n')
open(d+'/netuse','wb').write('PERSISTENT=YES\r\nN: "\\\\srv\\Meine Daten" "/USER:J\u00fcrgen M" /NOSIGN\r\nO: \\\\srv\\kurz /USER:ich\r\n'.encode('cp437'))
P
f() { echo "$1"; echo "IF ERRORLEVEL 1 ECHO Fehler: $2>> RC"; echo "IF NOT ERRORLEVEL 1 ECHO gut: $2>> RC"; }
{ echo '@ECHO OFF'; echo 'CD \O'
f 'REG ADD HKCU /v Wurzel /d da /f' Wurzel
f 'REG ADD HKCU\T /v E /t REG_EXPAND_SZ /d C:\BIN /f' EXPAND
f 'REG ADD HKCU\T /v M /t REG_MULTI_SZ /d eins\0zwei /f' MULTI
f 'REG ADD HKCU\T /v Q /t REG_QWORD /d 0x123456789ABCDEF0 /f' QWORD
f 'REG ADD HKCU\T /v D /t REG_DWORD /d abc /f' 'DWORD abc'
f 'REG ADD HKCU\T /v B /t REG_BINARY /d 0G /f' 'BINARY 0G'
f 'REG IMPORT \GROSS.REG' IMPORT
f 'REG QUERY HKCU\T /v fehlt' 'QUERY fehlt'
echo 'REG EXPORT HKCU\T A.REG /y'
for i in 1 2 3; do echo '\DOS\SYSTEM\REGSRV /STOP'; echo 'REG QUERY HKCU\T /v E'; done
echo 'REG EXPORT HKCU\T B.REG /y'; echo 'REG EXPORT HKCU\Network N.REG /y'
f 'REG QUERY HKCU /v Wurzel' 'Wurzel spaeter'
echo 'REG ADD HKCU\T /v X /d 1 /f'; echo '\DOS\SYSTEM\REGSRV /STOP'; echo 'COPY \DOS\SYSTEM\NETUSE.LST N.LST'; echo 'ECHO x > FERTIG'; } | sed 's/$/\r/' > $S/n.cmd
cat > $S/s.txt <<C
p $S/n.cmd N.CMD
p $S/gross.reg GROSS.REG
p $S/netuse DOS/SYSTEM/NETUSE.LST
w 18
t c:\\n
w ${ZEIT:-40}
s bild
C
python3 -I "$D/k.py" reg_$N $A $S/s.txt
cd r_reg_$N/o; echo "== $N"; zeig RC; cmp A.REG B.REG && echo "Export nach drei Neustarts gleich"
wc -c A.REG B.REG; grep -av '^  ' B.REG | cut -c1-70 | tr -d '\r'; cat N.REG | tr -d '\r'; cat N.LST | iconv -f cp437 -t utf-8 | tr -d '\r'
