; SPDX-License-Identifier: GPL-2.0-or-later
; INS/OUTS der DOS-Box an gefangenen Ports: V86, DPMI 16 Bit, DPMI 32 Bit.
; Ports 70h/71h (CMOS-Kopie der Box): OUTSW schreibt Index und Wert.
; Bauen: nasm -f bin insout.asm -o INSOUT.COM
; Aufruf: INSOUT [3] (3 = 32-Bit-Programm); Ausgabe je Teil "ok" oder "FEHLER".
        cpu 386
        org 100h
start:  cld
        mov si, tab
        mov dx, 70h
        mov cx, 8
        rep outsw                       ; V86
        call check
        mov dx, tv86
        call say
        mov ax, 1687h
        int 2Fh
        or ax, ax
        jnz ende
        mov [ent], di
        mov [ent+2], es
        mov ah, 4Ah                     ; eigener Block 64 KB
        push cs
        pop es
        mov bx, 1000h
        int 21h
        mov ah, 48h
        mov bx, si
        or bx, bx
        jz .n
        int 21h
        mov es, ax
.n:     mov ax, 0
        cmp byte [82h], '3'
        jne .k
        inc ax
        mov byte [is32], 1
.k:     call far [ent]
        jc ende
        ; ab hier PM, CS 16 Bit, DS = SS = Daten
        push ds
        pop es
        cld
        call clr
        mov si, tab
        xor ecx, ecx
        mov cx, 8
        mov dx, 70h
        rep outsw
        cmp si, tab + 16
        jne .f1
        or cx, cx
        jnz .f1
        call check
        jmp .a1
.f1:    stc
.a1:    mov dx, tpm1
        call say
        ; Vorsaetze: ES:, 32-Bit-Adresse, abwaerts
        call clr
        std
        mov esi, tab + 14
        mov ecx, 8
        mov dx, 70h
        db 67h, 26h, 0F3h, 6Fh
        cld
        cmp esi, tab - 2
        jne .f2
        call check
        jmp .a2
.f2:    stc
.a2:    mov dx, tpm2
        call say
        ; INSB: 200-mal dasselbe Register
        mov al, 45h
        out 70h, al
        mov di, buf
        mov cx, 200
        mov dx, 71h
        rep insb
        cmp di, buf + 200
        jne .f3
        mov di, buf
        mov cx, 200
        mov al, 5Ah
        repe scasb
        jne .f3
        cmp byte [di], 0
        jne .f3
        clc
        jmp .a3
.f3:    stc
.a3:    mov dx, tpm3
        call say
        ; 32-Bit-Codesegment (nur 32-Bit-Programm)
        cmp byte [is32], 0
        je ende
        call clr
        mov bx, cs
        mov ax, 000Ah
        int 31h
        jc f4
        mov bx, ax
        mov ch, 40h
        mov dx, cs
        lar dx, dx
        and dh, 60h
        mov cl, 9Ah
        or cl, dh
        mov ax, 0009h
        int 31h
        jc f4
        mov [far32+4], bx
        mov [far16+4], cs
        mov byte [okf], 1
        o32 jmp far [far32]
back:   cmp byte [okf], 2
        jne f4
        call check
        jmp a4
f4:    stc
a4:    mov dx, tpm4
        call say
ende:   mov ax, 4C00h
        int 21h

clr:    pusha                           ; Register 40h-47h auf 0
        mov bl, 40h
.l:     mov al, bl
        out 70h, al
        mov al, 0
        out 71h, al
        inc bl
        cmp bl, 48h
        jb .l
        popa
        ret
check:  pusha                           ; CF = 1: falsch
        mov si, tab
        mov cx, 8
.l:     lodsw
        out 70h, al
        in al, 71h
        cmp al, ah
        jne .bad
        loop .l
        popa
        clc
        ret
.bad:   popa
        stc
        ret
say:    pushf
        mov ah, 9
        push dx
        call puts
        pop dx
        mov dx, tok
        popf
        jnc .p
        mov dx, tbad
.p:     call puts
        ret
puts:   pusha
        mov si, dx
.l:     lodsb
        cmp al, '$'
        je .e
        mov dl, al
        mov ah, 2
        int 21h
        jmp .l
.e:     popa
        ret
        bits 32
c32:    mov esi, tab
        mov ecx, 8
        mov dx, 70h
        db 66h, 0F3h, 6Fh
        cmp esi, tab + 16
        jne .x
        mov byte [okf], 2
.x:     jmp far [far16]
        bits 16
ent     dw 0, 0
is32    db 0
okf     db 0
far32   dd c32
        dw 0
far16   dd back
        dw 0
tab     db 40h, 11h, 41h, 22h, 42h, 33h, 43h, 44h, 44h, 55h, 45h, 5Ah, 46h, 77h, 47h, 88h
tv86    db 'V86 REP OUTSW: $'
tpm1    db 'PM  REP OUTSW: $'
tpm2    db 'PM  ES: a32 DF: $'
tpm3    db 'PM  REP INSB: $'
tpm4    db 'PM  32-Bit-Code: $'
tok     db 'ok', 13, 10, '$'
tbad    db 'FEHLER', 13, 10, '$'
buf     times 201 db 0
