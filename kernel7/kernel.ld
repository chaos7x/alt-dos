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
    .text : AT(ADDR(.text) - KBASE) { *(EXCLUDE_FILE(*config.o *pci.o *dma.o *virtio.o *vblk.o *vscsi.o *ahci.o) .text EXCLUDE_FILE(*config.o *pci.o *dma.o *virtio.o *vblk.o *vscsi.o *ahci.o) .text.*) } :text
    . = ALIGN(16);
    .rodata : AT(ADDR(.rodata) - KBASE) { *(EXCLUDE_FILE(*config.o *pci.o *dma.o *virtio.o *vblk.o *vscsi.o *ahci.o) .rodata EXCLUDE_FILE(*config.o *pci.o *dma.o *virtio.o *vblk.o *vscsi.o *ahci.o) .rodata.*) *(.ptab) } :text
    . = ALIGN(4096);
    /* mitgelieferte Programme, eigene Seiten: Prozesse sehen sie direkt */
    .progs : AT(ADDR(.progs) - KBASE) { *(.progs) } :text
    . = ALIGN(4096);
    /* Treiber fuer VirtIO und AHCI: werden frei, wenn es nichts davon gibt */
    __pcidrv_start = .;
    .pcidrv : AT(ADDR(.pcidrv) - KBASE) {
        *dma.o(.text .text.*) *virtio.o(.text .text.*) *vblk.o(.text .text.*)
        *vscsi.o(.text .text.*) *ahci.o(.text .text.*)
    } :text
    .pcidrvd : AT(ADDR(.pcidrvd) - KBASE) {
        *dma.o(.rodata .rodata.*) *virtio.o(.rodata .rodata.*) *vblk.o(.rodata .rodata.*)
        *vscsi.o(.rodata .rodata.*) *ahci.o(.rodata .rodata.*)
    } :text
    . = ALIGN(4096);
    __pcidrv_end = .;
    /* CONFIG.SYS lesen, PCI absuchen: wird frei, sobald der Befehlsinterpreter laeuft */
    __late_start = .;
    .late : AT(ADDR(.late) - KBASE) { *config.o(.text .text.*) *pci.o(.text .text.*) } :text
    .laterd : AT(ADDR(.laterd) - KBASE) { *config.o(.rodata .rodata.*) *pci.o(.rodata .rodata.*) } :text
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
