; SPDX-License-Identifier: GPL-2.0-or-later
; emsrom.asm - Karten-ROMs fuer QEMU (-option-rom), stellen den oberen
; Speicher einer VMware-VM nach. SeaBIOS legt ROMs nur hintereinander und
; leert alles dahinter, deshalb zwei: das grosse haelt den Platz bis fast
; E0000 frei, das kleine (-DKLEIN) kuerzt es danach auf die Seiten bis CCFFF
; und leert CD000 bis DBFFF. ART = 3: das grosse gibt sich als Grafikkarte aus
%ifndef KB
%define KB 76
%endif
%ifndef ART
%define ART 1
%endif
cpu 386
org 0
        db      55h, 0AAh, KB * 2
        jmp     near init
        times 18h - ($ - $$) db 0
        dw      pcir
%ifndef KLEIN
        db      "ATROM"
%endif
init:
%ifdef KLEIN
        pushad
        push    ds
        push    es
        cld
        mov     bx, 0C800h
.s:     mov     ds, bx                  ; das grosse suchen
        cmp     word [0], 0AA55h
        jne     .n
        cmp     dword [1Ah], "ATRO"
        je      .da
.n:     add     bx, 80h
        cmp     bx, 0E000h
        jb      .s
        jmp     short .aus
.da:    mov     ax, 0CD00h
        sub     ax, bx
        shr     ax, 5
        mov     [2], al
        mov     ax, 0CD00h
        mov     es, ax
        xor     di, di
        xor     ax, ax
        mov     cx, 7800h               ; 60 KB
        rep     stosw
.aus:   pop     es
        pop     ds
        popad
%endif
        xor     ax, ax
        retf
align 4
pcir:   db      "PCIR"
        dw      0FFFEh, 1, 0, 18h
        db      0, 0, 0, ART            ; Revision, Klasse
        dw      KB * 2, 0
        db      0, 80h
        dw      0
%assign i 0
%rep (KB * 1024 - ($ - $$)) / 2
        dw      i ^ 2A5Ch
%assign i i + 1
%endrep
