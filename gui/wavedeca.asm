; SPDX-License-Identifier: GPL-2.0-or-later
; wavedeca.asm - Einsprung von WAVEDEC.DLL (wavedec.c): eigenes DS, alle
; 32-Bit-Register bleiben erhalten - die GUI ruft ihn aus waveOutWrite, und
; dort darf ein Programm seine oberen Haelften behalten
cpu 386
segment _NULL  public class=BEGDATA align=16 use16
segment _DATA  public class=DATA align=2 use16
segment CONST  public class=DATA align=2 use16
segment CONST2 public class=DATA align=2 use16
segment _BSS   public class=BSS  align=2 use16
group DGROUP _NULL CONST CONST2 _DATA _BSS
segment _TEXT  public class=CODE align=1 use16
extern wd_call_
segment _NULL
        dw      0, 0, 0023h             ; DS:2 = FAPI-Gate wie bei crt0 (fapi.h)
        times 10 db 0
segment _TEXT
; WORD FAR PASCAL WAVEDEC(struct wd_req FAR *r)
global WAVEDEC
WAVEDEC:
        push    bp
        mov     bp, sp
        push    ax                      ; [bp-2] Ergebnis
        pushad
        push    ds
        push    es
        mov     ax, DGROUP
        mov     ds, ax
        cld
        mov     ax, [bp + 6]
        mov     dx, [bp + 8]
        call    wd_call_
        mov     [bp - 2], ax
        pop     es
        pop     ds
        popad
        pop     ax
        pop     bp
        retf    4
