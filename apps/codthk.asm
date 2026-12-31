; SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
; codthk.asm - Uebergang aus dem 16-Bit-Programm in einen Dekoderblock
; (codblk.c, Vorbild rmagic/rmthunk.asm). Nur ein Thread darf ihn rufen;
; FAPI-Aufrufe gibt es im Block nicht (16-Bit-Gate).
cpu 386
group DGROUP _DATA
segment _DATA public class=DATA use16 align=2
global _cb_dsel, _cb_csel, _cb_entry, _cb_esp, _cb_arg
_cb_dsel:  dw   0
_cb_csel:  dw   0
_cb_entry: dd   0
_cb_esp:   dd   0
_cb_arg:   dd   0
sv_sp:  dw      0
sv_ss:  dw      0
rc:     dw      0
segment _TEXT public class=CODE use16 align=1

; int cb_far(void)
global cb_far_
cb_far_:
        pushad
        push    es
        mov     [sv_sp], sp
        mov     [sv_ss], ss
        mov     cx, ds
        mov     dx, [_cb_csel]
        mov     ebx, [_cb_entry]
        mov     eax, [_cb_arg]
        mov     si, [_cb_dsel]
        mov     edi, [_cb_esp]
        mov     ss, si
        mov     esp, edi
        push    ecx
        push    edx                     ; Ziel des Fernaufrufs: CS, EIP
        push    ebx
        mov     ds, si
        mov     es, si
        o32 call far [ss:esp]
        add     esp, 8
        pop     ecx
        mov     ds, cx
        mov     ss, [sv_ss]
        mov     sp, [sv_sp]
        movzx   esp, sp
        cld
        mov     [rc], ax
        pop     es
        popad
        mov     ax, [rc]
        ret
