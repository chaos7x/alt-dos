/* SPDX-License-Identifier: GPL-2.0-or-later */
ENTRY(codec_main)
SECTIONS {
    . = 0x10000;
    .all : { KEEP(*(.head)) *(.text .text.*) *(.rodata .rodata.*) *(.data .data.* .got .got.plt) }
    .bss : { *(.bss .bss.* COMMON) }
    _end = .;
    /DISCARD/ : { *(.eh_frame .comment .note* .rel*) }
}
