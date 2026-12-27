; SPDX-License-Identifier: GPL-2.0-or-later
; RMAGIC.BIN: Einsprung am Anfang (flach, fern aus rmthunk.asm gerufen)
cpu 386
segment _TEXT public class=CODE use32 align=16
extern rm_main_
..start:
        cld
        call    rm_main_
        retf
