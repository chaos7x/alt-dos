# SPDX-License-Identifier: GPL-2.0-or-later
# voll.sh NAME : FM, EDIT, LESS und MSD in QEMU (Tasten aus fm.txt, leer.txt,
# edit.txt, less.txt, vier Laeufe nebeneinander) und DT.CMD (Dateibefehle).
# Soll: C:\Q\V.TXT ist nach "Nein" noch da und C:\Q\ORD hat keine Kopie von
# sich; mit leerer Diskette laeuft FM weiter (LEBT.TXT); GROSS.TXT bleibt
# ganz, wenn das Ausgeschnittene nicht in die Ablage passt; LESS zeigt den
# Treffer der obersten Zeile. ERR= fuer die CMD bis 6.8 (kennt kein 2>). Bilder in $DURCHSICHT/cmd/r_NAME_*
. "$(dirname "$0")/../umgebung.sh"
N=${1:-neu}; I=$BAUM/build/atdos-hd.img
mkdir -p bat2
for f in DT ZAEHL ZX FMV; do sed 's/$/\r/' "$T/bat/$f.CMD" > bat2/$f.CMD; done
printf 'CALL C:\\DT.CMD > C:\\O\\DT.TXT%s\n' "${ERR- 2>&1}" > dt.txt
python3 - <<'P'
open('gross.txt','w',newline='').write(''.join('Zeile %05d %s\r\n'%(i,'x'*40) for i in range(1800)))
open('l.txt','w',newline='').write(''.join('%d %s\r\n'%(i,'alpha' if i in (1,40,98) else 'beta') for i in range(1,101)))
P
truncate -s 1440K fd.img; mformat -i fd.img -f 1440 ::; mcopy -o -i fd.img l.txt ::/L.TXT
lauf() { python3 "$D/k.py" "${N}_$1" "$I" "$1.steps" $2 2>/dev/null; }
{ echo "p bat2/FMV.CMD FMV.CMD"; cat "$T/fm.txt"; } > fm.steps
cp "$T/leer.txt" leer.steps
{ echo "p gross.txt GROSS.TXT"; cat "$T/edit.txt"; } > edit.steps
{ echo "p l.txt L.TXT"; cat "$T/less.txt"; } > less.steps
lauf fm & lauf edit & lauf less &
cp fd.img "fd_$N.img"; lauf leer "-drive file=fd_$N.img,format=raw,if=floppy" &
wait
PUT="$W/bat2/DT.CMD $W/bat2/ZAEHL.CMD $W/bat2/ZX.CMD" bash "$D/ft.sh" "${N}_dt" "$I" dt.txt 45
echo "== FM"; zeig "r_${N}_fm/o/fm.txt"
echo "== leer: $(ls "r_${N}_leer/o" | tr '\n' ' ')"
cmp gross.txt "r_${N}_edit/o/gross.txt" && echo "== EDIT: GROSS.TXT ganz"
