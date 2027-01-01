# SPDX-License-Identifier: GPL-2.0-or-later
# lauf.sh NAME ANZEIGE MASCHINE.cfg AUTOEXEC.txt [SEKUNDEN] : 86Box mit dem
# Abbild aus $BAUM/build, bis C:\FERTIG.TXT da ist; C:\OUT -> r_NAME/o.
# ON/OFF/NET/PCOPT schalten Treiber (../schalter.py), ZUSATZ.cfg ueber CFG2=,
# PLATTE = Abbild, wird zu d.img (Eintrag in CFG2), ZEILE = weitere Zeile der CONFIG.SYS,
# PUT = Dateien nach \DOS\SYSTEM, NVR = fertiges nvr-Verzeichnis (sonst F1)
. "$(dirname "$0")/../umgebung.sh"; N=$1; DP=$2; C=$(realpath "$T/$3" 2>/dev/null || realpath "$3"); A=$(cd "$OLDPWD"; realpath "$4"); S=${5:-240}
V=$(mktemp -d "$PWD/r_$N.XXXX") || exit 1; ln -sfn "$V" r_$N; [ -n "$NVR" ] && cp -rL "$NVR" "$V/nvr"
[ -n "$CFG2" ] && CFG2=$(realpath "$CFG2"); for f in $PUT; do P2="$P2 $(realpath $f)"; done
cd "$V"; P=hd.img@@32256; cp --sparse=always $BAUM/build/atdos-hd.img hd.img; cat "$C" $CFG2 > 86box.cfg
[ -n "$PLATTE" ] && cp --sparse=always "$PLATTE" d.img
for f in $P2; do mcopy -o -i $P $f ::DOS/SYSTEM/; done
mcopy -o -i $P ::CONFIG.SYS C.SYS; python3 -I "$D/schalter.py" C.SYS || exit 1; [ -n "$ZEILE" ] && printf '%s\r\n' "$ZEILE" >> C.SYS; mcopy -o -i $P C.SYS ::CONFIG.SYS; mmd -i $P ::OUT
{ printf '@ECHO OFF\r\nPATH C:\\DOS\\COMMAND;C:\\DOS;C:\\\r\n'; sed 's/$/\r/' "$A"; printf 'DMESG > C:\\OUT\\DM.TXT\r\nECHO x > C:\\FERTIG.TXT\r\n'; } > A.CMD; mcopy -o -i $P A.CMD ::AUTOEXEC.CMD
Xvfb :$DP -screen 0 1280x1024x24 >/dev/null 2>&1 & XV=$!; sleep 1; export DISPLAY=:$DP; mkfifo fifo; tail -f fifo > >(SDL_AUDIODRIVER=dummy script -qfc "echo \$\$ > box.pid; exec $BOX86 -P $PWD -R $ROMS" /dev/null > out.txt 2>&1) & TP=$!
R=nein; for i in $(seq $((S / 3))); do sleep 3; [ -z "$NVR" ] && if grep -q asus386 86box.cfg   # leeres CMOS
 then for k in 5:F1 7:F10 8:y 8:Return; do [ ${k%:*} = $i ] && { xdotool key ${k#*:}; sleep 1; }; done   # Setup, sichern
 elif [ $i -lt 14 ]; then xdotool key F1 2>/dev/null; fi
 kill -0 $(cat box.pid) 2>/dev/null || { R=weg; break; }
 mdir -b -i $P ::FERTIG.TXT 2>/dev/null | grep -q FERTIG && { R=fertig; sleep 3; break; }; done
import -window root bild.png 2>/dev/null; echo exit > fifo; sleep 3; kill $(cat box.pid) $TP $XV 2>/dev/null
mkdir o; mcopy -s -n -i $P '::OUT/*' o/ 2>/dev/null; echo "== $N: $R nach $((i*3)) s, $V"; zeig o/DM.TXT
