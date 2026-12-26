; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 7.x - UEFI-Lader: aus dem Long Mode in den flachen Protected Mode
;
; Der Lader kopiert dieses Stueck unter 1 MB und ruft es nach
; ExitBootServices mit RCX = struct jump (efi/loader.c, liegt gleich davor).
; Erst ohne Paging kopiert es den Kernel an seine Adressen: dort koennen
; bis dahin Tabellen der Firmware liegen. Laeuft an jeder Stelle.
        bits 64
J_GDT   equ 0                           ; Grenze und Basis fuer LGDT
J_STACK equ 16
J_ENTRY equ 20
J_BLOCK equ 24
J_COPY  equ 32                          ; je Ziel, Quelle, Byte, Nullen;
                                        ; Ende mit Ziel 0
section .text
        global jump_start, jump_end
jump_start:
        cli
        cld
        mov     ebx, ecx                ; unter 1 MB
        mov     esp, [rbx + J_STACK]
        lgdt    [rbx + J_GDT]
        lea     rax, [rel .pm]
        push    qword 0x08
        push    rax
        retfq
        bits 32
.pm:    mov     eax, 0x10
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     fs, ax
        mov     gs, ax
        mov     eax, cr0
        and     eax, 0x7FFAFFFF         ; PG, WP und AM aus
        mov     cr0, eax
        xor     eax, eax
        mov     cr3, eax
        mov     cr4, eax                ; PAE, LA57, PCID, OSFXSR ...
        mov     ecx, 0xC0000080         ; EFER: LME und NXE aus
        rdmsr
        and     eax, ~0x900
        wrmsr
        mov     ecx, 0x1B               ; lokaler APIC aus: der 8259A haengt
        rdmsr                           ; wieder direkt am Prozessor, wie nach
        and     eax, ~0xC00             ; dem Start vom BIOS
        wrmsr

        lea     ebp, [ebx + J_COPY]
.next:  mov     edi, [ebp]
        test    edi, edi
        jz      .los
        mov     esi, [ebp + 4]
        mov     ecx, [ebp + 8]
        rep     movsb
        mov     ecx, [ebp + 12]
        xor     eax, eax
        rep     stosb
        add     ebp, 16
        jmp     .next
.los:   mov     ecx, [ebx + J_ENTRY]
        mov     ebx, [ebx + J_BLOCK]
        mov     eax, 0x42375441         ; BOOT_MAGIC
        jmp     ecx
jump_end:
