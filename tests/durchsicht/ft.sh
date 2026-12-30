# SPDX-License-Identifier: GPL-2.0-or-later
# ft.sh NAME IMG CMDDATEI FRIST [qemu-args...] : startet Kopie von IMG mit CMDDATEI als AUTOEXEC, Ausgabe C:\O
# Jeder Lauf bekommt ein neues Verzeichnis r_NAME.xxxx unter dem aktuellen,
# r_NAME zeigt auf den letzten (o/ = Inhalt von C:\O, s.png = letztes Bild).
# CFG = sed-Ausdruck fuer die CONFIG.SYS, PUT = Dateien nach C:\,
# KEYS = Tasten, die ab Sekunde 12 alle zwei Sekunden gedrueckt werden (j, n)
N=$1; HD=$2; C=$3; F=$4; shift 4
D=$(mktemp -d "$PWD/r_$N.XXXX") || exit 1
ln -sfn "$D" "$PWD/r_$N"
export MTOOLS_SKIP_CHECK=1
cp --sparse=always "$HD" "$D/hd.img"
I=$D/hd.img@@32256
mmd -i $I ::/O
{ printf '@ECHO OFF\r\n'; sed 's/$/\r/' "$C"; printf 'DMESG > C:\\O\\DM.TXT\r\nECHO x > C:\\O\\DONE\r\nEXIT\r\n'; } > "$D/a.cmd"
mcopy -o -i $I "$D/a.cmd" ::/AUTOEXEC.CMD
if [ -n "$CFG" ]; then mtype -i $I ::/CONFIG.SYS | sed "$CFG" > "$D/c.sys"; mcopy -o -i $I "$D/c.sys" ::/CONFIG.SYS; fi
for f in $PUT; do mcopy -i $I $f ::/; done
qemu-system-i386 -m 16 -display none -monitor unix:$D/mon,server,nowait -drive file=$D/hd.img,format=raw,if=ide,index=0,cache=unsafe -boot c "$@" > "$D/q.log" 2>&1 &
P=$!
for i in $(seq $F); do
  mtype -i $I ::/O/DONE >/dev/null 2>&1 && break
  kill -0 $P 2>/dev/null || break
  [ -n "$KEYS" ] && [ $i -gt 12 ] && [ $((i % 2)) = 0 ] && for k in $KEYS; do echo "sendkey $k"; done | socat - unix:$D/mon >/dev/null 2>&1
  sleep 1
done
echo "== $N: Ende nach $i s"
sleep 3
echo "screendump $D/s.ppm" | socat - unix:$D/mon >/dev/null
sleep .5
kill $P; wait $P 2>/dev/null
python3 -c "from PIL import Image;Image.open('$D/s.ppm').save('$D/s.png')"
mkdir "$D/o"
mcopy -n -i $I '::/O/*' "$D/o/" 2>/dev/null
head -5 "$D/q.log"
