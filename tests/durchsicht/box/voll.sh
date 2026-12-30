# SPDX-License-Identifier: GPL-2.0-or-later
# voll.sh NAME : mehrere DOS-Boxen belegen gleichzeitig ihren ganzen Speicher
# (voll.asm: Muster, Datei hinein und heraus) mit 2 und 4 MB und ohne
# Auslagerungsdatei. Soll: dreimal "ok" bei 2 MB, sonst viermal; ohne Datei
# reicht der Speicher nicht fuer alle, dann fehlt die Zeile. HAELT=50 (Sekunden): vier
# Boxen mit 2 MB, viermal nebeneinander - darf langsam sein, nie stehen
. "$(dirname "$0")/../umgebung.sh"; N=${1:-neu}; I=$BAUM/build/atdos-hd.img
nasm -f bin -o VOLL.COM "$T/voll.asm" || exit 1
python3 -c "import struct;open('BIG.BIN','wb').write(b''.join(struct.pack('<8H',*[(p*13+k)&65535 for k in range(8)]) for p in range(26000)))"
if [ -n "$HAELT" ]; then
  { for i in 1 2 3; do echo "START VOLL 3 $i > C:\\O\\S$i.TXT"; done; echo 'VOLL 3 4 > C:\O\S4.TXT'; } > halt.txt
  for k in 1 2 3 4; do (PUT="VOLL.COM BIG.BIN" bash "$D/ft.sh" h_$N$k "$I" halt.txt ${HAELT} -m 2 > /dev/null 2>&1 &
    sleep $((HAELT - 12)); w() { echo 'info blockstats' | socat -t1 - unix:r_h_$N$k/mon 2>/dev/null | grep -o 'ide0-hd0.*wr_operations=[0-9]*' | grep -o '[0-9]*$'; }
    a=$(w); sleep 5; b=$(w); echo "Lauf $k: $([ -z "$a" ] && echo fertig || { [ "$a" = "$b" ] && echo "steht ($a)" || echo "laeuft ($a, $b)"; })"; wait) & done; wait; exit
fi
{ for i in 1 2 3; do echo "START VOLL 3 $i > C:\\O\\S$i.TXT"; done; printf 'VOLL 3 4 > C:\\O\\S4.TXT\nSLEEP 8\nSTART C:\\DOS\\MDOS\\COMMAND.COM\nSLEEP 5\nMEM > C:\\O\\MEM.TXT\n'; } > voll.txt
grep -v 'VOLL 3 3' voll.txt > voll2.txt
for f in 2: 4: 4:OFF; do m=${f%:*}; o=${f#*:}; v=voll.txt; [ $m = 2 ] && v=voll2.txt
  CFG=${o:+'$ a SWAPPATH=OFF'} PUT="VOLL.COM BIG.BIN" bash "$D/ft.sh" v_$N$m$o "$I" $v 80 -m $m > /dev/null 2>&1 & done; wait
for x in 2 4 4OFF; do echo "== $x MB: $(cat r_v_$N$x/o/S?.TXT | tr '\r\n' '  ')"; zeig r_v_$N$x/o/MEM.TXT | grep DOS-Boxen; done
