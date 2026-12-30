; SPDX-License-Identifier: GPL-2.0-or-later
; DPMI der DOS-Box: Parameter auf dem Stapel (0301h, CX Worte), verschachtelte
; Real-Mode-Callbacks (0303h), 32-Bit-Ports im Protected Mode, 0800h mit 256 MB.
; Bauen: nasm -f bin dpmitest.asm -o DPMITEST.COM
; Aufruf: DPMITEST [3] (3 = 32-Bit-Programm); je Pruefung "ok" oder "FEHLER".
        cpu 386
        org 100h
%macro I31 1
        mov ax, %1
        int 31h
%endmacro
%macro T 1                              ; CF = 1 falsch
        mov dx, %%t
        call say
        jmp %%e
%%t:    db %1, ': $'
%%e:
%endmacro
start:  cld
        mov ah, 4Ah
        mov bx, 1000h
        int 21h
        mov dx, 0CF8h                   ; Vergleichswert im V86-Modus
        mov eax, 80000000h
        out dx, eax
        mov dx, 0CFCh
        in eax, dx
        mov [pci], eax
        mov ax, 1687h
        int 2Fh
        or ax, ax
        jnz ende
        mov [ent], di
        mov [ent+2], es
        mov ah, 48h
        mov bx, si
        or bx, bx
        jz .n
        int 21h
        mov es, ax
.n:     xor ax, ax
        cmp byte [82h], '3'
        jne .k
        inc ax
        inc byte [is32]
.k:     mov [rmcs], cs
        call far [ent]
        jc ende
        push ds
        pop es
        mov [seld], ds
        movzx esp, sp
        ; ---- drei Worte, Stapel des Hosts
        mov word [regs+2Eh], 0
        mov word [regs+30h], 0
        call par
        T 'Parameter, Stapel des Hosts'
        mov word [regs+2Eh], stk + 512
        mov ax, [rmcs]
        mov [regs+30h], ax
        call par
        T 'Parameter, eigener Stapel'
        ; ---- Callback 1 ruft Real Mode, der ruft Callback 2
        mov si, cb1
        mov di, r1
        call mkcb
        jc .c
        mov [cba1], dx
        mov [cba1+2], cx
        mov si, cb2
        mov di, r2
        call mkcb
        jc .c
        mov [cba2], dx
        mov [cba2+2], cx
        mov ax, [cba1]
        mov [regs+2Ah], ax
        mov ax, [cba1+2]
        mov [regs+2Ch], ax
        mov word [regs+2Eh], stk + 512
        mov edi, regs
        xor cx, cx
        xor bx, bx
        I31 0301h
        jc .c
        cmp byte [good1], 1
        jne .cb
        cmp byte [good2], 1
        je .c
.cb:    stc
.c:     T 'verschachtelte Callbacks'
        ; ---- IN EAX,DX
        mov dx, 0CF8h
        mov eax, 80000000h
        out dx, eax
        mov dx, 0CFCh
        mov eax, 12345678h
        in eax, dx
        cmp eax, [pci]
        je .p
        stc
.p:     T 'IN EAX,DX (PCI)'
        mov dx, 2FCh                    ; leerer Port: FFFFFFFFh wie vorher
        mov eax, 12345678h
        in eax, dx
        shr eax, 16
        cmp ax, 1234h
        jne .q
        stc
.q:     T 'IN EAX,DX (sonst)'
        cmp byte [82h], '3'
        je .x
        cmp byte [82h], '1'
        je .x
        xor bx, bx                      ; alt: haengt
        mov bx, 0E000h
        xor cx, cx
        mov si, 1000h
        xor di, di
        I31 0800h
        cmc
        T '0800h mit 256 MB abgelehnt'
.x:     mov ax, 4C00h
        int 21h
ende:   mov ah, 9
        mov dx, kein
        int 21h
        mov ax, 4C01h
        int 21h
par:    mov word [regs+2Ah], rmp
        mov ax, [rmcs]
        mov [regs+2Ch], ax
        mov dword [w1], 0
        mov word [w1+4], 0
        push word 3333h
        push word 2222h
        push word 1111h
        mov edi, regs
        mov cx, 3
        xor bx, bx
        I31 0301h
        lea sp, [esp+6]
        jc .r
        cmp dword [w1], 22221111h
        jne .b
        cmp word [w1+4], 3333h
        je .r
.b:     stc
.r:     ret
; Real Mode, FAR: drei Worte hinter der Ruecksprungadresse
rmp:    push bp
        mov bp, sp
        mov eax, [bp+6]
        mov [cs:w1], eax
        mov ax, [bp+10]
        mov [cs:w1+4], ax
        pop bp
        retf
mkcb:   push ds
        push cs
        pop ds
        movzx esi, si
        movzx edi, di
        I31 0303h
        pop ds
        ret
; ---- Protected Mode: DS:SI Real-Mode-Stapel, ES:DI Struktur. ES zeigt
; auf unser Datensegment. Ende: CS:IP der Struktur = Ruecksprung (FAR)
%macro BACK 0
        mov ax, [esi]
        mov [es:edi+2Ah], ax
        mov ax, [esi+2]
        mov [es:edi+2Ch], ax
        add word [es:edi+2Eh], 4
        cmp byte [es:is32], 0
        jne %%d
        iret
%%d:    iretd
%endmacro
cb1:    pushad
        push ds
        push dword 0A5A5C3C3h
        push dword 5A5A3C3Ch
        mov ax, es
        mov ds, ax
        mov word [regs2+2Ah], rm2
        mov ax, [rmcs]
        mov [regs2+2Ch], ax
        mov [regs2+30h], ax
        mov word [regs2+2Eh], stk2 + 512
        mov edi, regs2
        xor cx, cx
        xor bx, bx
        I31 0301h
        pop eax
        pop ebx
        cmp eax, 5A5A3C3Ch
        jne .f
        cmp ebx, 0A5A5C3C3h
        jne .f
        mov byte [es:good1], 1
        pop ds
        popad
        BACK
.f:     mov ax, [es:seld]               ; Rahmen zerstoert: hier raus
        mov ds, ax
        mov ax, 0B800h
        mov dx, f2
        mov ah, 9
        int 21h
        mov ax, 4C02h
        int 21h
rm2:    call far [cs:cba2]
        retf
cb2:    pushad
        mov cx, 20
.l:     push dword 0EEEEEEEEh
        loop .l
        mov byte [es:good2], 1
        add sp, 80
        popad
        BACK
say:    pushf
        mov ah, 9
        int 21h
        popf
        mov dx, ok
        jnc .o
        mov dx, fe
.o:     mov ah, 9
        int 21h
        ret
ok:     db 'ok', 13, 10, '$'
fe:     db 'FEHLER', 13, 10, '$'
f2:     db 'verschachtelte Callbacks: FEHLER (Stapel ueberschrieben)', 13, 10, '$'
kein:   db 'kein DPMI', 13, 10, '$'
        align 4
pci     dd 0
ent     dd 0
cba1    dd 0
cba2    dd 0
w1      dd 0, 0
seld    dw 0
rmcs    dw 0
is32    db 0
good1   db 0
good2   db 0
        align 4
regs    times 34h db 0
regs2   times 34h db 0
r1      times 34h db 0
r2      times 34h db 0
stk     times 512 db 0
stk2    times 512 db 0
