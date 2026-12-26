; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 7.x - Programme, die mit dem Kernel geladen werden, solange es kein
; Dateisystem gibt. Jedes beginnt auf einer eigenen Seite und fuellt seine
; letzte auf: die Seiten sind in Ring 3 lesbar, vom Kernel steht nichts darin.
        bits 32
        global programs

%macro prog 2                           ; Name, Datei
section .progs progbits alloc noexec nowrite align=4096
        align 4096, db 0
%%lo:   incbin %2
%%hi:   align 4096, db 0
section .rodata
%%name: db %1, 0
section .ptab progbits alloc noexec nowrite align=4
        dd %%name, %%lo, %%hi
%endmacro

section .ptab progbits alloc noexec nowrite align=4
programs:
        prog "HALLO", "hallo.elf"
%ifdef PTEST
        prog "PTEST", "ptest.elf"
%endif
section .ptab
        dd 0, 0, 0

section .note.GNU-stack noalloc noexec nowrite progbits
