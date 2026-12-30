; SPDX-License-Identifier: GPL-2.0-or-later
; boxbios.asm : BIOS-Dienste der DOS-Box. Ohne Zahl: Werte ausgeben (INT 10h
; 1130h, 4F02h, INT 13h 08h, INT 16h 01h, 0485h nach Modus 13h). Mit Zahl
; Cursor: 1 aus + Modus 3, 2 Zeile 25 per INT 10h 02h, 3 per CRTC, 4 CRTC 0Ah
; Bit 5, 5 aus und Ende, 6 nichts, 7 wie 3, danach Text per INT 10h 0Eh
cpu 8086
org 100h
        mov     al, [82h]
        cmp     byte [80h], 2
        jb      werte
        cmp     al, '1'
        je      c1
        cmp     al, '2'
        je      c2
        cmp     al, '3'
        je      c3
        cmp     al, '4'
        je      c4
        cmp     al, '5'
        je      c5
        cmp     al, '7'
        je      c7
warte:  xor     ah, ah
        int     16h
        mov     ax, 4C00h
        int     21h
aus:    mov     ah, 1
        mov     cx, 2000h
        int     10h
        ret
c1:     call    aus
        mov     ax, 3
        int     10h
        jmp     warte
c5:     call    aus
        mov     ax, 4C00h
        int     21h
c2:     mov     ah, 2
        xor     bh, bh
        mov     dx, 1900h
        int     10h
        mov     ax, 0941h               ; ein Zeichen, Cursor bleibt draussen
        mov     bx, 7
        mov     cx, 1
        int     10h
        jmp     warte
c3:     call    crtc
        jmp     warte
crtc:   mov     dx, 3D4h
        mov     ax, 070Eh               ; 2000 = hinter dem Bild
        out     dx, ax
        mov     ax, 0D00Fh
        out     dx, ax
        ret
c4:     mov     dx, 3D4h
        mov     ax, 200Ah
        out     dx, ax
        jmp     warte
c7:     call    crtc
        mov     ax, 0E58h
        int     10h
        jmp     warte

werte:  push    es                      ; Zeichensatz 8x16, 'A'
        xor     bp, bp
        mov     es, bp
        mov     ax, 1130h
        mov     bh, 6
        int     10h
        mov     ax, es
        mov     si, m1
        call    zeig
        mov     ax, [es:bp + 'A' * 16 + 2]
        mov     si, m1a
        call    zeig
        mov     ax, cx
        mov     si, m1b
        call    zeig
        pop     es
        mov     ax, 4F02h
        mov     bx, 3
        int     10h
        mov     si, m2
        call    zeig
        mov     ah, 8
        mov     dl, 80h
        int     13h
        pushf
        mov     ax, dx
        mov     si, m3
        call    zeig
        pop     ax
        and     ax, 1
        mov     si, m3a
        call    zeig
        mov     ax, 0500h               ; graue Taste ablegen
        mov     cx, 48E0h
        int     16h
        mov     ah, 1
        int     16h
        mov     si, m4
        call    zeig
        mov     ah, 11h
        int     16h
        mov     si, m4b
        call    zeig
        xor     ah, ah
        int     16h
        mov     si, m4a
        call    zeig
        mov     ax, 13h
        int     10h
        mov     ax, 3
        int     10h
        push    ds
        mov     ax, 40h
        mov     ds, ax
        mov     ax, [85h]
        pop     ds
        mov     si, m5
        call    zeig
        mov     ax, 4C00h
        int     21h
; SI Text, AX Wert -> Standardausgabe
zeig:   push    ax
        push    bx
        push    cx
        push    dx
        mov     bx, ax
        mov     dx, si
        mov     ah, 9
        int     21h
        mov     cx, 4
.z:     rol     bx, 1
        rol     bx, 1
        rol     bx, 1
        rol     bx, 1
        mov     dl, bl
        and     dl, 15
        add     dl, '0'
        cmp     dl, '9'
        jbe     .a
        add     dl, 7
.a:     mov     ah, 2
        int     21h
        loop    .z
        mov     dx, nl
        mov     ah, 9
        int     21h
        pop     dx
        pop     cx
        pop     bx
        pop     ax
        ret
m1      db "1130h Segment      $"
m1a     db "      'A' Bild     $"
m1b     db "      Hoehe        $"
m2      db "4F02h Modus 3      $"
m3      db "13h/08h DL=80: DX  $"
m3a     db "      CF           $"
m4      db "16h/01h grau       $"
m4b     db "16h/11h            $"
m4a     db "16h/00h            $"
m5      db "0485h nach 13h     $"
nl      db 13, 10, '$'
