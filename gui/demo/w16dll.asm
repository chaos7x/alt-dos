; SPDX-License-Identifier: GPL-2.0-or-later
; Startcode fuer Win16-DLLs der GUI ohne Laufzeitbibliothek (LibEntry:
; DI = Instanz, DS = Daten, CX = lokaler Heap, ES:SI = Befehlszeile)
cpu 286
segment _NULL  public class=BEGDATA align=16 use16
segment _DATA  public class=DATA align=2 use16
segment _BSS   public class=BSS  align=2 use16
group DGROUP _NULL _DATA _BSS
segment _TEXT  public class=CODE align=1 use16
extern LOCALINIT, LIBMAIN
segment _NULL
        dw      0, 0, 0023h             ; DS:2 = FAPI-Gate wie bei crt0 (fapi.h)
        times 10 db 0
segment _TEXT
..start:
        push    di
        push    ds
        push    cx
        push    es
        push    si
        jcxz    .ohne
        xor     ax, ax
        push    ds
        push    ax
        push    cx
        call    far LOCALINIT
.ohne:  call    far LIBMAIN
        retf
