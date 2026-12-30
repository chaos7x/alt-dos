; SPDX-License-Identifier: GPL-2.0-or-later
; SNDTEST.COM - Ton in der DOS-Box (nasm -f bin; Pruefung kernel7/soundtest.py)
; SNDTEST A: AdLib suchen, ein Ton  D: 8 Bit mono, ein Block  S: SB16, 16 Bit
; stereo im Umlauf  L: Lautsprecher  M: MPU-401
    org 100h
    cpu 386
start:
    cld
    mov si, 81h
.a: lodsb
    cmp al, ' '
    je .a
    and al, 0DFh
    cmp al, 'A'
    je adlib
    cmp al, 'D'
    je dsp8
    cmp al, 'S'
    je sb16
    cmp al, 'L'
    je laut
    cmp al, 'M'
    je mpu
    int 20h

; --- AdLib: erkennen wie die Spiele, dann 1 s Kanal 0
adlib:
    mov ax, 6004h
    call opl
    mov ax, 8004h
    call opl
    mov dx, 388h
    in al, dx
    mov bl, al
    mov ax, 0FF02h
    call opl
    mov ax, 2104h
    call opl
    mov cx, 200
.w: in al, dx
    loop .w
    mov bh, al
    mov ax, 6004h
    call opl
    mov ax, 8004h
    call opl
    and bx, 0E0E0h
    mov si, mkein
    cmp bx, 0C000h
    jne meld
    mov si, adtab
.r: lodsw
    or ax, ax
    jz .s
    call opl
    jmp .r
.s: mov cx, 18
    call takte
    mov ax, 00B0h
    call opl
    mov si, madl
    jmp meld
opl:                            ; Register AL, Wert AH
    push dx
    push cx
    mov dx, 388h
    out dx, al
    mov cx, 6
.a: in al, dx
    loop .a
    inc dx
    mov al, ah
    out dx, al
    dec dx
    mov cx, 35
.b: in al, dx
    loop .b
    pop cx
    pop dx
    ret
adtab: db 01h,20h, 20h,21h, 40h,3Fh, 60h,0F0h, 80h,0Fh
       db 23h,21h, 43h,00h, 63h,0F0h, 83h,0Fh, 0C0h,01h
       db 0A0h,44h, 0B0h,32h, 0,0    ; 580 -> 440 Hz

; --- Sound Blaster
reset:
    mov dx, 226h
    mov al, 1
    out dx, al
    mov cx, 10
.a: in al, dx
    loop .a
    xor al, al
    out dx, al
    mov dx, 22Eh
    mov cx, 1000
.b: in al, dx
    test al, 80h
    jnz .c
    loop .b
.c: mov dx, 22Ah
    in al, dx
    cmp al, 0AAh
    mov si, mkein
    jne meld2
    ret
meld2: pop ax
    jmp meld
dsp:                            ; Byte AL an die DSP
    push dx
    push ax
    mov dx, 22Ch
.a: in al, dx
    test al, 80h
    jnz .a
    pop ax
    out dx, al
    pop dx
    ret
haken:                          ; IRQ 5
    mov ax, 3505h + 8
    int 21h
    mov [alt], bx
    mov [alt+2], es
    mov dx, isr
    mov ax, 2505h + 8
    int 21h
    in al, 21h
    and al, 0DFh
    out 21h, al
    push cs
    pop es
    ret
los:
    push ds
    lds dx, [alt]
    mov ax, 2505h + 8
    int 21h
    pop ds
    ret
isr:
    push ax
    push dx
    mov dx, 22Eh
    in al, dx
    inc dx
    in al, dx
    inc word [cs:nirq]
    mov al, 20h
    out 20h, al
    pop dx
    pop ax
    iret
puffer:                         ; ES:0 = Puffer an einer 64-KB-Grenze
    mov ax, cs
    add ax, 1FFFh
    and ax, 0F000h
    mov es, ax
    shr ax, 12
    mov [seite], al
    xor di, di
    ret

dsp8:
    call reset
    call haken
    call puffer
    mov cx, 22208
    xor bx, bx
.f: mov al, [sinus + bx]
    add al, 80h
    stosb
    inc bx
    and bx, 63
    loop .f
    mov al, 5
    out 0Ah, al
    out 0Ch, al
    mov al, 49h
    out 0Bh, al
    xor al, al
    out 02h, al
    out 02h, al
    mov al, (22208 - 1) & 255
    out 03h, al
    mov al, (22208 - 1) >> 8
    out 03h, al
    mov al, [seite]
    out 83h, al
    mov al, 1
    out 0Ah, al
    mov al, 0D1h
    call dsp
    mov al, 40h
    call dsp
    mov al, 211                 ; 1000000 / 45 = 22222 Hz
    call dsp
    mov al, 14h
    call dsp
    mov al, (22208 - 1) & 255
    call dsp
    mov al, (22208 - 1) >> 8
    call dsp
    mov bp, 1
    call warte
    mov si, msb8
    jmp ende

sb16:
    call reset
    call haken
    call puffer
    mov cx, 4096                ; 4096 Rahmen = 16 KB
    xor bx, bx
.f: xor al, al
    mov ah, [sinus + bx]
    stosw                       ; links Grundton
    push bx
    add bx, bx
    and bx, 63
    mov ah, [sinus + bx]
    pop bx
    stosw                       ; rechts Oktave
    inc bx
    and bx, 63
    loop .f
    mov al, 5
    out 0D4h, al
    out 0D8h, al
    mov al, 59h
    out 0D6h, al
    xor al, al
    out 0C4h, al
    out 0C4h, al
    mov al, (8192 - 1) & 255
    out 0C6h, al
    mov al, (8192 - 1) >> 8
    out 0C6h, al
    mov al, [seite]
    out 8Bh, al
    mov al, 1
    out 0D4h, al
    mov al, 41h
    call dsp
    mov al, 22050 >> 8
    call dsp
    mov al, 22050 & 255
    call dsp
    mov al, 0B6h                ; 16 Bit, Umlauf
    call dsp
    mov al, 30h                 ; stereo, mit Vorzeichen
    call dsp
    mov al, (4096 - 1) & 255    ; IRQ je halbem Puffer
    call dsp
    mov al, (4096 - 1) >> 8
    call dsp
    mov bp, 16                  ; 16 x 2048 Rahmen = 1,486 s
    call warte
    mov al, 0D5h
    call dsp
    mov si, msb16
    jmp ende
warte:                          ; bis BP Interrupts da sind; AX = Takte
    push es
    push word 40h
    pop es
    mov bx, [es:6Ch]
.a: hlt
    mov ax, [es:6Ch]
    sub ax, bx
    cmp ax, 100
    ja .z
    cmp [nirq], bp
    jb .a
.z: pop es
    mov [dauer], ax
    ret
ende:
    call los
    call text
    mov ax, [nirq]
    call zahl
    mov si, mtakt
    call text
    mov ax, [dauer]
    call zahl
    int 20h

laut:
    mov al, 0B6h
    out 43h, al
    mov ax, 1193
    out 42h, al
    mov al, ah
    out 42h, al
    in al, 61h
    or al, 3
    out 61h, al
    mov cx, 18
    call takte
    in al, 61h
    and al, 0FCh
    out 61h, al
    mov si, mlaut
    jmp meld

mpu:
    mov dx, 331h
    mov al, 0FFh
    out dx, al
    in al, dx
    test al, 80h
    mov si, mkein
    jnz meld
    dec dx
    in al, dx
    cmp al, 0FEh
    jne meld
    inc dx
    mov al, 3Fh
    out dx, al
    dec dx
    in al, dx
    mov si, mnote
    mov cx, 6
.a: lodsb
    out dx, al
    loop .a
    mov cx, 9
    call takte
    mov si, mmpu
meld:
    call text
    int 20h
takte:
    push es
    push word 40h
    pop es
.a: mov ax, [es:6Ch]
.b: hlt
    cmp ax, [es:6Ch]
    je .b
    loop .a
    pop es
    ret
text:
    lodsb
    or al, al
    jz .z
    int 29h
    jmp text
.z: ret
zahl:
    mov bx, 10
    xor cx, cx
.a: xor dx, dx
    div bx
    push dx
    inc cx
    or ax, ax
    jnz .a
.b: pop ax
    add al, '0'
    int 29h
    loop .b
    ret
mnote: db 0C0h, 0, 90h, 60, 100, 0FEh
mkein: db "keine da", 13, 10, 0
madl:  db "AdLib gut", 13, 10, 0
mlaut: db "Lautsprecher gut", 13, 10, 0
mmpu:  db "MPU-401 gut", 13, 10, 0
msb8:  db "SB 8 Bit, IRQ ", 0
msb16: db "SB16 stereo, IRQ ", 0
mtakt: db ", Takte ", 0
alt:   dd 0
nirq:  dw 0
dauer: dw 0
seite: db 0
sinus:                          ; Sinus, 64 Werte, 60 hoch
    db 0, 6, 12, 17, 23, 28, 33, 38, 42, 46, 50, 53, 55, 57, 59, 60
    db 60, 60, 59, 57, 55, 53, 50, 46, 42, 38, 33, 28, 23, 17, 12, 6
    db 0, -6, -12, -17, -23, -28, -33, -38, -42, -46, -50, -53, -55, -57, -59, -60
    db -60, -60, -59, -57, -55, -53, -50, -46, -42, -38, -33, -28, -23, -17, -12, -6
