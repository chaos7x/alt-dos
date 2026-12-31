# SPDX-License-Identifier: GPL-2.0-or-later
# klein.sh NAME : kleine Werkzeuge - UNDELETE in langen Ordnernamen, AT nach
# langer Pause, XARGS mit Anfuehrungszeichen, ICONV auf sich selbst, PS, DF,
# UPTIME ueber den Monatswechsel, TIMEOUT, SETVER, KEYB, volle Platte;
# MOVE, COMPRESS, EXPAND, TOUCH, REPLACE mit Leerzeichen im Namen;
# mit Tasten: CHOICE, HEXEDIT (Bilder s1 bis s7 ansehen). NUR=a|b einzeln
. "$(dirname "$0")/../umgebung.sh"; N=$1; A=$BAUM/build/atdos-hd.img
S=$(mktemp -d "$W/k_$N.XXXX")
printf '1 1 0 127 0 0 1439 16000 ECHO hallo\r\n' > $S/ATL
printf '"eins zwei" drei\r\n"vier" "fuenf sechs"\r\n' > $S/XA; seq 1 400 > $S/IC; cp $S/IC $S/IC0
python3 -c "import sys;open(sys.argv[1],'wb').write(bytes(range(64)))" $S/HEX
mformat -C -f 1440 -i $S/fd.img ::; mmd -i $S/fd.img '::/Mein langer Ordner' '::/Mein langer Ordner/Noch ein Ordner'
mcopy -i $S/fd.img $S/IC '::/Mein langer Ordner/Noch ein Ordner/eins.txt'; mcopy -i $S/fd.img $S/XA '::/Mein langer Ordner/zwei.txt'
cat > $S/a.txt <<'C'
CD \O
DEL "A:\Mein langer Ordner\Noch ein Ordner\eins.txt"
DEL "A:\Mein langer Ordner\zwei.txt"
UNDELETE "A:\Mein langer Ordner\Noch ein Ordner" /ALL > UN1
UNDELETE "A:\Mein langer Ordner\*.txt" /ALL > UN2
DIR /S /B "A:\Mein langer Ordner" > UN3
MD "C:\Mein Ordner"
COPY C:\IC0 "C:\Mein Ordner\Mein Text.txt" > NUL
COPY C:\IC0 "C:\Mein Ordner\Mein.txt" > NUL
COMPRESS "C:\Mein Ordner\Mein Text.txt" "C:\Mein Ordner\Mein Text.txt" > CP1
EXPAND "C:\Mein Ordner\Mein Text.txt" "C:\Mein Ordner\Mein Text.txt" > CP2
MOVE /Y "C:\Mein Ordner\Mein Text.txt" "C:\Mein Ordner\MEIN TEXT.TXT" > MV1
MOVE /Y "C:\Mein Ordner\*.txt" "C:\Mein Ordner" > MV2
DIR "C:\Mein Ordner" > MV3
COPY C:\XA "C:\Mein Ordner\Neu Text.txt" > NUL
ATTRIB +R "C:\Mein Ordner\Neu Text.txt"
CD \O
TOUCH -d 1999-05-05 "C:\Mein Ordner\Mein.txt"
TOUCH -r "C:\Mein Ordner\Mein.txt" "C:\Mein Ordner\Neu Text.txt" > TO1
MD C:\ZIEL
COPY C:\XA "C:\ZIEL\Mein Text.txt" > NUL
REPLACE "C:\Mein Ordner\Mein Text.txt" C:\ZIEL > RP1
DIR C:\ZIEL > RP2
XXD "C:\Mein Ordner\Mein.txt" > XX
COPY C:\ATL C:\DOS\SYSTEM\AT.LST > NUL
DETACH AT.EXE /SERVICE
XARGS -n 1 ECHO < C:\XA > XA1
XARGS ECHO < C:\XA > XA2
ICONV -f CP850 -t UTF-8 -o C:\IC C:\IC > IC1
ECHO RC %ERRORLEVEL% >> IC1
FC C:\IC C:\IC0 > IC2
PS -fp 1 > PS1
PS -fp1 > PS2
PSTREE > PST
CMD /C CMD /C CMD /C CMD /C CMD /C CMD /C PSTREE > PST2
DF -hT > DF1
TIMEOUT abc > T1
ECHO RC %ERRORLEVEL% >> T1
TIMEOUT 65537 /NOBREAK abc > T2
ECHO RC %ERRORLEVEL% >> T2
SETVER "" > SV
ECHO RC %ERRORLEVEL% >> SV
KEYB XX > KB
ECHO RC %ERRORLEVEL% >> KB
CHOICE /C:AB /T:A > CH
ECHO RC %ERRORLEVEL% >> CH
HEAD -n 2 C:\IC0 > HD
CUT -c1-2 C:\IC0 > CU
SPLIT -l 200 C:\IC0 SP
BASE64 C:\IC0 > B64
COPY C:\DOS\SYSTEM\AT.LST AT1 > NUL
TIMEOUT 65 /NOBREAK > NUL
UPTIME -s > UP1
UPTIME > UP2
C
cat > $S/b.txt <<'C'
w 14
t choice /c:ab > c:\o\c1
w 1
k f1
k up
k b
w 1
t echo %errorlevel% > c:\o\c2
t timeout 70000
w 3
s s1
k spc
w 1
t hexedit c:\hex
w 2
r #0a0b
s s2
k f7
w 1
k backslash
r 1011
k ret
w 1
s s3
k f5
w 1
s s4
k ret
w 1
k f3
w 1
s s5
k esc
w 1
k x
w 1
s s6
k esc
k n
w 1
s s7
C
e() { PUT="$S/ATL $S/XA $S/IC $S/IC0 $S/HEX" bash "$D/ft.sh" kl_$N $A $S/a.txt 100 -rtc base=2027-02-28T23:59:15 -drive file=$S/fd.img,format=raw,if=floppy; }
b() { { echo "p $S/HEX HEX"; cat $S/b.txt; } > $S/b2; python3 "$D/k.py" klt_$N $A $S/b2; }
[ "$NUR" = b ] || e & [ "$NUR" = a ] || b & wait
[ "$NUR" = b ] || for f in $(ls r_kl_$N/o); do case ${f^^} in DM.TXT|DONE|B64|SPA*|XX) ;; CU) echo "-- $f $(wc -l < r_kl_$N/o/$f) Zeilen";; *) echo "-- $f"; zeig r_kl_$N/o/$f;; esac; done
[ "$NUR" = b ] || { cat $S/IC0 | base64 | tr -d '\n' | md5sum; tr -d '\r\n' < r_kl_$N/o/B64 | md5sum; ls -l r_kl_$N/o | grep -i spa; }
[ "$NUR" = a ] || { cat r_klt_$N/o/*; ls r_klt_$N/*.png; }
