; SPDX-License-Identifier: GPL-2.0-or-later
; GFXMESS.COM - Tempo der Grafik in der DOS-Box: wie viele Bilder in 3 Sekunden
; (nasm -f bin). 1: Modus 13h ganz fuellen; 2: Modus 12h, 80 Byte breite Balken
; mit Bitmaske (jeder Zugriff haelt an); 3: 12h, ganze Ebenen fuellen.
    org 100h
    cpu 386
    mov ax, 13h
    int 10h
    push word 0A000h
    pop es
    mov bp, a13
    call mess
    mov [n1], eax
    mov ax, 12h
    int 10h
    push word 0A000h
    pop es
    mov bp, a12
    call mess
    mov [n2], eax
    mov ax, 12h
    int 10h
    push word 0A000h
    pop es
    mov bp, a12b
    call mess
    mov [n3], eax
    mov ax, 3
    int 10h
    mov si, m1
    mov eax, [n1]
    call zeile
    mov si, m2
    mov eax, [n2]
    call zeile
    mov si, m3
    mov eax, [n3]
    call zeile
    int 20h

mess:                           ; EAX = Durchgaenge in 55 Takten
    push es
    push word 40h
    pop es
    mov ebx, [es:6Ch]
.w: cmp ebx, [es:6Ch]
    je .w
    mov ebx, [es:6Ch]
    add ebx, 55
    mov [ende], ebx
    pop es
    xor ebx, ebx
.l: call bp
    inc ebx
    push es
    push word 40h
    pop es
    mov ecx, [es:6Ch]
    pop es
    cmp ecx, [ende]
    jb .l
    mov eax, ebx
    ret
a13:
    xor di, di
    mov al, bl
    mov ah, al
    push ax
    push ax
    pop eax
    mov cx, 16000
    cld
    rep stosd
    ret
a12:                            ; 100 Bytes lesen und schreiben mit Maske
    mov dx, 3CEh
    mov ax, 3C08h
    out dx, ax
    xor di, di
    mov cx, 100
.b: mov al, [es:di]
    mov [es:di], bl
    add di, 80
    loop .b
    mov ax, 0FF08h
    out dx, ax
    ret
a12b:
    mov dx, 3C4h
    mov ax, 0F02h
    out dx, ax
    xor di, di
    mov al, bl
    mov ah, al
    push ax
    push ax
    pop eax
    mov cx, 9600
    cld
    rep stosd
    ret
zeile:                          ; Text SI, dann EAX dezimal
    push eax
.t: lodsb
    or al, al
    jz .z
    int 29h
    jmp .t
.z: pop eax
    mov ebx, 10
    xor cx, cx
.d: xor edx, edx
    div ebx
    push dx
    inc cx
    or eax, eax
    jnz .d
.a: pop ax
    add al, '0'
    int 29h
    loop .a
    mov al, 13
    int 29h
    mov al, 10
    int 29h
    ret
m1: db "13h, ganze Bilder in 3 s: ", 0
m2: db "12h, 100 Byte mit Bitmaske in 3 s: ", 0
m3: db "12h, ganze Bilder in alle Ebenen in 3 s: ", 0
ende: dd 0
n1: dd 0
n2: dd 0
n3: dd 0
