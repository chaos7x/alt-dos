# SPDX-License-Identifier: GPL-2.0-or-later
# abbau.sh NAME : Programme beenden, deren Dateien beim Schliessen auf die
# Diskette warten (abbau.c), 6 Runden; danach muss das System weiterlaufen
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}; I=$BAUM/build/atdos-hd.img
[ abbau.exe -nt "$T/abbau.c" ] || bash "$D/sdkprog.sh" "$T/abbau.c" || exit 1
printf 'p abbau.exe ABBAU.EXE\nw 14\nt c:\\abbau > c:\\o\\a\nw 60\ns ende\nt echo lebt > c:\\o\\b\nw 3\nt ps > c:\\o\\p\nw 5\n' > abb.txt
rm -f abb.img; mformat -C -f 1440 -i abb.img ::
python3 "$D/k.py" abb_$v "$I" abb.txt -drive file=abb.img,format=raw,if=floppy,throttling.iops-total=40
cat r_abb_$v/o/a; [ -s r_abb_$v/o/b ] && echo "OK: laeuft weiter" || echo "FEHLER: haengt"; cat r_abb_$v/o/p
