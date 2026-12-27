; SPDX-License-Identifier: GPL-2.0-or-later
;
; AT-DOS 6.8 - Rechenkerne zum Sortieren beim Packen mit bzip2 (bz2enc.c),
; 32-Bit-Register (386), Regeln wie in bz386.asm. Der Aufbau der Bloecke
; steht auch in bz2enc.c (struct gtq, part, ecl, ins).

cpu 386
bits 16

; vor "segment": NASM setzt nach endstruc den Abschnitt neu
struc gtq
.i      resd 1
.j      resd 1
.n      resd 1
.q      resd 1
.k      resd 1
.bud    resd 1
.bl     resw 1
endstruc
struc part
.pt     resw 1
.bl     resw 1
.med    resd 1
.unlo   resd 1
.unhi   resd 1
.ltlo   resd 1
.gthi   resd 1
.d      resd 1
endstruc
struc ecl
.pt     resw 1
.bl     resw 1
.ft     resw 1
.n      resd 1
.h      resd 1
endstruc
struc ins
.pt     resw 1
.bl     resw 1
.v      resd 1                          ; v + d
.d      resd 1
.h      resd 1
.lo     resd 1                          ; lo + h
.j      resd 1
.w      resd 1
endstruc

segment _TEXT public class=CODE align=1 use16
group CGROUP _TEXT

global bz_gt32_, bz_gtq32_, bz_part32_, bz_partb32_, bz_ecl32_, bz_ins32_
extern bz_gt_

; ---------------------------------------------------------------------------
; int bz_gt32(const unsigned *bl, const u32 *i, const u32 *j)
;   AX = Selektoren zu block[], DX/BX = Zeiger auf die beiden Stellen
; Vergleicht die ersten 12 Zeichen: 1 = groesser, 0 = kleiner, 2 = gleich
; (oder eine Stelle zu nah am Segmentende) - dann entscheidet C.
bz_gt32_:
        push    ebx
        push    ecx
        push    si
        push    di
        push    es
        push    fs
        mov     si, ax
        mov     di, dx
        mov     ecx, [di]               ; i
        mov     ebx, [bx]               ; j
        mov     di, cx
        cmp     cx, 65524
        ja      .c
        cmp     bx, 65524
        ja      .c
        shr     ecx, 16
        add     cx, cx
        push    bx
        mov     bx, cx
        mov     es, [bx+si]
        pop     bx
        mov     ecx, ebx
        shr     ecx, 16
        add     cx, cx
        add     si, cx
        mov     fs, [si]
        mov     ecx, [es:di]
        cmp     ecx, [fs:bx]
        jne     .d
        add     di, 4
        add     bx, 4
        mov     ecx, [es:di]
        cmp     ecx, [fs:bx]
        jne     .d
        add     di, 4
        add     bx, 4
        mov     ecx, [es:di]
        cmp     ecx, [fs:bx]
        jne     .d
.c:     mov     ax, 2
        jmp     .x
.d:     cmp     cl, [fs:bx]             ; erstes ungleiches Zeichen
        jne     .f
        inc     bx
        shr     ecx, 8
        jmp     .d
.f:     mov     ax, 0
        adc     ax, 0                   ; 1 = kleiner
        xor     al, 1
.x:     pop     fs
        pop     es
        pop     di
        pop     si
        pop     ecx
        pop     ebx
        ret

; ---------------------------------------------------------------------------
; int bz_gtq32(const unsigned *bl, struct gtq *g)
;   AX = Selektoren zu block[] und quadrant[], DX = g
; Runden zu 8 Stellen: Zeichen und quadrant vergleichen, 4 Stellen auf
; einmal. Vier Zeiger gleichzeitig: ES:EBX/FS:ESI Zeichen, GS:EDI/DS:ECX
; quadrant (obere Haelften 0), daher Adressen ueber BP = SS = DGROUP.
; %1 Segmentregister, %2 Offset, EAX = Stelle in Zeichen bzw. Worten
%macro GTSEG 3                          ; %3 = 0 Zeichen, 1 Worte
%if %3
        add     eax, eax
%endif
        movzx   %2, ax
        shr     eax, 16
        add     ax, ax
        add     ax, [bp+gtq.bl]
        push    bx
        mov     bx, ax
        mov     ax, [ss:bx]
        pop     bx
        mov     %1, ax
%endmacro

bz_gtq32_:
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    bp
        push    ds
        push    es
        push    fs
        push    gs
        mov     bp, dx
        mov     [bp+gtq.bl], ax
.neu:   mov     eax, [bp+gtq.i]
        GTSEG   es, ebx, 0
        mov     eax, [bp+gtq.j]
        GTSEG   fs, esi, 0
        mov     eax, [bp+gtq.q]
        add     eax, [bp+gtq.i]
        GTSEG   gs, edi, 1
        mov     eax, [bp+gtq.q]
        add     eax, [bp+gtq.j]
        GTSEG   ds, ecx, 1
.r:     cmp     ebx, 65528
        ja      .c
        cmp     esi, 65528
        ja      .c
        cmp     edi, 65520
        ja      .c
        cmp     ecx, 65520
        ja      .c
%rep 2
        mov     eax, [es:ebx]
        cmp     eax, [fs:esi]
        jne     .d
        mov     eax, [gs:edi]
        cmp     eax, [ds:ecx]
        jne     .d
        mov     eax, [gs:edi+4]
        cmp     eax, [ds:ecx+4]
        jne     .d
        add     ebx, 4
        add     esi, 4
        add     edi, 8
        add     ecx, 8
%endrep
        dec     dword [bp+gtq.bud]
        sub     dword [bp+gtq.k], 8
        js      .g
        xor     ah, ah                  ; 1 = eine Stelle lief herum
        mov     edx, [bp+gtq.i]
        add     edx, 8
        cmp     edx, [bp+gtq.n]
        jb      .i
        sub     edx, [bp+gtq.n]
        inc     ah
.i:     mov     [bp+gtq.i], edx
        mov     edx, [bp+gtq.j]
        add     edx, 8
        cmp     edx, [bp+gtq.n]
        jb      .j
        sub     edx, [bp+gtq.n]
        inc     ah
.j:     mov     [bp+gtq.j], edx
        test    ah, ah
        jz      .r
        jmp     .neu
.c:     mov     ax, 2
        jmp     .x
.g:     mov     ax, 3
        jmp     .x
.d:     mov     al, [es:ebx]            ; unter diesen vieren ist einer
        cmp     al, [fs:esi]
        jne     .e
        mov     ax, [gs:edi]
        cmp     ax, [ds:ecx]
        jne     .e
        inc     ebx
        inc     esi
        add     edi, 2
        add     ecx, 2
        jmp     .d
.e:     mov     ax, 0
        adc     ax, 0                   ; 1 = kleiner
        xor     al, 1
.x:     pop     gs
        pop     fs
        pop     es
        pop     ds
        pop     bp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret

; ---------------------------------------------------------------------------
; void bz_part32(struct part *p), void bz_partb32(struct part *p)   AX = p
; Aufteilen in < = > wie in fallbackQSort3/mainQSort3 (Kommentar in
; bz2enc.c): laeuft, bis unlo > unhi. BP = p, EDX = Rest zwischen beiden,
; ES:DI laufende Stelle in ptr[], GS:SI Rand der Gleichen.
%macro PSEG 1                           ; %1 = Selektor zu ptr[EBX]
        shr     ebx, 14
        add     bx, bx
        add     bx, [bp+part.pt]
        mov     %1, [bx]
%endmacro
%macro PPTR 3                           ; Segment, Offset, Feld
        mov     ebx, [bp+part.%3]
        mov     %2, bx
        shl     %2, 2
        PSEG    %1
%endmacro
%macro FETCH0 0                         ; eclass[EAX] mit med vergleichen
        mov     ebx, eax
        shr     ebx, 14
        add     bx, bx
        add     bx, [bp+part.bl]
        mov     fs, [bx]
        mov     bx, ax
        shl     bx, 2
        mov     ecx, [fs:bx]
        cmp     ecx, [bp+part.med]
%endmacro
%macro FETCH1 0                         ; block[EAX + d]
        mov     ebx, eax
        add     ebx, [bp+part.d]
        mov     cx, bx
        shr     ebx, 16
        add     bx, bx
        add     bx, [bp+part.bl]
        mov     fs, [bx]
        mov     bx, cx
        mov     cl, [fs:bx]
        cmp     cl, [bp+part.med]
%endmacro

%macro PARTI 1
        pushad
        push    es
        push    fs
        push    gs
        mov     bp, ax
%%top:  mov     edx, [bp+part.unhi]
        sub     edx, [bp+part.unlo]
        inc     edx
        jle     near %%done
        PPTR    es, di, unlo
        PPTR    gs, si, ltlo
%%l:    mov     eax, [es:di]            ; von unten
        FETCH%1
        ja      %%ls
        jne     %%ln
        mov     ebx, [gs:si]
        mov     [gs:si], eax
        mov     [es:di], ebx
        inc     dword [bp+part.ltlo]
        add     si, 4
        jnz     %%ln
        mov     ebx, [bp+part.ltlo]
        PSEG    gs
%%ln:   inc     dword [bp+part.unlo]
        dec     edx
        jz      near %%done
        add     di, 4
        jnz     %%l
        mov     ebx, [bp+part.unlo]
        PSEG    es
        jmp     %%l
%%ls:   PPTR    es, di, unhi
        PPTR    gs, si, gthi
%%r:    mov     eax, [es:di]            ; von oben
        FETCH%1
        jb      %%rs
        jne     %%rn
        mov     ebx, [gs:si]
        mov     [gs:si], eax
        mov     [es:di], ebx
        dec     dword [bp+part.gthi]
        js      %%rn                    ; -1: alles gleich, gleich fertig
        sub     si, 4
        jnc     %%rn
        mov     ebx, [bp+part.gthi]
        PSEG    gs
%%rn:   dec     dword [bp+part.unhi]
        dec     edx
        jz      %%done
        sub     di, 4
        jnc     %%r
        mov     ebx, [bp+part.unhi]
        PSEG    es
        jmp     %%r
%%rs:   PPTR    gs, si, unlo            ; tauschen
        mov     ebx, [gs:si]
        mov     [gs:si], eax
        mov     [es:di], ebx
        inc     dword [bp+part.unlo]
        dec     dword [bp+part.unhi]
        jmp     %%top
%%done: pop     gs
        pop     fs
        pop     es
        popad
        ret
%endmacro

bz_part32_:
        PARTI   0
bz_partb32_:
        PARTI   1

; ---------------------------------------------------------------------------
; void bz_ecl32(struct ecl *e)          AX = e
; j = 0; je i: Kopfbit i -> j = i; eclass[(ptr[i] - h) mod n] = j
bz_ecl32_:
        pushad
        push    es
        push    fs
        push    gs
        mov     bp, ax
        xor     esi, esi                ; i
        xor     ecx, ecx                ; j
        xor     di, di
.o:     cmp     esi, [bp+ecl.n]         ; i durch 16 teilbar
        jae     .e
        mov     ebx, esi                ; 16 Kopfbits
        shr     ebx, 19
        add     bx, bx
        add     bx, [bp+ecl.ft]
        mov     gs, [bx]
        mov     ebx, esi
        shr     ebx, 3
        mov     dx, [gs:bx]
        test    di, di
        jnz     .i
        mov     ebx, esi                ; naechstes Segment von ptr[]
        shr     ebx, 14
        add     bx, bx
        add     bx, [bp+ecl.pt]
        mov     es, [bx]
.i:     shr     dx, 1
        jnc     .n
        mov     ecx, esi
.n:     mov     eax, [es:di]
        sub     eax, [bp+ecl.h]
        jnc     .p
        add     eax, [bp+ecl.n]
.p:     mov     ebx, eax
        shr     ebx, 14
        add     bx, bx
        add     bx, [bp+ecl.bl]
        mov     fs, [bx]
        mov     bx, ax
        shl     bx, 2
        mov     [fs:bx], ecx
        add     di, 4
        inc     esi
        test    si, 15
        jz      .o
        cmp     esi, [bp+ecl.n]
        jb      .i
.e:     pop     gs
        pop     fs
        pop     es
        popad
        ret

; ---------------------------------------------------------------------------
; void bz_ins32(struct ins *p)          AX = p
; Innere Schleife von mainSimpleSort: solange die Folge bei ptr[j - h]
; groesser ist als die von v, ptr[j - h] nach ptr[j], j -= h (bis unter
; lo + h). 12 Zeichen hier, bei Gleichstand entscheidet bz_gt in C.
bz_ins32_:
        pushad
        push    es
        push    fs
        push    gs
        mov     bp, ax
        mov     edi, [bp+ins.j]
        mov     ebx, [bp+ins.v]
        mov     si, bx                  ; FS:SI = Folge v
        shr     ebx, 16
        add     bx, bx
        add     bx, [bp+ins.bl]
        mov     fs, [bx]
.l:     mov     ebx, edi
        sub     ebx, [bp+ins.h]
        mov     cx, bx
        shr     ebx, 14
        add     bx, bx
        add     bx, [bp+ins.pt]
        mov     es, [bx]
        mov     bx, cx
        shl     bx, 2
        mov     eax, [es:bx]
        mov     [bp+ins.w], eax
        add     eax, [bp+ins.d]
        mov     cx, ax
        cmp     cx, 65524
        ja      .c
        cmp     si, 65524
        ja      .c
        shr     eax, 16
        add     ax, ax
        add     ax, [bp+ins.bl]
        mov     bx, ax
        mov     gs, [bx]
        mov     bx, cx
        mov     ecx, [gs:bx]
        mov     eax, [fs:si]
        cmp     ecx, eax
        jne     .d
        mov     ecx, [gs:bx+4]
        mov     eax, [fs:si+4]
        cmp     ecx, eax
        jne     .d
        mov     ecx, [gs:bx+8]
        mov     eax, [fs:si+8]
        cmp     ecx, eax
        jne     .d
.c:     push    fs                      ; bz_gt(w + d, v + d)
        push    si
        push    edi
        push    bp
        mov     eax, [bp+ins.w]
        add     eax, [bp+ins.d]
        mov     edx, eax
        shr     edx, 16
        mov     bx, [bp+ins.v]
        mov     cx, [bp+ins.v+2]
        call    bz_gt_
        pop     bp
        pop     edi
        pop     si
        pop     fs
        test    ax, ax
        jz      .e
        jmp     .g
.d:     cmp     cl, al                  ; erstes ungleiches Zeichen
        jne     .f
        shr     ecx, 8
        shr     eax, 8
        jmp     .d
.f:     jb      .e
.g:     mov     ebx, edi                ; ptr[j] = w
        shr     ebx, 14
        add     bx, bx
        add     bx, [bp+ins.pt]
        mov     es, [bx]
        mov     bx, di
        shl     bx, 2
        mov     eax, [bp+ins.w]
        mov     [es:bx], eax
        sub     edi, [bp+ins.h]
        cmp     edi, [bp+ins.lo]
        jge     .l
.e:     mov     [bp+ins.j], edi
        pop     gs
        pop     fs
        pop     es
        popad
        ret
