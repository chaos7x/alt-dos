/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Lage eines nativen Programms: Kopf, Code und Konstanten ab
 * 4 MB, Daten auf der naechsten Seite. .atdos: Symbole und Angaben fuer den
 * Programm-Manager (dsp.h), er findet sie ueber die Abschnittstabelle. */
ENTRY(_start)
PHDRS { text PT_LOAD FILEHDR PHDRS FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS
{
    . = 0x400000 + SIZEOF_HEADERS;
    .text : { *(.text .text.*) } :text
    .rodata : { *(.rodata .rodata.*) } :text
    .atdos : ALIGN(4) { KEEP(*(.atdos)) } :text
    . = ALIGN(4096);
    .data : { __data_lo = .; *(.data .data.*) __data_hi = .; } :data
    .bss : { __bss_lo = .; *(.bss .bss.*) *(COMMON) __bss_hi = .; } :data
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
