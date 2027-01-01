# SPDX-License-Identifier: GPL-2.0-or-later
# absturz.sh NAME : Ausnahme neben einem schreibenden Thread, dreimal
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}; I=$BAUM/build/atdos-hd.img
[ absturz.exe -nt "$T/absturz.c" ] || bash "$D/sdkprog.sh" "$T/absturz.c" || exit 1
printf 'p absturz.exe ABSTURZ.EXE\nw 16\nt c:\\absturz > c:\\o\\a1\nw 9\nt c:\\absturz > c:\\o\\a2\nw 9\nt c:\\absturz > c:\\o\\a3\nw 9\nt echo lebt > c:\\o\\b\nw 8\ns ende\n' > ab.txt
python3 "$D/k.py" ab_$v "$I" ab.txt -m 1024
cat r_ab_$v/o/a1 r_ab_$v/o/a2 r_ab_$v/o/a3; [ -s r_ab_$v/o/b ] && echo "OK: laeuft weiter" || echo "FEHLER: haengt"
