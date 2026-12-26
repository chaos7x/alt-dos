; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 7.x - Einsprung vom Startlader (flach, Paging aus, Interrupts aus)
; EAX = BOOT_MAGIC, EBX = Uebergabeblock (physisch)
        bits 32
        cpu 486
KBASE   equ 0x80000000

        extern boot_pgdir, boot_pt, kmain
        global entry32

section .boot progbits alloc exec nowrite align=16
entry32:
        mov     ebp, eax                ; ohne Stapel: nur Register
        ; die ersten 4 MB einmal 1:1 und einmal ab KBASE; hal_map_ram
        ; setzt spaeter die Rechte und nimmt den unteren Teil heraus
        mov     edi, boot_pt - KBASE
        mov     eax, 3                  ; vorhanden, beschreibbar
        mov     ecx, 1024
.pt:    mov     [edi], eax
        add     edi, 4
        add     eax, 4096
        dec     ecx
        jnz     .pt
        mov     eax, boot_pt - KBASE + 3
        mov     edi, boot_pgdir - KBASE
        mov     [edi], eax
        mov     [edi + (KBASE >> 22) * 4], eax
        mov     cr3, edi
        mov     eax, cr0
        or      eax, 0x80000000
        mov     cr0, eax
        mov     ecx, .hoch
        jmp     ecx

section .text
.hoch:  mov     esp, stack_top
        ; Flags auf Anfang: die Pruefung auf den 486 im Lader laesst NT und
        ; IOPL gesetzt. Mit NT endet der erste IRET nach einem Threadwechsel
        ; im Interrupt mit Ausnahme 10 (die Flags wandern dabei mit).
        push    dword 2
        popfd
        push    ebx
        push    ebp
        push    dword 0                 ; keine Ruecksprungadresse
        xor     ebp, ebp
        jmp     kmain

section .stack nobits alloc noexec write align=4096
        resb    4096
stack_top:
        global  stack_top

section .note.GNU-stack noalloc noexec nowrite progbits
