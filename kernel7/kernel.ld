/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Lage des Kernels: physisch ab 1 MB, linear ab KBASE.
 *
 *   1 MB        .boot   Einsprung ohne Paging; danach unbenutzt und
 *                       ausgeblendet = Schutzseite unter dem Stapel
 *   + 4 KB      Stapel des Startwegs (4 KB)
 *   danach      Code und Konstanten (nur lesen), Startcode (wird nach dem
 *               Start freigegeben), Daten, BSS
 */
ENTRY(entry32)
KBASE = 0x80000000;     /* wie x86/hal_x86.h */

PHDRS
{
    boot  PT_LOAD FLAGS(5);
    stack PT_LOAD FLAGS(6);
    text  PT_LOAD FLAGS(5);
    init  PT_LOAD FLAGS(7);
    data  PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = 0x100000;
    .boot : { *(.boot) } :boot
    . = 0x101000 + KBASE;
    .stack (NOLOAD) : AT(ADDR(.stack) - KBASE) { *(.stack) } :stack
    . = ALIGN(4096);
    __text = .;
    .text : AT(ADDR(.text) - KBASE) { *(EXCLUDE_FILE(*grp_*.o) .text EXCLUDE_FILE(*grp_*.o) .text.*) } :text
    . = ALIGN(16);
    .rodata : AT(ADDR(.rodata) - KBASE) { *(EXCLUDE_FILE(*grp_*.o) .rodata EXCLUDE_FILE(*grp_*.o) .rodata.*) *(.ptab) } :text
    . = ALIGN(4096);
    /* mitgelieferte Programme, eigene Seiten: Prozesse sehen sie direkt */
    .progs : AT(ADDR(.progs) - KBASE) { *(.progs) } :text
    . = ALIGN(4096);
    /* Treiber, die frei werden, wenn es ihre Geraete nicht gibt (blk.c). Die
     * Gruppen bindet build.sh vor */
    __disk_start = .;
    .disk : AT(ADDR(.disk) - KBASE) { *grp_disk.o(.text .text.*) } :text
    .diskd : AT(ADDR(.diskd) - KBASE) { *grp_disk.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __virtio_start = .;
    .virtio : AT(ADDR(.virtio) - KBASE) { *grp_virtio.o(.text .text.*) } :text
    .virtiod : AT(ADDR(.virtiod) - KBASE) { *grp_virtio.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __net_start = .;
    .net : AT(ADDR(.net) - KBASE) { *grp_net.o(.text .text.*) } :text
    .netd : AT(ADDR(.netd) - KBASE) { *grp_net.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __net_end = .;
    /* CONFIG.SYS lesen, PCI absuchen: wird frei, sobald der Befehlsinterpreter laeuft */
    __late_start = .;
    .late : AT(ADDR(.late) - KBASE) { *grp_late.o(.text .text.*) } :text
    .lated : AT(ADDR(.lated) - KBASE) { *grp_late.o(.rodata .rodata.*) } :text
    . = ALIGN(4096);
    __late_end = .;
    __init_start = .;
    .init : AT(ADDR(.init) - KBASE) { *(.init.text) *(.init.data) } :init
    . = ALIGN(4096);
    __init_end = .;
    .data : AT(ADDR(.data) - KBASE) { *(.data .data.*) } :data
    .bss : AT(ADDR(.bss) - KBASE) { *(.bss.page) *(.bss .bss.*) *(COMMON) } :data
    . = ALIGN(4096);
    __end = .;
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
