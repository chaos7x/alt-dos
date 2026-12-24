#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Prueft die GCC-Kette fuer den 486 (tools/setup-32.sh --cross,
# docs/BUILD-32.md): libgcc und Pruefprogramm mit tools/cpucheck.py, dann
# Start auf einem 486 in QEMU. Gegenprobe: mit -march=i686 muss cpucheck
# die neuen Befehle melden und der 486 mit "Ungueltiger Befehl" abbrechen.
# Die Abbilder in $1 (Vorgabe /tmp/cpu486) laufen auch in 86Box (Diskette).
set -e
cd "$(dirname "$0")"
CHECK=../../tools/cpucheck.py
O=${1:-/tmp/cpu486}; mkdir -p "$O"
GCC=i486-elf-gcc
F="-ffreestanding -fno-pic -O2 -Wall -Wextra"

cat > "$O/t.ld" <<'E2'
ENTRY(_start)
SECTIONS { . = 0x10000;
  .text : { *(.text.start) *(.text*) } .rodata : { *(.rodata*) }
  .data : { *(.data*) } .eh_frame : { *(.eh_frame*) }
  .bss : { __bss_start = .; *(.bss*) *(COMMON) _end = .; } }
E2
bau() {     # Name, Schalter
    nasm -f elf32 start.asm -o "$O/start.o"
    $GCC $F $2 "-DZIEL=\"$1\"" -c test.c -o "$O/$1.o"
    $GCC -nostdlib -Wl,--no-warn-rwx-segments -T "$O/t.ld" "$O/start.o" "$O/$1.o" -lgcc -o "$O/$1.elf"
    i486-elf-objcopy -O binary "$O/$1.elf" "$O/$1.bin"
    local n=$(( ($(stat -c %s "$O/$1.bin") + 511) / 512 ))
    [ $n -le 512 ]
    nasm -f bin -DBOOT -DSECTS=$n start.asm -o "$O/$1.boot"
    cat "$O/$1.boot" "$O/$1.bin" > "$O/$1.img"
    truncate -s 1474560 "$O/$1.img"
}
lauf() {    # Name -> Ausgabe des Pruefprogramms
    : > "$O/$1.log"
    timeout 30 qemu-system-i386 -cpu 486 -display none -net none \
        -drive file="$O/$1.img",format=raw,if=floppy,snapshot=on \
        -debugcon file:"$O/$1.log" -device isa-debug-exit,iobase=0xf4 || true
    cat "$O/$1.log"
}

echo "== Vorgabe der Compiler"
for t in i486-elf i486-w64-mingw32; do
    m=$($t-gcc -Q --help=target | awk '$1=="-march="{print $2}')
    echo "$t: -march=$m"; [ "$m" = i486 ]
    $CHECK --allow libgcc.erlaubt "$($t-gcc -print-libgcc-file-name)"
done

echo "== 486"
bau i486 ""
$CHECK --allow test.erlaubt "$O/i486.elf"
lauf i486 | tee "$O/out"; grep -q "ENDE OK" "$O/out"

echo "== Gegenprobe -march=i686 (Meldungen sind hier richtig)"
bau i686 -march=i686
if $CHECK --allow test.erlaubt "$O/i686.elf"; then echo "cpucheck hat nichts gefunden"; exit 1; fi
lauf i686 | tee "$O/out"; grep -q "Ungueltiger Befehl" "$O/out"
$CHECK --cpu pentium2 --allow test.erlaubt "$O/i686.elf"
echo "Kette in Ordnung"
