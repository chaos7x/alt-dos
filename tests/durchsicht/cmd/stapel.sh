# SPDX-License-Identifier: GPL-2.0-or-later
# stapel.sh NAME : Stapelsprache und Eingabezeile der CMD in QEMU (alte und
# neue Befehle, Bloecke, 2>, Verlauf). "falsch" darf nirgends stehen, sonst
# Ausgabe in $DURCHSICHT/cmd/r_NAME/o und Bilder in r_NAME_t mit SOLL bzw.
# einem anderen Bau vergleichen.
. "$(dirname "$0")/../umgebung.sh"
H=$T
N=${1:-neu}; B=$BAUM
mkdir -p bat
for f in "$H"/bat/*; do sed 's/$/\r/' "$f" > "bat/$(basename "$f")"; done
python3 - <<'P'
# 53 KB in einem uebergangenen Block
open('bat/GROSS.CMD','w',newline='').write('@ECHO OFF\r\nIF 1==2 (\r\n'+('  ECHO falsch '+'y'*50+'\r\n')*800+') ELSE (\r\n  ECHO gross ok\r\n)\r\nECHO ende\r\n')
P
PUT=$(ls "$W"/bat/*) sh "$H/../ft.sh" "$N" "$B/build/atdos-hd.img" "$H/stapel.cmd" 60 &
{ echo "p $W/bat/ABBR.CMD ABBR.CMD"; cat "$H/tasten.txt"; } > tasten.txt
python3 "$H/../k.py" "${N}_t" "$B/build/atdos-hd.img" tasten.txt &
wait
grep -n falsch "r_$N"/o/*.TXT && echo "FEHLER: falscher Zweig"
for f in NEU BLOCK GROSS DEEP ALT EN ERR ZU; do
  if [ "$SOLL" = neu ]; then cp "r_$N/o/$f.TXT" "$H/soll/"; else
  cmp "$H/soll/$f.TXT" "r_$N/o/$f.TXT" && echo "$f gleich"; fi
done
