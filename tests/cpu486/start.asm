; SPDX-License-Identifier: GPL-2.0-or-later
; Startdiskette fuer den 486-Test der GCC-Kette (docs/BUILD-32.md):
; Bootsektor laedt das Abbild nach 1000:0000, schaltet in den flachen
; Protected Mode und ruft main() in test.c. Nur ein Pruefprogramm, kein
; Teil des 7.x-Kernels. SECTS kommt vom Bauskript.
%ifdef BOOT
bits 16
org 7C00h
        cli
        xor ax, ax
        mov ds, ax
        mov ss, ax
        mov sp, 7C00h
        mov [drv], dl
        sti
        mov ax, 1000h
        mov es, ax
        mov si, 1               ; naechster Sektor (LBA)
        mov di, SECTS
rd:     mov ax, si              ; einzeln lesen: 18 Sektoren, 2 Koepfe
        xor dx, dx
        mov bx, 18
        div bx
        mov cl, dl
        inc cl                  ; Sektor
        mov dh, al
        and dh, 1               ; Kopf
        shr ax, 1
        mov ch, al              ; Zylinder
        mov dl, [drv]
        mov bp, 5
try:    mov ax, 0201h
        xor bx, bx
        push di
        int 13h
        pop di
        jnc ok
        xor ax, ax
        int 13h
        dec bp
        jnz try
        mov ax, 0E46h           ; "F": Lesefehler
        int 10h
        jmp $
ok:     mov ax, es
        add ax, 20h
        mov es, ax
        inc si
        dec di
        jnz rd
        mov dx, 3F2h            ; Motor aus
        mov al, 0Ch
        out dx, al
        cli
        in al, 92h              ; A20 (Port 92h, sonst Tastatur unnoetig:
        or al, 2                ; alles liegt unter 1 MB)
        and al, 0FEh
        out 92h, al
        lgdt [gdtr]
        mov eax, cr0
        or al, 1
        mov cr0, eax
        jmp dword 08h:10000h
drv     db 0
align 8
gdt     dq 0, 00CF9A000000FFFFh, 00CF92000000FFFFh
gdtr    dw 23
        dd gdt
        times 510-($-$$) db 0
        dw 0AA55h
%else
bits 32
global _start
extern main, ud_c, ud_skip, __bss_start, _end
section .text.start
_start: mov ax, 10h
        mov ds, ax
        mov es, ax
        mov ss, ax
        mov fs, ax
        mov gs, ax
        mov esp, 90000h
        cld
        mov edi, __bss_start
        mov ecx, _end
        sub ecx, edi
        xor eax, eax
        rep stosb
        mov eax, ud             ; IDT: nur Ausnahme 6 (ungueltiger Befehl)
        mov [idt+48], ax
        mov word [idt+50], 08h
        mov word [idt+52], 8E00h
        shr eax, 16
        mov [idt+54], ax
        lidt [idtr]
        mov eax, cr0            ; FPU an, NE an, EM/TS aus
        and eax, ~0Ch
        or eax, 22h
        mov cr0, eax
        fninit
        call main
halt:   cli
        hlt
        jmp halt
ud:     cmp dword [ud_skip], 0  ; probe(): dahinter weitermachen
        je .stop
        push eax
        mov eax, [ud_skip]
        mov [esp+4], eax
        mov dword [ud_skip], 0
        pop eax
        iretd
.stop:  push dword [esp]        ; EIP des Befehls
        call ud_c
        jmp halt
section .data
idtr:   dw 55
        dd idt
section .bss
align 8
idt:    resb 56
%endif
