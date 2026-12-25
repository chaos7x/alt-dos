; SPDX-License-Identifier: GPL-2.0-or-later
; #GP aus einem Win16-Programm (FAPI_SEGCTL SEG_GPHND): Register auf den
; Stapel des Programms (struct gpfr in w16gp.c), gp_fix bildet den Befehl
; nach und nennt die Stelle des Rahmens - bei POP Sreg liegt er danach ein
; Wort hoeher.
segment _DATA public class=DATA align=2 use16
group DGROUP _DATA
segment krnl16_TEXT public class=W16CODE align=1 use16
extern gp_fix_

global _gp_entry
_gp_entry:
%ifdef CPU386
        cpu 386
        pushad
        push    ds
        push    es
        push    fs
        push    gs
%else
        cpu 286
        pusha
        push    ds
        push    es
%endif
        mov     ax, DGROUP
        mov     ds, ax
        mov     ax, sp
        mov     dx, ss
        call    far gp_fix_             ; (struct gpfr __far *) in DX:AX
        mov     sp, ax
%ifdef CPU386
        pop     gs
        pop     fs
        pop     es
        pop     ds
        popad
%else
        pop     es
        pop     ds
        popa
%endif
        add     sp, 2                   ; Fehlercode
        iret
