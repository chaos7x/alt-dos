; SPDX-License-Identifier: GPL-2.0-or-later
; RMAGIC.EXE: Uebergang in den flachen 32-Bit-Teil (docs/REELMAGIC.md)
cpu 386
group DGROUP _DATA
segment _DATA public class=DATA use16 align=2
global _rm_dsel, _rm_csel
_rm_dsel: dw    0
_rm_csel: dw    0
sv_sp:  dw      0
sv_ss:  dw      0
fp32:   dd      10000h                  ; RW_CODE
fp32s:  dw      0
segment _TEXT public class=CODE use16 align=1

; void rm_run(void): Auftrag im letzten 64-KB-Platz ausfuehren. Nur ein
; Thread ruft das. FAPI-Aufrufe gibt es dort nicht (16-Bit-Gate).
global rm_run_
rm_run_:
        pushad
        push    es
        mov     ax, [_rm_csel]
        mov     [fp32s], ax
        mov     [sv_sp], sp
        mov     [sv_ss], ss
        mov     cx, ds
        mov     ax, [_rm_dsel]
        mov     ss, ax
        mov     esp, 5FFF0h             ; RW_STKTOP
        push    ecx
        mov     es, ax
        ; fern rufen, solange DS noch auf fp32 zeigt: Ziel auf den Stapel
        push    dword [fp32s]
        push    dword [fp32]
        mov     ds, ax
        o32 call far [ss:esp]
        add     esp, 8
        pop     ecx
        mov     ds, cx
        mov     ss, [sv_ss]
        mov     sp, [sv_sp]
        movzx   esp, sp
        cld
        pop     es
        popad
        ret

; void far_words(unsigned dsel, unsigned doff, unsigned ssel, unsigned soff,
; unsigned bytes) (cdecl): Doppelworte kopieren
global _far_words
_far_words:
        push    bp
        mov     bp, sp
        push    ds
        push    es
        push    si
        push    di
        mov     es, [bp+4]
        mov     di, [bp+6]
        mov     ds, [bp+8]
        mov     si, [bp+10]
        mov     cx, [bp+12]
        shr     cx, 2
        cld
        rep     movsd
        mov     cx, [bp+12]
        and     cx, 3
        rep     movsb
        pop     di
        pop     si
        pop     es
        pop     ds
        pop     bp
        ret
