# SPDX-License-Identifier: GPL-2.0-or-later
# kopie.sh NAME : zwei XCOPY nebeneinander mit wenig Speicher, danach Strom
# weg; das Dateisystem muss stimmen und jede Kopie gleich sein
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}; I=$BAUM/build/atdos-hd.img
printf 'w 16\nt md x1\nt md x2\nt detach xcopy \\dos\\system x1 /s\nt xcopy \\dos\\mdos x2 /s\nw 22\ns ende\n' > kopie.txt
ein() {
    python3 "$D/k.py" m$1_$v $I kopie.txt -m $1
    dd if=r_m$1_$v/hd.img of=r_m$1_$v/p.img bs=32256 skip=1 status=none
    a=0; b=0; mkdir r_m$1_$v/a r_m$1_$v/b r_m$1_$v/c r_m$1_$v/d; P=r_m$1_$v
    mcopy -sn -i $P/p.img ::/DOS/SYSTEM/* $P/a/; mcopy -sn -i $P/p.img ::/X1/* $P/b/
    mcopy -sn -i $P/p.img ::/DOS/MDOS/* $P/c/; mcopy -sn -i $P/p.img ::/X2/* $P/d/
    diff -rq $P/a $P/b | grep -v "PANIC.DAT\|SFBANK" > $P/diff; diff -rq $P/c $P/d >> $P/diff
    echo "== $1 MB: $(wc -l < $P/diff) Abweichungen, $(ls $P/b $P/d | wc -l) Dateien; $(fsck.fat -n $P/p.img | tail -1)"; head -3 $P/diff
}
for m in ${SPEICHER:-3 4 16}; do ein $m & done; wait
