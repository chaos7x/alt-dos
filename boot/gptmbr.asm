; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 6.7 - Startcode im Schutz-MBR einer GPT-Platte (CFDISK, DISKMAN,
; FDISK /MBR)
;
; Fuer Rechner mit BIOS: verschiebt sich nach 0000:0600, liest den GPT-Kopf
; (Sektor 1) und sucht in den Eintraegen die Partition mit dem Merkmal
; "Legacy BIOS Bootable" (Bit 2, UEFI-Spezifikation; dasselbe setzen
; sgdisk -A n:set:2 und parted legacy_boot). Deren ersten Sektor laedt er
; nach 0000:7C00 und springt hinein, mit DL = Laufwerk und DS:SI auf einem
; Tabelleneintrag wie im MBR (80h, Anfang, Groesse). Die Bootsektoren von
; AT-DOS brauchen nur DL und den Anfang aus ihrem BPB, sie laufen
; unveraendert.
;
; Gelesen wird wie in mbr.asm: CHS mit der Geometrie des BIOS, ab Zylinder
; 1024 oder ohne Geometrie per INT 13h/42h. 286-Code, 440 Byte (dahinter
; liegen Plattenkennung und Tabelle). Nur der vordere Kopf: ist er
; beschaedigt, repariert ihn CFDISK beim naechsten Schreiben. UEFI beachtet
; diesen Code nicht.

cpu 286
bits 16
org 0x0600

%include "gptoff.inc"

BUF     equ 0x7E00              ; Kopf und Eintraege

cur     equ 0x0800              ; Variablen hinter dem verschobenen MBR
spt     equ 0x0802
heads   equ 0x0804
drive   equ 0x0806
esize   equ 0x0808
tmpent  equ 0x0820              ; Eintrag wie im MBR, Anfang bei +8

        cli
        xor     ax, ax
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     sp, 0x7C00
        sti
        cld
        mov     si, sp
        mov     di, 0x0600
        mov     cx, 256
        rep     movsw
        jmp     0:main

main:   mov     [drive], dl
        push    es
        mov     ah, 0x08                ; Geometrie des BIOS
        int     0x13
        pop     es
        jnc     .geo
        xor     cx, cx
.geo:   and     cx, 0x3F                ; Sektoren je Spur, 0 = keine
        mov     [spt], cx
        mov     dl, dh
        xor     dh, dh
        inc     dx
        mov     [heads], dx

        mov     ax, 1                   ; GPT-Kopf
        cwd
        mov     bx, BUF
        call    rdsec
        mov     si, BUF
        mov     di, sig
        mov     cx, 4
        repe    cmpsw
        mov     si, msg_gpt
        jne     fail
        mov     ax, [BUF + GH_ENT]      ; erster Sektor der Eintraege
        mov     dx, [BUF + GH_ENT + 2]
        mov     cx, [BUF + GH_NUM]
        mov     bp, [BUF + GH_ESIZE]    ; 128, 256 oder 512 Byte
        mov     [esize], bp
        cmp     bp, 128
        jb      fail
.sec:   call    rdsec
        add     ax, 1
        adc     dx, 0
        mov     di, BUF
.ent:   jcxz    .none
        test    byte [di + GE_ATTR], GA_BOOT
        jnz     .found
        dec     cx
        add     di, [esize]
        cmp     di, BUF + 512
        jb      .ent
        jmp     .sec
.none:  mov     si, msg_noact
        jmp     fail
.far:   mov     si, msg_far
        jmp     fail

.found: lea     si, [di + GE_START]
        mov     di, tmpent
        mov     ax, 0x80                ; aktiv, CHS 0
        stosw
        mov     al, 0
        stosw
        mov     al, 0x07
        stosw
        mov     al, 0
        stosw
        movsw                           ; Anfang
        movsw
        lodsw
        or      ax, [si]
        jnz     .far                    ; ueber 2 TB: nicht erreichbar
        lodsw
        lodsw                           ; Groesse = Ende - Anfang + 1
        mov     dx, [si]
        sub     ax, [di - 4]
        sbb     dx, [di - 2]
        add     ax, 1
        adc     dx, 0
        stosw
        xchg    ax, dx
        stosw
        mov     ax, [di - 8]
        mov     dx, [di - 6]
        mov     bx, 0x7C00
        call    rdsec
        mov     si, msg_nosys
        cmp     word [bx + 0x1FE], 0xAA55
        jne     fail
        lea     si, [di - 16]
        mov     dl, [drive]
        jmp     0:0x7C00

fail:   lodsb
        test    al, al
        jz      .h
        mov     ah, 0x0E
        mov     bx, 0x0007
        int     0x10
        jmp     fail
.h:     hlt
        jmp     .h

; Sektor DX:AX nach ES:BX lesen; erhaelt alle Register, bei Fehler
; Meldung und Halt.
rdsec:  pusha
        mov     bp, sp                  ; [bp+8] BX, [bp+10] DX, [bp+14] AX
        mov     di, 4                   ; Versuche
.again: mov     cx, [spt]
        jcxz    .lba
        mov     ax, [bp + 10]
        xor     dx, dx
        div     cx
        mov     si, ax                  ; Quotient oben
        mov     ax, [bp + 14]
        div     cx                      ; AX = Spur unten, DX = Sektor - 1
        inc     dx
        mov     cx, dx                  ; CL = Sektor
        mov     dx, si
        cmp     dx, [heads]
        jae     .lba
        div     word [heads]            ; AX = Zylinder, DX = Kopf
        cmp     ax, 1024
        jae     .lba
        mov     ch, al
        shl     ah, 6
        or      cl, ah
        mov     dh, dl
        mov     bx, [bp + 8]
        mov     dl, [drive]
        mov     ax, 0x0201
        int     0x13
        jmp     .done
.lba:   push    word 0                  ; Disk Address Packet auf dem Stapel
        push    word 0
        push    word [bp + 10]
        push    word [bp + 14]
        push    es
        push    word [bp + 8]
        push    word 1
        push    word 16
        mov     si, sp
        mov     dl, [drive]
        mov     ah, 0x42  
        int     0x13
.done:  mov     sp, bp                  ; laesst das Carry-Flag stehen
        jnc     .ok
        xor     ax, ax
        mov     dl, [drive]
        int     0x13
        dec     di
        jnz     .again
        mov     si, msg_err
        jmp     fail
.ok:    popa
        ret

sig       db "EFI PART"
msg_gpt   db "GPT defekt", 0
msg_noact db "Nichts aktiv", 0
msg_far   db "Hinter 2 TB", 0
msg_err   db "Lesefehler", 0
msg_nosys db "Kein System", 0

        times 440-($-$$) db 0
