#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Prueft den 7.x-Kernel in QEMU: Start von Diskette und Platte mit mehreren
# Prozessoren und Speichergroessen, dazu die Ausnahmen (selftest.c). Baut
# je Pruefung in ein eigenes Verzeichnis, build/k7 bleibt unberuehrt.
# QEMU ist nachsichtiger als der 486 - vor dem Commit dazu 86Box.
cd "$(dirname "$0")"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT

for t in MEM SCHED PROC BREAK NULL TEXT UD STACK ""; do
    (K7OUT=$T/b$t ./build.sh ${t:+TEST=$t} >$T/bau$t 2>&1 || echo "$t" >>$T/kaputt) &
done
wait
if [ -s $T/kaputt ]; then
    t=$(head -1 $T/kaputt); echo "Bau TEST=$t gescheitert:"; cat "$T/bau$t"; exit 1
fi

# lauf NAME TEST "erwarteter Text" fd|hd [qemu-Schalter]
nr=0
lauf() {
    nr=$((nr+1)); lauf1 $nr "$@" &
    [ $((nr % 4)) != 0 ] || wait
}
lauf1() {
    local n=$1 name=$2 bau=$3 want=$4 dev=$5 if=ide q i ende r=FEHLER L=$T/log$1; shift 5
    [ $dev = fd ] && if=floppy
    : > $L
    qemu-system-i386 -display none -net none -no-reboot -debugcon file:$L \
        -drive file=$T/b$bau/atdos7-$dev.img,format=raw,if=$if,snapshot=on \
        "$@" >$T/qemu$n 2>&1 &
    q=$!
    for i in $(seq 240); do
        sleep 0.25
        ende=; grep -q "^System angehalten\|: Ende$" $L && ende=1
        iconv -f CP437 -t UTF-8 $L | grep -q -- "$want" && { r=ok; break; }
        [ -z "$ende" ] || break         # fertig, aber nicht wie erwartet
        kill -0 $q 2>/dev/null || break
    done
    kill $q 2>/dev/null; wait $q 2>/dev/null
    printf '  %-7s %s\n' $r "$name" >$T/erg$(printf %02d $n)
    [ $r = ok ] || { cat $T/qemu$n; iconv -f CP437 -t UTF-8 $L | tail -12; } \
        >>$T/erg$(printf %02d $n)
}

M="TEST MEM: .* 0 Fehler, OK"
lauf "486, 2 MB"                    MEM "$M" fd -cpu 486 -m 2
lauf "486, 32 MB"                   MEM "$M" fd -cpu 486 -m 32
lauf "486, 32 MB, Platte"           MEM "$M" hd -cpu 486 -m 32
lauf "Pentium, 64 MB (PSE)"         MEM "$M" fd -cpu pentium -m 64
lauf "Pentium II, 256 MB (PSE, PGE)" MEM "$M" fd -cpu pentium2 -m 256
lauf "Pentium II, 3 GB (Grenze 1.792 MB)" MEM "$M" hd -cpu pentium2 -m 3072
lauf "q35, qemu64, 128 MB"          MEM "$M" fd -M q35 -m 128
S="TEST SCHED: 0 Fehler, OK"
lauf "Threads, 486, 2 MB"           SCHED "$S" fd -cpu 486 -m 2
lauf "Threads, 486, 32 MB"          SCHED "$S" fd -cpu 486 -m 32
lauf "Threads, Pentium II, 256 MB"  SCHED "$S" hd -cpu pentium2 -m 256
wait
P="TEST PROC: 0 Fehler, OK"
lauf "Programme, 486, 2 MB"         PROC "$P" fd -cpu 486 -m 2
lauf "Programme, 486, 32 MB"        PROC "$P" fd -cpu 486 -m 32
lauf "Programme, Pentium II, 256 MB" PROC "$P" hd -cpu pentium2 -m 256
wait                                    # Zeitmessung: nichts nebenher
lauf "INT3 laeuft weiter"       BREAK "TEST BREAK: Ende" fd -cpu 486
lauf "Lesen ueber Nullzeiger"   NULL "Lesen auf Adresse 00001234, Seite nicht" fd -cpu 486
lauf "Kernelcode ist geschuetzt" TEXT "Schreiben auf Adresse .*, Seite gesch" fd -cpu 486
lauf "Ungueltiger Befehl"       UD "ltiger Befehl (Ausnahme 6" fd -cpu 486
lauf "Stapelueberlauf"          STACK "Doppelfehler (Ausnahme 8" fd -cpu 486
lauf "normaler Bau"             "" "^Hallo aus Ring 3" fd -cpu 486 -m 32
wait
cat $T/erg*
bad=$(grep -c '^  FEHLER' $T/erg* | awk -F: '{s+=$2} END {print s}')
echo "$((nr - bad)) ok, $bad Fehler"
[ $bad = 0 ]
