#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Baut den 7.x-Kernel (Versuch, docs/KERNEL7-START.md): build/k7/atdos7-fd.img
# (Startdiskette 1,44 MB) und atdos7-hd.img (IDE-Platte 130/16/63).
# Unabhaengig von ./build.sh (16 Bit). Werkzeuge: tools/setup-32.sh --cross,
# danach ". ~/.atdos32-env".
#
#   kernel7/build.sh ["Befehlszeile"]      z. B. "TEST=MEM" (test.sh)
#   K7OUT=/pfad kernel7/build.sh           anderes Ausgabeverzeichnis
set -e
cd "$(dirname "$0")"
B=${K7OUT:-../build/k7}; mkdir -p $B
B=$(cd $B && pwd)
P=i486-elf-
command -v ${P}gcc >/dev/null || { echo "Es fehlt ${P}gcc: tools/setup-32.sh --cross, dann . ~/.atdos32-env"; exit 1; }

VER=$(head -n1 VERSION | tr -d ' \r\n')
REV=$(git rev-parse --short HEAD 2>/dev/null || echo unbekannt)
[ -z "$(git status --porcelain -- . 2>/dev/null)" ] || REV=$REV+
printf '#define ATDOS_VER "%s"\n#define ATDOS_BUILD "%s, %s"\n' \
    "$VER" "$REV" "$(date +%d.%m.%Y)" > $B/atver.h
printf '%%define ATDOS_VER "%s"\n%%define ATDOS_OEM "%-8.8s"\n' "$VER" "ATDOS$VER" > $B/atver.inc

# -Os: auf dem 486 zaehlt jedes Byte im 8-KB-Cache. Ganzzahlregister, damit
# der Kernel die FPU der Programme nie anruehrt. Texte im Quelltext UTF-8,
# im Programm CP437.
CF="-std=gnu11 -march=i486 -mtune=i486 -Os -ffreestanding -fno-pic
 -mgeneral-regs-only -fno-stack-protector -fno-asynchronous-unwind-tables
 -fcf-protection=none -fomit-frame-pointer -fexec-charset=CP437
 -Wall -Wextra -Werror -Iinclude -Ix86 -I$B"

python3 ../tools/mkkbl.py $B                    # kbd_gr.h

# Programme (Ring 3). Die Befehlszeile steckt im Kernel, damit auch die
# Diskette bedienbar ist, PTEST nur fuer seine Pruefung; die anderen liegen
# auf der Platte (DTEST und WTEST nur auf den Testplatten von mkdisk.py).
for f in shell hallo ptest dtest wtest; do
    x=; [ $f != shell ] || x=utf.c
    ${P}gcc ${CF/-mgeneral-regs-only/} -nostdlib -static -Iprog -Wl,-z,max-page-size=4096 \
        -Wl,-z,noexecstack -T prog/prog.ld prog/$f.c $x -lgcc -o $B/$f.elf
    python3 ../tools/cpucheck.py $B/$f.elf
    ${P}strip -s $B/$f.elf
done
O=
for f in x86/entry x86/trap progs; do
    nasm -f elf32 -I$B/ $([ "$1" != TEST=PROC ] || echo -DPTEST) $f.asm -o $B/$(basename $f).o
    O="$O $B/$(basename $f).o"
done
for f in main selftest testsched cons print pmem kmem timer sched wait kobj vm proc syscall cache blk fat file utf drivers/kbd drivers/ide x86/cpu x86/irq x86/paging x86/user; do
    ${P}gcc $CF -c $f.c -o $B/$(basename $f).o
    O="$O $B/$(basename $f).o"
done
${P}gcc -nostdlib -static -Wl,--no-warn-rwx-segments -Wl,-z,noexecstack -Wl,-z,max-page-size=4096 \
    -Wl,-Map,$B/kernel.map -T kernel.ld $O -lgcc -o $B/kernel.elf
# nur Befehle, die der 486 kennt
python3 ../tools/cpucheck.py --allow cpucheck.erlaubt $B/kernel.elf
cp $B/kernel.elf $B/kernel.sym                  # mit Symbolen fuer gdb
${P}strip -s $B/kernel.elf

nasm -f bin -I$B/ -DCMDLINE="\"$1\"" loader.asm -o $B/ATDOS.SYS
N=$(stat -c %s $B/ATDOS.SYS)
[ $N -le $((432 * 1024)) ] || { echo "ATDOS.SYS zu gross ($N, Grenze 432 KB)"; exit 1; }

# Datentraeger mit den Bootsektoren der 6.x
for f in boot hdboot mbr; do
    nasm -f bin -I$B/ -I../boot/ ../boot/$f.asm -o $B/$f.bin
done
export MTOOLS_SKIP_CHECK=1
FD=$B/atdos7-fd.img
rm -f $FD
mformat -i $FD -C -f 1440 -v 'AT-DOS 7' -B $B/boot.bin ::
mcopy -i $FD $B/ATDOS.SYS ::ATDOS.SYS           # erste Datei: zusammenhaengend
mattrib -i $FD +r +s +h ::ATDOS.SYS
HD=$B/atdos7-hd.img
rm -f $HD
truncate -s $((130 * 16 * 63 * 512)) $HD
printf 'drive c: file="%s" partition=1\nmtools_skip_check=1\n' "$HD" > $B/mtoolsrc
export MTOOLSRC=$B/mtoolsrc
mpartition -I -B $B/mbr.bin c:
mpartition -c -t 130 -h 16 -s 63 -a c:
mformat -H 63 -v AT-DOS7 c:
python3 ../tools/sysboot.py $HD $((63 * 512)) $B/hdboot.bin
mcopy $B/ATDOS.SYS c:ATDOS.SYS
mattrib +r +s +h c:ATDOS.SYS
mcopy $B/hallo.elf c:HALLO.ELF
mcopy $B/ptest.elf c:PTEST.ELF

${P}size $B/kernel.sym
echo "ATDOS.SYS $N Byte -> $FD, $HD"
