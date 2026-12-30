; SPDX-License-Identifier: GPL-2.0-or-later
; BOXGFX.COM - Grafik der DOS-Box: je Modus ein Bild, weiter mit einer Taste
; (nasm -f bin; angesehen von kernel7/boxtest.py)
    org 100h
    cpu 386
start:
    mov ax, 13h                 ; 1: 320 x 200, 256 Farben, direkt
    int 10h
    mov ax, 0A000h
    mov es, ax
    xor di, di
    xor bx, bx
.z: xor cx, cx
.s: mov al, cl
    shr al, 1
    add al, bl
    stosb
    inc cx
    cmp cx, 320
    jb .s
    inc bx
    cmp bx, 200
    jb .z
    mov si, t13
    call text
    call key

    mov ax, 12h                 ; 2: 640 x 480, 16 Farben
    int 10h
    mov ax, 0A000h
    mov es, ax
    mov dx, 3CEh
    mov ax, 0F01h               ; Set/Reset fuer alle Ebenen
    out dx, ax
    xor bl, bl
    mov di, 80 * 100
.b: mov al, 0
    mov ah, bl
    out dx, ax
    mov cx, 80 * 16
    rep stosb
    inc bl
    cmp bl, 16
    jb .b
    mov ax, 0001h
    out dx, ax
    mov ax, 0205h               ; Schreibart 2, Maske je Punkt, XOR
    out dx, ax
    mov ax, 1803h
    out dx, ax
    mov cx, 300                 ; eine Schraege ueber alles
    mov bx, 90 * 80
    mov ah, 80h
.l: mov al, 8
    out dx, ax
    mov al, [es:bx]
    mov byte [es:bx], 15
    add bx, 80
    ror ah, 1
    adc bx, 0
    loop .l
    mov ax, 0FF08h
    out dx, ax
    mov ax, 0003h
    out dx, ax
    mov ax, 0105h               ; Schreibart 1: Block kopieren
    out dx, ax
    push ds
    push es
    pop ds
    mov si, 80 * 90
    mov di, 80 * 380
    mov cx, 80 * 90
    rep movsb
    pop ds
    mov ax, 0005h
    out dx, ax
    mov si, t12
    call text
    xor ax, ax                  ; Mauszeiger mitten im Bild
    int 33h
    mov ax, 1
    int 33h
    call key
    mov ax, 2
    int 33h

    mov ax, 13h                 ; 3: 320 x 240 mit vier Ebenen (Mode X), zweite Seite
    int 10h
    mov dx, 3C4h
    mov ax, 0604h
    out dx, ax
    mov ax, 0100h
    out dx, ax
    mov dx, 3C2h
    mov al, 0E3h
    out dx, al
    mov dx, 3C4h
    mov ax, 0300h
    out dx, ax
    mov dx, 3D4h
    mov al, 11h
    out dx, al
    inc dx
    in al, dx
    and al, 7Fh
    out dx, al
    dec dx
    mov si, xtab
    mov cx, 10
    rep outsw
    mov ax, 0A000h
    mov es, ax
    mov dx, 3C4h
    mov ax, 0F02h
    out dx, ax
    xor di, di
    xor ax, ax
    mov cx, 32768
    rep stosw
    mov cl, 0                   ; je Ebene
.x: mov ah, 1
    shl ah, cl
    mov al, 2
    out dx, ax
    mov di, 80 * 240
    mov bx, 0
.y: mov ch, 0
.p: mov al, ch
    shl al, 2
    add al, cl
    xor al, bl
    stosb
    inc ch
    cmp ch, 80
    jb .p
    inc bx
    cmp bx, 240
    jb .y
    inc cl
    cmp cl, 4
    jb .x
    mov dx, 3D4h
    mov ax, 4B0Ch               ; 80 * 240 = 4B00h
    out dx, ax
    call key

    mov ax, 4                   ; 4: CGA
    int 10h
    mov ax, 0B800h
    mov es, ax
    mov di, 80 * 20
    mov al, 1Bh
    mov cx, 80 * 20
    rep stosb
    mov di, 2000h + 80 * 40
    mov al, 0E4h
    mov cx, 80 * 20
    rep stosb
    mov si, t04
    call text
    call key

    mov ax, 0Dh                 ; 5: EGA, 320 x 200
    int 10h
    mov cx, 0
.e: mov dx, cx
    shr dx, 1
    mov al, cl
    shr al, 3
    and al, 15
    mov ah, 0Ch
    mov bh, 0
    int 10h
    inc cx
    cmp cx, 320
    jb .e
    mov dx, 3C4h                ; DOS liest in zwei Ebenen auf einmal
    mov ax, 0502h
    out dx, ax
    mov ax, 3D00h
    mov dx, selbst
    int 21h
    mov bx, ax
    mov cx, 2000
    push ds
    push 0A000h
    pop ds
    mov dx, 40 * 150
    mov ah, 3Fh
    int 21h
    pop ds
    mov ah, 3Eh
    int 21h
    mov dx, 3C4h
    mov ax, 0F02h
    out dx, ax
    mov si, t0d
    call text
    call key
    mov ax, 3
    int 10h
    mov dx, tende
    mov ah, 9
    int 21h
    ret

text:
    mov bx, 0Eh
.n: lodsb
    or al, al
    jz .r
    mov ah, 0Eh
    int 10h
    jmp .n
.r: ret
key:
    mov ah, 0
    int 16h
    cmp al, 27
    jne .r
    mov ax, 3
    int 10h
    int 20h
.r: ret
xtab: dw 0D06h, 3E07h, 4109h, 0EA10h, 0AC11h, 0DF12h, 0014h, 0E715h, 0616h, 0E317h
selbst: db "BOXGFX.COM", 0
t13:  db "Modus 13h", 13, 10, 0
t12:  db "Modus 12h, 16 Farben", 13, 10, 0
t04:  db "Modus 4, CGA", 13, 10, 0
t0d:  db "Modus 0Dh, EGA", 13, 10, 0
tende: db "Wieder Text", 13, 10, "$"
