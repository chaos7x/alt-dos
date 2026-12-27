; SPDX-License-Identifier: GPL-2.0-or-later
; RMTEST.COM - spielt eine MPEG-Datei ueber die ReelMagic-Schnittstelle, mit
; einem Rahmen aus VGA-Grafik darueber (docs/REELMAGIC.md)
;   RMTEST DATEI [/L | /P]   /L = von vorn, wenn er zu Ende ist, /P = das
;   letzte Bild bleibt stehen, /X = Mode X, /V = VGA 640x480 statt 13h
; Tasten: Leer = anhalten/weiter, Z = Film vor/hinter dem VGA-Bild, S = an
; den Anfang, L/P = halbe/volle Groesse, Esc = Ende
bits 16
cpu 386
org 100h
        cld
        mov     si, 81h
.sp:    lodsb
        cmp     al, ' '
        je      .sp
        cmp     al, 13
        je      usage
        dec     si
        mov     [fname], si
.nm:    lodsb
        cmp     al, 13
        je      .ne
        cmp     al, ' '
        jne     .nm
        cmp     byte [si], '/'
        jne     .ne
.op:    mov     al, [si+1]              ; /L /P /X /V
        and     al, 0DFh
        cmp     al, 'X'
        je      .vm
        cmp     al, 'V'
        jne     .lm
.vm:    mov     [vmode], al
        jmp     .ne2
.lm:    mov     byte [mode], 4
        cmp     al, 'P'
        jne     .ne2
        mov     byte [mode], 1
.ne2:   mov     byte [si-1], 0
        add     si, 2
        cmp     word [si], ' /'
        lea     si, [si+1]
        je      .op
        jmp     .go2
.ne:    mov     byte [si-1], 0
.go2:
        xor     ax, ax
        mov     es, ax
        mov     bx, 80h * 4
.s:     push    es
        les     di, [es:bx]
        add     di, 3
        mov     si, sig
        mov     cx, 9
        repe    cmpsb
        pop     es
        je      .f
        add     bx, 4
        cmp     bx, 400h
        jb      .s
        mov     dx, m_drv
        jmp     err
.f:     shr     bx, 2
        mov     [rmint+1], bl
        mov     bx, 0E00h               ; Ruecksetzen
        xor     cx, cx
        xor     ax, ax
        xor     dx, dx
        call    rm
        mov     bh, 9                   ; "magischer" Schluessel
        mov     cx, 0210h
        mov     ax, 4041h
        mov     dx, 4004h
        call    rm
        mov     bx, 0100h               ; oeffnen
        mov     cx, 1
        mov     ax, [fname]
        mov     dx, ds
        call    rm
        or      ax, ax
        mov     dx, m_open
        jz      err
        mov     [h], al
        mov     cx, 0403h
        call    get
        mov     [w], ax
        mov     [hh], dx
        mov     cx, 0202h
        call    get
        mov     [typ], ax
        cmp     byte [vmode], 'V'
        je      .v12
        mov     ax, 13h
        int     10h
        cmp     byte [vmode], 'X'
        je      .vx
        call    paint
        jmp     .vk
.v12:   mov     ax, 12h
        int     10h
        call    paint12
        jmp     .vk
.vx:    call    paintx
.vk:
        mov     ax, 4
        call    zord
        mov     cx, 040Dh
        xor     ax, ax
        call    set
        call    play
main:   push    40h                     ; ein Kaestchen wandert in der Leiste
        pop     es
        mov     ax, [es:6Ch]
        cmp     ax, [last]
        je      .k
        cmp     byte [vmode], 0
        jne     .k
        mov     [last], ax
        push    0A000h
        pop     es
        mov     di, [box]
        mov     al, 9
        call    square
        inc     word [box]
        cmp     word [box], 320 * 4 + 310
        jb      .b
        mov     word [box], 320 * 4
.b:     mov     di, [box]
        mov     al, 14
        call    square
.k:     mov     cx, 0204h
        call    get
        test    al, 4
        jnz     .r
        cmp     byte [paus], 0
        jne     .r
        cmp     byte [mode], 1          ; zu Ende; /P: Bild bleibt stehen
        jne     done
.r:     mov     ah, 1
        int     16h
        jz      main
        xor     ax, ax
        int     16h
        cmp     al, 27
        je      done
        cmp     al, ' '
        jne     .n1
        xor     byte [paus], 1
        jnz     .st
        call    play
        jmp     main
.st:    mov     bh, 4
        call    cmd
        jmp     main
.n1:    or      al, 20h
        cmp     al, 'z'
        jne     .n2
        mov     ax, [z]
        xor     ax, 6
        call    zord
        jmp     main
.n2:    cmp     al, 's'
        jne     .n3
        mov     bh, 6
        mov     cx, 0201h
        jmp     .go
.n3:    cmp     al, 'l'
        jne     .n4
        mov     cx, 1409h
        mov     ax, 160
        mov     dx, 100
        call    set2
        mov     cx, 2408h
        mov     ax, 80
        mov     dx, 50
        call    set2
        jmp     main
.n4:    cmp     al, 'p'
        jne     main
        mov     cx, 1409h
        xor     ax, ax
        xor     dx, dx
        call    set2
        mov     cx, 2408h
        call    set2
        jmp     main
.go:    mov     bl, [h]
        xor     ax, ax
        xor     dx, dx
        call    rm
        jmp     main

done:   mov     cx, 0206h
        call    get
        mov     [pos], ax
        mov     [pos+2], dx
        mov     bh, 2
        call    cmd
        mov     ax, 3
        int     10h
        mov     ax, [w]
        call    dec
        mov     al, 'x'
        int     29h
        mov     ax, [hh]
        call    dec
        mov     dx, m_typ
        mov     ah, 9
        int     21h
        mov     ax, [typ]
        call    dec
        mov     dx, m_pos
        mov     ah, 9
        int     21h
        mov     eax, [pos]
        shr     eax, 10
        call    dec
        mov     dx, m_kb
        mov     ah, 9
        int     21h
        mov     ax, 4C00h
        int     21h
usage:  mov     dx, m_use
err:    mov     ah, 9
        int     21h
        mov     ax, 4C01h
        int     21h

play:   mov     bh, 3
        mov     cl, [mode]
        xor     ch, ch
        jmp     cmd2
cmd:    xor     cx, cx
cmd2:   mov     bl, [h]
        xor     ax, ax
        xor     dx, dx
        jmp     rm
get:    mov     bh, 0Ah
        jmp     cmd2
zord:   mov     [z], ax
        mov     cx, 040Eh
set:    xor     dx, dx
set2:   mov     bh, 9
        mov     bl, [h]
rm:
rmint:  int     0
        ret

dec:    mov     bx, 10
        xor     cx, cx
.d:     xor     dx, dx
        div     bx
        push    dx
        inc     cx
        or      ax, ax
        jnz     .d
.p:     pop     ax
        add     al, '0'
        int     29h
        loop    .p
        ret

square: mov     dx, 8
.y:     mov     cx, 8
        rep     stosb
        add     di, 312
        dec     dx
        jnz     .y
        ret

paint:  push    0A000h                  ; Rahmen in Farbe 9, Farbtafel unten,
        pop     es                      ; in der Mitte Farbe 0 = Film
        xor     di, di
        mov     cx, 320 * 16
        mov     al, 9
        rep     stosb
        mov     dx, 168
.l:     mov     cx, 12
        mov     al, 9
        rep     stosb
        xor     al, al
        mov     cx, 296
        rep     stosb
        mov     al, 9
        mov     cx, 12
        rep     stosb
        dec     dx
        jnz     .l
        mov     dx, 16
.c:     mov     cx, 320
        xor     bx, bx
.x:     mov     al, bl
        stosb
        inc     bx
        loop    .x
        dec     dx
        jnz     .c
text:   mov     ah, 2
        xor     bh, bh
        mov     dx, 0303h
        int     10h
        mov     si, m_vga
.t:     lodsb
        or      al, al
        jz      .r
        mov     ah, 0Eh
        mov     bx, 15
        int     10h
        jmp     .t
.r:     ret

; Mode X: Ebenen einzeln, sonst dasselbe Bild
paintx: mov     dx, 3C4h
        mov     ax, 0604h
        out     dx, ax
        mov     dx, 3D4h
        mov     ax, 0014h
        out     dx, ax
        mov     ax, 0E317h
        out     dx, ax
        push    0A000h
        pop     es
        xor     bp, bp                  ; Ebene
.p:     mov     cx, bp
        mov     ax, 0102h
        shl     ah, cl
        mov     dx, 3C4h
        out     dx, ax
        xor     di, di
        xor     dx, dx                  ; Zeile
.y:     mov     bx, bp                  ; Spalte
.x:     mov     al, 9
        cmp     dx, 16
        jb      .s
        mov     al, bl
        cmp     dx, 184
        jae     .s
        mov     al, 9
        cmp     bx, 12
        jb      .s
        cmp     bx, 308
        jae     .s
        xor     al, al
.s:     stosb
        add     bx, 4
        cmp     bx, 320
        jb      .x
        inc     dx
        cmp     dx, 200
        jb      .y
        inc     bp
        cmp     bp, 4
        jb      .p
        ret

; 640x480 mit 16 Farben: Balken oben und unten, Text
paint12:
        mov     dx, 3C4h
        mov     ax, 0902h               ; Farbe 9 = Ebenen 0 und 3
        out     dx, ax
        push    0A000h
        pop     es
        mov     al, 0FFh
        xor     di, di
        mov     cx, 80 * 40
        rep     stosb
        mov     di, 80 * 440
        mov     cx, 80 * 40
        rep     stosb
        mov     ax, 0F02h
        out     dx, ax
        jmp     text

sig:    db      'FMPDriver'
fname:  dw      0
last:   dw      0
box:    dw      320 * 4
z:      dw      4
w:      dw      0
hh:     dw      0
typ:    dw      0
pos:    dd      0
h:      db      0
mode:   db      0
paus:   db      0
vmode:  db      0                       ; X = Mode X, V = 640x480x16
m_vga:  db      'VGA', 0
m_typ:  db      ', Art $'
m_pos:  db      ', gelesen $'
m_kb:   db      ' KB', 13, 10, '$'
m_drv:  db      'FMPDRV.EXE ist nicht geladen.', 13, 10, '$'
m_open: db      'Datei fehlt oder ist kein MPEG.', 13, 10, '$'
m_use:  db      'RMTEST DATEI [/L|/P] [/X|/V]   MPEG-Film ueber die ReelMagic-Karte zeigen', 13, 10
        db      'Leer Pause, Z vor/hinter, S Anfang, L/P klein/gross, Esc Ende', 13, 10, '$'
