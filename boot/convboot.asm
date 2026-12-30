; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 7.x - Marke im Bootsektor, waehrend CONVERT umschaltet (kernel7/conv/marke.h)
;
; Steht nur Sekunden da. Faellt dabei der Strom aus und der Rechner startet von diesem
; Laufwerk, macht dieses Programm fertig, was angefangen war: Es geht die Liste
; "Seite, Schattenseite" durch, kopiert, schreibt zuletzt den neuen Bootsektor und startet
; ihn. Dasselbe kann der Kernel beim Einhaengen (marke_run); beide duerfen beliebig oft von
; vorn beginnen. Gelesen wird per LBA (INT 13h/42h), ohne das BIOS dafuer per CHS.

cpu 386
bits 16
org 0x600

LISTE   equ 0x8000                      ; struct liste
SEITE   equ 0x9000

        jmp     short start
        nop
        db      "ATCONV  "
        times 16 - ($ - $$) db 0
phase   dd 0                            ; struct marke
pstart  dd 0
shift   dd 0
first   dd 0
zero    dd 0
sectors dd 0
sum     dd 0
drive   db 0
op      db 2                            ; 2 lesen, 3 schreiben
lba     db 0

start:
        cli
        xor     ax, ax
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     sp, 0x7C00
        sti
        cld
        mov     si, 0x7C00
        mov     di, 0x600
        mov     cx, 256
        rep movsw
        jmp     0:.here
.here:
        mov     [drive], dl
        mov     ah, 0x41
        mov     bx, 0x55AA
        int     0x13
        jc      .geo
        cmp     bx, 0xAA55
        jne     .geo
        and     cl, 1
        mov     [lba], cl
.geo:
        push    es
        mov     dl, [drive]
        mov     ah, 8
        int     0x13
        pop     es
        and     cx, 63
        mov     [spt], cx
        movzx   ax, dh
        inc     ax
        mov     [heads], ax

        cmp     dword [phase], 0
        jne     done
        mov     si, msg
        call    puts
        mov     eax, [first]
list:
        cmp     eax, -1
        je      last
        mov     bx, LISTE
        call    page
        mov     di, LISTE + 16
.next:
        cmp     word [LISTE + 8], 0
        je      .end
        dec     word [LISTE + 8]
        mov     bx, SEITE
        mov     eax, [di + 4]
        cmp     eax, -1
        je      .null
        call    page
        jmp     short .write
.null:
        push    di
        mov     di, bx
        xor     eax, eax
        mov     cx, 1024
        rep stosd
        pop     di
.write:
        mov     cx, 8
        mov     eax, [di]
        shl     eax, 3
        mov     edx, [sectors]
        sub     edx, eax
        cmp     edx, 8
        jae     .full
        mov     cx, dx                  ; die letzte Seite ist kuerzer
.full:
        call    write
        add     di, 8
        jmp     short .next
.end:
        mov     eax, [LISTE + 4]
        jmp     short list

last:   mov     eax, [zero]
        mov     bx, SEITE
        call    page
        xor     eax, eax
        inc     ax
        mov     cx, 7
        mov     bx, SEITE + 512
        call    write
        xor     eax, eax
        mov     cx, 1
        mov     bx, SEITE
        call    write
done:
        xor     eax, eax
        mov     cx, 1
        mov     bx, 0x7C00
        call    rw
        mov     dl, [drive]
        jmp     0:0x7C00

page:                                   ; Seite EAX nach BX
        shl     eax, 3
        mov     cx, 8
        jmp     short rw
write:
        mov     byte [op], 3
        call    rw
        mov     byte [op], 2
        ret

; CX Sektoren ab EAX (neuer Anfang = 0), Puffer BX
rw:
        pushad
        add     eax, [pstart]
        add     eax, [shift]
        cmp     byte [lba], 0
        je      .chs
        push    dword 0
        push    eax
        push    word 0
        push    bx
        push    cx
        push    word 16
        mov     si, sp
        mov     ah, [op]
        add     ah, 0x40
        mov     al, 0
        mov     dl, [drive]
        int     0x13
        lea     sp, [esp + 16]
        jc      error
        popad
        ret
.chs:
        push    cx
        push    eax
        xor     edx, edx
        movzx   ecx, word [spt]
        div     ecx
        inc     dx
        push    dx                      ; Sektor
        xor     edx, edx
        mov     cx, [heads]
        div     ecx
        pop     cx
        mov     dh, dl
        mov     ch, al
        shl     ah, 6
        or      cl, ah
        mov     dl, [drive]
        mov     ah, [op]
        mov     al, 1
        int     0x13
        jc      error
        pop     eax
        pop     cx
        inc     eax
        add     bx, 512
        loop    .chs
        popad
        ret

error:
        mov     si, msg_err
        call    puts
        xor     ax, ax
        int     0x16
        int     0x19
puts:
        lodsb
        test    al, al
        jz      .ret
        mov     ah, 0x0E
        mov     bx, 7
        int     0x10
        jmp     short puts
.ret:   ret

spt     dw 63
heads   dw 255
msg     db "CONVERT ...", 13, 10, 0
msg_err db "Plattenfehler", 13, 10, 0
        times 510 - ($ - $$) db 0
        dw 0xAA55
