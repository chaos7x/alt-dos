; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 7.x - Eintritt in Ausnahmen und Interrupts, Rahmen siehe
; struct trapframe (hal_x86.h)
        bits 32
        cpu 486
        extern trap_dispatch, df_dispatch
        global trap_table, df_entry, seg_load, hal_switch

section .text
; Ausnahmen 0-31, dann IRQ 0-15 (30h-3Fh)
%assign n 0
%rep 48
%if n < 32
%assign v n
%else
%assign v n + 0x10
%endif
t%[n]:
%if n = 8 || (n >= 10 && n <= 14) || n = 17     ; CPU legt Fehlercode ab
%else
        push    byte 0
%endif
        push    dword v
        jmp     eintritt
%assign n n + 1
%endrep

        align 16
eintritt:
        pushad
        push    ds
        push    es
        push    fs
        push    gs
        mov     eax, 0x10
        mov     ds, ax
        mov     es, ax
        cld
        push    esp                     ; struct trapframe *
        call    trap_dispatch
        add     esp, 4
        pop     gs
        pop     fs
        pop     es
        pop     ds
        popad
        add     esp, 8
        iretd

; Doppelfehler: eigener Task mit eigenem Stapel, weil der normale Stapel
; der Grund sein kann. Der alte Stand steht im TSS davor.
df_entry:
        cld
        call    df_dispatch             ; kehrt nicht zurueck
        jmp     $

; void seg_load(gdtr *, idtr *) - Tabellen laden, alle Selektoren neu
seg_load:
        mov     eax, [esp+4]
        lgdt    [eax]
        mov     eax, [esp+8]
        lidt    [eax]
        jmp     0x08:.cs
.cs:    mov     eax, 0x10
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        xor     eax, eax
        mov     fs, ax
        mov     gs, ax
        ret

; void hal_switch(uint32_t *save_sp, uint32_t new_sp) - EAX, ECX, EDX darf
; ein Aufruf nach der C-Regel ohnehin zerstoeren. Aufbau des Stapels auch in
; hal_thread_init (cpu.c).
        align 16
hal_switch:
        mov     eax, [esp+4]
        mov     edx, [esp+8]
        push    ebp
        push    ebx
        push    esi
        push    edi
        mov     [eax], esp
        mov     esp, edx
        pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret

section .rodata
trap_table:
%assign n 0
%rep 48
        dd      t%[n]
%assign n n + 1
%endrep

section .note.GNU-stack noalloc noexec nowrite progbits
