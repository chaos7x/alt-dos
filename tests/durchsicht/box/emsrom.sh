# SPDX-License-Identifier: GPL-2.0-or-later
# emsrom.sh NAME : EMS der DOS-Box, wenn keine 64 KB am Stueck frei sind. Ein
# Karten-ROM (emsrom.asm) stellt den oberen Speicher von VMware nach. Je Fall
# die Zeile aus DMESG und das Urteil von emstest.asm. Soll: ueberall "ok"
# ausser bei NONE ("kein EMS"); E000 ist bei SeaBIOS gesperrt, dort sucht der
# Kernel selbst, ebenso bei D100
. "$(dirname "$0")/../umgebung.sh"; N=${1:-neu}; I=$BAUM/build/atdos-hd.img
nasm -f bin -o EMSTEST.COM "$T/emstest.asm" || exit 1
rom() { nasm -f bin $2 -o $1 "$T/emsrom.asm" && python3 -c "
import sys;b=bytearray(open('$1','rb').read());b[-1]=(b[-1]-sum(b))&255;open('$1','wb').write(b)"; }
# SeaBIOS nimmt die ROMs nach Namen rueckwaerts: a.rom kommt zuletzt
rom karte.rom; rom grafik.rom -DART=3; rom a.rom "-DKLEIN -DKB=2"
printf 'EMSTEST > C:\\O\\E.TXT\nEMSTEST > C:\\O\\E2.TXT\n' > ems.txt
fall() { # Name ROM Lage
  CFG=${3:+"\$ a EMS_FRAME_LOCATION=$3"} PUT=EMSTEST.COM bash "$D/ft.sh" e_$N$1 "$I" ems.txt 50 -net none ${2:+-option-rom a.rom -option-rom $2} > /dev/null 2>&1
  { echo "== $1: $(zeig r_e_$N$1/o/DM.TXT | grep 'EMS-Rahmen\|EMS_FRAME\|EMS: ')"; zeig r_e_$N$1/o/E.TXT; zeig r_e_$N$1/o/E2.TXT; } > e_$1.aus; cat e_$1.aus; }
export -f fall zeig; export N I D T
F=${FAELLE:-"frei:: karte:karte.rom: grafik:grafik.rom: auto:karte.rom:AUTO d000:karte.rom:D000 cc00:karte.rom:cc00 e000:karte.rom:E000 d100:karte.rom:D100 none:karte.rom:NONE"}
printf '%s\n' $F | xargs -P ${ZUGLEICH:-3} -I@ bash -c 'IFS=: read a b c <<< "@"; fall "$a" "$b" "$c"'
