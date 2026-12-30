; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 7.x - Eintritt in Ausnahmen und Interrupts, Rahmen siehe
; struct trapframe (hal_x86.h)
        bits 32
        cpu 486
        extern trap_dispatch, df_dispatch
        global trap_table, df_entry, seg_load, hal_switch
        global trap_pop, trap_popa, trap_iret, trap_fpop, trap_fpopa, trap_firet
        extern fix_ptr, fix_lin
        global sys_entry, hal_enter_user, hal_ucopy, ucopy_end, ucopy_fault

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
%if n = 2 || (n >= 10 && n <= 13)
        jmp     eintritt_x
%else
        jmp     eintritt
%endif
%assign n n + 1
%endrep

; Kernelaufruf: derselbe Rahmen mit Vektor C0h
        align 16
sys_entry:
        push    byte 0
        push    dword 0xC0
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
        test    al, 1
        jnz     fixed
        mov     esp, eax                ; meist derselbe Rahmen
trap_pop:                               ; was hier scheitert: trap_back (cpu.c)
        pop     gs
        pop     fs
        pop     es
        pop     ds
trap_popa:
        popad
        add     esp, 8
trap_iret:
        iretd

; Ruecksprung auf einen 16-Bit-Stapel (esp_fix in cpu.c)
fixed:  dec     eax
        mov     esp, eax
trap_fpop:
        pop     gs
        pop     fs
        pop     es
        pop     ds
trap_fpopa:
        popad
        lss     esp, [cs:fix_ptr]
trap_firet:
        iretd

; Was genau dort noch dazwischenkommt (NMI, ein IRET, das nicht geht), findet den
; Stapel mit der anderen Basis vor
eintritt_x:
        push    eax
        mov     eax, ss
        cmp     eax, 0x40
        jne     .n
        mov     eax, esp
        sub     eax, [cs:fix_ptr]
        add     eax, [cs:fix_lin]
        push    dword 0x10
        pop     ss
        mov     esp, eax
.n:     pop     eax
        jmp     eintritt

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

; void hal_enter_user(uint32_t ip, uint32_t sp) - Interrupts sind aus. Alle
; Register leer: nichts vom Kernel sichtbar.
hal_enter_user:
        mov     ecx, [esp+4]
        mov     edx, [esp+8]
        mov     eax, 0x23
        push    eax                     ; SS
        push    edx                     ; ESP
        push    dword 0x202             ; Interrupts an, IOPL 0
        push    dword 0x1B              ; CS
        push    ecx                     ; EIP
        mov     ds, ax
        mov     es, ax
        xor     eax, eax
        mov     fs, ax
        mov     gs, ax
        xor     ebx, ebx
        xor     ecx, ecx
        xor     edx, edx
        xor     esi, esi
        xor     edi, edi
        xor     ebp, ebp
        iretd

; int hal_ucopy(void *d, const void *s, uint32_t n) - eine Seite kann Speicher
; des Programms sein. Hilft vm_fault nicht, setzt trap_dispatch (cpu.c) bei
; ucopy_fault fort: Ergebnis 1. Dazwischen liegt nichts auf dem Stapel.
hal_ucopy:
        push    esi
        push    edi
        mov     edi, [esp+12]
        mov     esi, [esp+16]
        mov     edx, [esp+20]
        xor     eax, eax
        mov     ecx, edx
        shr     ecx, 2
        rep movsd
        mov     ecx, edx
        and     ecx, 3
        rep movsb
ucopy_end:
        pop     edi
        pop     esi
        ret
ucopy_fault:
        mov     eax, 1
        jmp     ucopy_end

section .rodata
trap_table:
%assign n 0
%rep 48
        dd      t%[n]
%assign n n + 1
%endrep

section .note.GNU-stack noalloc noexec nowrite progbits
