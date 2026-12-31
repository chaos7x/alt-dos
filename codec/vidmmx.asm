; SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
; vidmmx.asm - eine Bildzeile mit halb so breiter Farbe nach 32 Bit, 565 oder
; 555, acht Punkte auf einmal (vidout.h). Aufruf wie C, alles auf dem Stapel:
;   int  vo_cpu(void)       1 = MMX da und der Koprozessor nicht abgeschaltet
;   void vo_mmx(k, y, cb, cr, out, n, fmt)    n mal 8 Punkte
;   void vo_emms(void)
; k: struct vo_mm, je vier gleiche Worte: Schwarz, Y, V->R, U->G, V->G, U->B
; (Festkomma 13 Bit). Gerechnet wird mit 4 Bit hinter dem Komma, gerundet.
cpu 586
%ifidn __OUTPUT_FORMAT__, obj
segment _TEXT public class=CODE use32 align=16
%else
section .note.GNU-stack noalloc noexec nowrite progbits
section .text align=16
%endif
global vo_cpu, vo_mmx, vo_emms

align 16
c128:   times 4 dw 128
c8:     times 4 dw 8
mF8:    times 8 db 0F8h
mFC:    times 8 db 0FCh
m7C:    times 8 db 7Ch
m1F:    times 8 db 1Fh

vo_cpu: push    ebx
        pushfd
        pop     eax
        mov     ecx, eax
        xor     eax, 200000h            ; ID-Bit laesst sich kippen: CPUID da
        push    eax
        popfd
        pushfd
        pop     eax
        push    ecx
        popfd
        xor     eax, ecx
        and     eax, 200000h
        jz      .no
        xor     eax, eax
        cpuid
        or      eax, eax
        jz      .no
        mov     eax, 1
        cpuid
        xor     eax, eax
        bt      edx, 23
        jnc     .no
        smsw    ax
        and     eax, 4                  ; EM: Emulator, MMX gaebe #UD
        xor     eax, 4
        shr     eax, 2
.no:    pop     ebx
        ret

vo_emms:
        emms
        ret

%macro RGB 0                            ; mm0 = B, mm3 = G, mm1 = R, mm7 = 0
        movd    mm0, [ebx]
        movd    mm1, [edx]
        punpcklbw mm0, mm7
        punpcklbw mm1, mm7
        movq    mm3, [esi]
        psubw   mm0, [c128]
        psubw   mm1, [c128]
        movq    mm4, mm3
        psllw   mm0, 7
        psllw   mm1, 7
        movq    mm2, mm0
        punpcklbw mm3, mm7
        movq    mm5, mm1
        punpckhbw mm4, mm7
        pmulhw  mm2, [eax + 24]
        psubw   mm3, [eax]
        pmulhw  mm5, [eax + 32]
        psubw   mm4, [eax]
        pmulhw  mm0, [eax + 40]
        psllw   mm3, 7
        pmulhw  mm1, [eax + 16]
        psllw   mm4, 7
        pmulhw  mm3, [eax + 8]
        paddw   mm2, mm5
        pmulhw  mm4, [eax + 8]
        movq    mm5, mm0
        paddw   mm3, [c8]
        punpcklwd mm0, mm0
        paddw   mm4, [c8]
        punpckhwd mm5, mm5
        paddw   mm0, mm3
        paddw   mm5, mm4
        psraw   mm0, 4
        psraw   mm5, 4
        packuswb mm0, mm5
        movq    mm5, mm1
        punpcklwd mm1, mm1
        punpckhwd mm5, mm5
        paddw   mm1, mm3
        paddw   mm5, mm4
        psraw   mm1, 4
        psraw   mm5, 4
        packuswb mm1, mm5
        movq    mm5, mm2
        punpcklwd mm2, mm2
        punpckhwd mm5, mm5
        psubw   mm3, mm2
        psubw   mm4, mm5
        psraw   mm3, 4
        psraw   mm4, 4
        packuswb mm3, mm4
        add     esi, 8
        add     ebx, 4
        add     edx, 4
%endmacro
%macro PACK16 1                         ; G schon maskiert, um %1 nach links
        movq    mm2, mm0
        movq    mm4, mm3
        punpcklbw mm0, mm1
        punpckhbw mm2, mm1
        punpcklbw mm3, mm7
        punpckhbw mm4, mm7
        psllw   mm3, %1
        psllw   mm4, %1
        por     mm0, mm3
        por     mm2, mm4
        movq    [edi], mm0
        movq    [edi + 8], mm2
        add     edi, 16
%endmacro

align 16
vo_mmx: push    ebx
        push    esi
        push    edi
        mov     eax, [esp + 16]
        mov     esi, [esp + 20]
        mov     ebx, [esp + 24]
        mov     edx, [esp + 28]
        mov     edi, [esp + 32]
        mov     ecx, [esp + 36]
        pxor    mm7, mm7
        cmp     dword [esp + 40], 16
        je      near .565
        jb      near .555
align 16
.32:    RGB
        movq    mm2, mm0
        punpcklbw mm0, mm3
        punpckhbw mm2, mm3
        movq    mm4, mm1
        punpcklbw mm1, mm7
        punpckhbw mm4, mm7
        movq    mm5, mm0
        punpcklwd mm0, mm1
        punpckhwd mm5, mm1
        movq    mm6, mm2
        punpcklwd mm2, mm4
        punpckhwd mm6, mm4
        movq    [edi], mm0
        movq    [edi + 8], mm5
        movq    [edi + 16], mm2
        movq    [edi + 24], mm6
        add     edi, 32
        dec     ecx
        jnz     near .32
        jmp     .end
align 16
.565:   RGB
        psrlq   mm0, 3
        pand    mm1, [mF8]
        pand    mm0, [m1F]
        pand    mm3, [mFC]
        PACK16  3
        dec     ecx
        jnz     near .565
        jmp     .end
align 16
.555:   RGB
        psrlq   mm0, 3
        psrlq   mm1, 1
        pand    mm0, [m1F]
        pand    mm1, [m7C]
        pand    mm3, [mF8]
        PACK16  2
        dec     ecx
        jnz     near .555
.end:   pop     edi
        pop     esi
        pop     ebx
        ret
