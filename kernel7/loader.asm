; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 7.x - Startlader fuer BIOS-Rechner (docs/KERNEL7-START.md)
;
; Steht am Anfang von ATDOS.SYS. Die Bootsektoren der 6.x (boot.asm,
; hdboot.asm) laden die Datei unveraendert nach 1000:0000 und springen mit
; DL = Laufwerk hierher. Der Lader fragt das BIOS ab, solange es noch
; erreichbar ist, packt den angehaengten ELF-Kernel (mkpack.c) an seine
; physischen Adressen aus, ab 1 MB, und springt in den flachen Protected Mode (Paging aus),
; EAX = BOOT_MAGIC, EBX = Uebergabeblock (include/bootinfo.h).
;
; Alles, was der Kernel braucht, steht in diesem Block. Der UEFI-
; Lader (efi/) fuellt denselben Block und nimmt aus dieser Datei nur den
; Kernel und die Befehlszeile (Kopf ab Byte 4, struct sys_head).

BASE    equ 0x10000                     ; linear, 1000:0000

BI_MAGIC equ 0x42375441
BI_SIZE  equ 96
MAPMAX   equ 64                         ; Eintraege der Speicherkarte
%ifndef CMDLINE
%define CMDLINE ""
%endif

        org 0
        bits 16
        cpu 8086
        jmp     start
        times 4 - ($ - $$) db 0
        db "AT7L"                       ; struct sys_head
        dd kernel, kernel_end - kernel, cmdline
start:  cli
        cld
        mov     ax, cs
        mov     ds, ax
        mov     es, ax
        xor     bx, bx                  ; Stapel unter dem Bootsektor
        mov     ss, bx
        mov     sp, 0x7C00
        sti
        mov     [bi.drive], dl

; --- Prozessor: mindestens ein 486 ---------------------------------------
        pushf                           ; 8086/286: Bits 12-15 sind fest
        pop     ax
        and     ax, 0x0FFF
        push    ax
        popf
        pushf
        pop     ax
        and     ax, 0xF000
        cmp     ax, 0xF000
        je      .alt                    ; 8086/186: immer 1
        mov     ax, 0x7000
        push    ax
        popf
        pushf
        pop     ax
        test    ax, 0x7000
        jnz     .ab386                  ; 286 im Real Mode: immer 0
.alt:   mov     si, msg_cpu
        jmp     fatal
        cpu 486
.ab386: pushfd                          ; 386: AC (Bit 18) bleibt 0
        pop     eax
        mov     ecx, eax
        xor     eax, 1 << 18
        push    eax
        popfd
        pushfd
        pop     eax
        push    ecx
        popfd
        xor     eax, ecx
        test    eax, 1 << 18
        jz      .alt

        mov     eax, [ss:0x7C27]        ; Bootsektor: Seriennummer, damit der
        cmp     word [ss:0x7C16], 0     ; Kernel das Startlaufwerk erkennt
        jne     .fat16
        cmp     word [ss:0x7C36], 'CD'  ; cdboot.asm: Uhrzeit und Groesse
        jne     .hpfs
        xor     eax, [ss:0x7C1C]        ; der CD (iso_serial in iso9660.c)
        or      byte [bi.flags], 4      ; BOOT_F_CD
        jmp     .fat16
.hpfs:  cmp     word [ss:0x7C03], 'NT'  ; NTFS
        jne     .hpfs2
        mov     eax, [ss:0x7C48]
        jmp     .fat16
.hpfs2: cmp     word [ss:0x7C36], 'HP'  ; HPFS und ext2/ext3 haben ihre Nummer
        je      .fat16                  ; dort wie FAT16, aber wie FAT32 keine
        cmp     word [ss:0x7C36], 'EX'  ; Sektoren je FAT
        je      .fat16
.fat32: mov     eax, [ss:0x7C43]
.fat16: mov     [bi.serial], eax

; --- Bild: Textmodus 80 x 25 ---------------------------------------------
        mov     ax, 0x0003
        int     0x10

; --- Speicherkarte --------------------------------------------------------
        call    mem_map
        cmp     word [bi.mem_count], 0
        mov     si, msg_mem
        je      fatal

; --- A20 ------------------------------------------------------------------
        call    a20_on
        mov     si, msg_a20
        jc      fatal

        cmp     byte [bi.drive], 0x80   ; Diskettenmotor aus, das BIOS
        jae     .motor                  ; kommt nicht mehr dazu
        mov     dx, 0x3F2
        mov     al, 0x0C
        out     dx, al
.motor:
; --- Platten: Geometrie des BIOS, fuer die CHS-Felder von FDISK ----------
        mov     dl, 0x80
        mov     di, bi.bios
.geo:   push    dx
        push    di
        push    es
        mov     ah, 8
        xor     di, di
        int     0x13
        sti
        pop     es
        pop     di
        jc      .geo1
        mov     al, cl                  ; Sektoren je Spur
        and     al, 0x3F
        jz      .geo1
        mov     [di+3], al
        mov     [di+2], dh              ; letzter Kopf
        xchg    ch, cl                  ; CH = Bits 8-9 oben, CL = unten
        shr     ch, 6
        inc     cx                      ; Zylinder
        mov     [di], cx
.geo1:  pop     dx
        cld
        add     di, 4
        inc     dx
        cmp     dl, 0x84
        jb      .geo

; --- Protected Mode -------------------------------------------------------
        cli
        lgdt    [gdtr]
        mov     eax, cr0
        or      al, 1
        mov     cr0, eax
        jmp     dword 0x08:BASE + pm32

fatal:  lodsb
        test    al, al
        jz      .halt
        mov     ah, 0x0E
        mov     bx, 7
        int     0x10
        jmp     fatal
.halt:  hlt
        jmp     .halt

; --------------------------------------------------------------------------
; Speicherkarte nach map_buf, Anzahl nach bi.mem_count. E820h; fehlt es,
; aus INT 12h und E801h bzw. AH=88h zusammengesetzt. Fuer jeden Eintrag
; gilt der Aufbau von E820h (20 Byte).
mem_map:
        mov     ah, 0x88                ; KB ab 1 MB, 0 = keine Angabe
        int     0x15
        jnc     .e88
        xor     ax, ax
.e88:   mov     [ext88], ax

        xor     ebx, ebx
        mov     di, map_buf
.next:  mov     eax, 0xE820
        mov     edx, 0x534D4150         ; "SMAP"
        mov     ecx, 20
        int     0x15
        jc      .end
        cmp     eax, 0x534D4150
        jne     .end
        cmp     ecx, 20
        jb      .skip
        mov     eax, [di+8]             ; Laenge 0: weglassen
        or      eax, [di+12]
        jz      .skip
        inc     word [bi.mem_count]
        cmp     word [bi.mem_count], MAPMAX
        je      .end
        add     di, 20
.skip:  test    ebx, ebx
        jnz     .next
.end:   cmp     word [bi.mem_count], 0
        jne     cap

; ohne E820h: 0 bis INT 12h, dann ab 1 MB, dann ab 16 MB
        mov     di, map_buf
        int     0x12
        movzx   ecx, ax
        shl     ecx, 10
        xor     eax, eax
        call    .add
        mov     ax, 0xE801              ; AX/CX KB bis 16 MB, BX/DX 64-KB-
        xor     bx, bx                  ; Bloecke darueber
        xor     cx, cx
        xor     dx, dx
        int     0x15
        jc      .nur88
        test    ax, ax
        jnz     .ax
        mov     ax, cx
        mov     bx, dx
.ax:    test    ax, ax
        jnz     .e801
.nur88: mov     ax, [ext88]
        xor     bx, bx
.e801:  movzx   edx, bx
        movzx   ecx, ax
        shl     ecx, 10
        mov     eax, 0x100000
        call    .add
        mov     ecx, edx
        shl     ecx, 16
        mov     eax, 0x1000000
        call    .add
        jmp     cap
.add:   test    ecx, ecx                ; RAM ab EAX, ECX Byte
        jz      .ret
        mov     [di], eax
        mov     [di+8], ecx
        xor     eax, eax
        mov     [di+4], eax
        mov     [di+12], eax
        inc     ax
        mov     [di+16], eax            ; Art 1 = RAM
        add     di, 20
        inc     word [bi.mem_count]
.ret:   ret

; Lehre aus 6.x (kernel/start.asm, mem_cap): manche Award-BIOS nennen immer
; 14 MB ab 1 MB, auch wenn weniger steckt; AH=88h stimmt dort. Meldet die
; Karte ueber 16 MB nichts, endet der RAM daher spaetestens, wo AH=88h es
; sagt.
cap:    movzx   ebx, word [ext88]
        test    bx, bx
        jz      .ret
        shl     ebx, 10
        add     ebx, 0x100000
        mov     cx, [bi.mem_count]
        mov     si, map_buf
.hi:    cmp     dword [si+16], 1
        jne     .hn
        cmp     dword [si+4], 0
        jne     .ret
        cmp     dword [si+12], 0
        jne     .ret
        mov     eax, [si]
        add     eax, [si+8]
        jc      .ret
        cmp     eax, 0x1000000
        ja      .ret
.hn:    add     si, 20
        loop    .hi
        mov     cx, [bi.mem_count]
        mov     si, map_buf
.lo:    cmp     dword [si+16], 1
        jne     .ln
        mov     eax, ebx
        sub     eax, [si]
        jnc     .len
        xor     eax, eax
.len:   cmp     [si+8], eax
        jbe     .ln
        mov     [si+8], eax
.ln:    add     si, 20
        loop    .lo
.ret:   ret

; --------------------------------------------------------------------------
; A20 oeffnen: schon offen, BIOS, Port 92h, Tastaturcontroller. Nach jedem
; Versuch wird nachgemessen. CF = 1: alles vergeblich.
a20_on: call    a20_test
        jnc     .ret
        mov     ax, 0x2401
        int     0x15
        call    a20_test
        jnc     .ret
        in      al, 0x92                ; FFh = den Port gibt es nicht
        cmp     al, 0xFF
        je      .kbc
        or      al, 2
        and     al, 0xFE                ; Bit 0 waere ein Reset
        out     0x92, al
        call    a20_test
        jnc     .ret
.kbc:   cli
        call    kbc_wait
        mov     al, 0xD1
        out     0x64, al
        call    kbc_wait
        mov     al, 0xDF
        out     0x60, al
        call    kbc_wait
        sti
        call    a20_test
.ret:   ret

kbc_wait:
        xor     cx, cx                  ; mit Frist, nie endlos
.w:     in      al, 0x64
        test    al, 2
        loopnz  .w
        ret

; CF = 0, wenn 0000:0500 und FFFF:0510 verschiedene Zellen sind
a20_test:
        push    ds
        push    es
        xor     ax, ax
        mov     ds, ax
        dec     ax
        mov     es, ax
        mov     cx, 0x4000
        cli
.again: mov     al, [0x500]
        mov     ah, [es:0x510]
        mov     byte [0x500], 0
        mov     byte [es:0x510], 0xFF
        cmp     byte [0x500], 0xFF
        mov     [es:0x510], ah
        mov     [0x500], al
        jne     .open
        loop    .again
        stc
        jmp     .done
.open:  clc
.done:  sti                             ; laesst CF stehen
        pop     es
        pop     ds
        ret

; --------------------------------------------------------------------------
        bits 32
pm32:   mov     ax, 0x10
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     fs, ax
        mov     gs, ax
        mov     esp, 0x7C00

        mov     ebx, BASE + kernel      ; ELF-Kopf pruefen
        mov     esi, BASE + msg_elf
        cmp     dword [ebx], 0x464C457F
        jne     near fatal32
        cmp     dword [ebx+16], 0x00030002      ; ausfuehrbar, 386
        jne     near fatal32
        cmp     dword [ebx+36], 0x4B434150      ; "PACK", mkpack.c
        jne     near fatal32

        mov     edi, ebx                ; Programmkoepfe: erst messen
        add     edi, [ebx+28]
        movzx   ecx, word [ebx+44]
        or      eax, -1
        xor     edx, edx
.mess:  cmp     dword [edi], 1          ; PT_LOAD
        jne     .m2
        cmp     dword [edi+20], 0
        je      .m2
        cmp     eax, [edi+12]
        jbe     .m1
        mov     eax, [edi+12]
.m1:    mov     ebp, [edi+12]
        add     ebp, [edi+20]
        cmp     edx, ebp
        jae     .m2
        mov     edx, ebp
.m2:    add     edi, 32
        loop    .mess
        mov     [BASE + bi.kernel_lo], eax
        mov     [BASE + bi.kernel_hi], edx

        ; der ganze Bereich muss in einem Stueck RAM ab 1 MB liegen
        mov     esi, BASE + msg_ram
        cmp     eax, 0x100000
        jb      near fatal32
        movzx   ecx, word [BASE + bi.mem_count]
        mov     edi, BASE + map_buf
.ram:   cmp     dword [edi+16], 1
        jne     .r1
        cmp     dword [edi+4], 0
        jne     .r1
        cmp     [edi], eax
        ja      .r1
        cmp     dword [edi+12], 0
        jne     .copy
        mov     ebp, edx
        sub     ebp, [edi]
        cmp     ebp, [edi+8]
        jbe     .copy
.r1:    add     edi, 20
        loop    .ram
        jmp     fatal32

.copy:  mov     ebp, ebx
        add     ebp, [ebx+28]
        movzx   edx, word [ebx+44]
.seg:   cmp     dword [ebp], 1
        jne     .s1
        mov     edi, [ebp+12]           ; Dateiteil auspacken, Rest nullen
        cmp     dword [ebp+16], 0
        je      .null
        push    edx
        mov     esi, [ebp+4]
        add     esi, ebx
        call    unpack
        pop     edx
        sub     edi, [ebp+12]           ; stimmt die Laenge?
        cmp     edi, [ebp+16]
        mov     esi, BASE + msg_elf
        jne     near fatal32
        add     edi, [ebp+12]
.null:  mov     ecx, [ebp+20]
        sub     ecx, [ebp+16]
        xor     eax, eax
        rep     stosb
.s1:    add     ebp, 32
        dec     edx
        jnz     .seg

        mov     edi, BASE + bi          ; Summe ueber den Block wird 0
        mov     ecx, bi_end - bi
        mov     [edi+8], ecx
        shr     ecx, 2
        xor     eax, eax
.sum:   add     eax, [edi]
        add     edi, 4
        loop    .sum
        neg     eax
        mov     [BASE + bi.checksum], eax

        mov     ecx, [ebx+24]           ; Einsprung (physisch)
        mov     eax, BI_MAGIC
        mov     ebx, BASE + bi
        jmp     ecx

; Ein Segment auspacken: ESI = Quelle, EDI = Ziel, EBP = Programmkopf.
; Aufbau in mkpack.c. EDI = Ende, bei Fehlern irgendwo, nie hinter dem Segment.
unpack: mov     eax, esi
        add     eax, [ebp+28]
        mov     [BASE + pk_end], eax
        mov     eax, edi
        add     eax, [ebp+16]
        mov     [BASE + pk_lim], eax
.satz:  xor     eax, eax
        lodsb
        mov     edx, eax                ; unten: Laenge der Kopie - 4
        shr     eax, 4
        call    .len
        rep     movsb                   ; Literale
        cmp     esi, [BASE + pk_end]
        jae     .ret
        movzx   eax, word [esi]         ; Abstand
        add     esi, 2
        push    eax
        mov     eax, edx
        and     eax, 15
        call    .len
        pop     eax
        add     ecx, 4
        push    esi
        mov     esi, edi
        sub     esi, eax
        rep     movsb                   ; darf sich ueberlappen
        pop     esi
        jmp     .satz
.len:   cmp     al, 15                  ; EAX -> ECX, 15 = weitere Bytes
        jne     .l1
        xor     ecx, ecx
.l0:    mov     cl, [esi]
        inc     esi
        add     eax, ecx
        cmp     cl, 255
        je      .l0
.l1:    mov     ecx, [BASE + pk_lim]    ; nie ueber das Segment hinaus
        sub     ecx, edi
        cmp     ecx, eax
        jb      .bad
        mov     ecx, eax
.ret:   ret
.bad:   mov     esi, BASE + msg_elf

fatal32:                                ; ESI = Text
        mov     edi, 0xB8000 + 160 * 24
        mov     ah, 0x4F
.c:     lodsb
        test    al, al
        jz      .halt
        stosw
        jmp     .c
.halt:  hlt
        jmp     .halt

; --------------------------------------------------------------------------
msg_cpu db 13, 10, "AT-DOS 7 braucht mindestens einen 486.", 13, 10
        db "F", 0x81, "r den 386 gibt es AT-DOS 6, f", 0x81, "r den 286 AT-DOS 5.", 13, 10, 0
msg_mem db "Das BIOS nennt keinen Speicher.", 0
msg_a20 db "Die Adressleitung A20 l", 0x84, "sst sich nicht einschalten.", 0
msg_elf db "ATDOS.SYS: Der Kernel ist besch", 0x84, "digt.", 0
msg_ram db "Zu wenig Speicher ab 1 MB f", 0x81, "r den Kernel.", 0
ext88   dw 0
pk_end  dd 0                            ; Ende der Quelle und des Ziels
pk_lim  dd 0

        align 8
gdt     dq 0
        dq 0x00CF9A000000FFFF           ; 08h Code, 10h Daten: flach, 4 GB
        dq 0x00CF92000000FFFF
gdtr    dw $ - gdt - 1
        dd BASE + gdt

        align 16
bi:                                     ; struct bootinfo
.magic  dd BI_MAGIC
        dw 0x0104, BI_SIZE
        dd 0                            ; total_size
.checksum dd 0
.flags  dd 1                            ; BOOT_F_BIOS
.drive  dd 0
.kernel_lo dd 0
.kernel_hi dd 0
        dd map_buf - bi
.mem_count dw 0
        dw 20
        dd cmdline - bi
        dd 0xB8000, 0                   ; Bild: Text, 80 x 25
        dw 1, 16, 80, 25
        dd 160
        times 76 - ($ - bi) db 0
.serial dd 0
.bios   times 4 dd 0                    ; struct boot_geo
        times BI_SIZE - ($ - bi) db 0   ; bricht ab, wenn der Kopf nicht
        times ($ - bi) - BI_SIZE db 0   ; genau BI_SIZE lang ist
map_buf times MAPMAX * 20 db 0
cmdline db CMDLINE, 0
        align 4, db 0
bi_end:

        align 16, db 0
kernel: incbin "kernel.pak"
kernel_end:
