; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 6.0 - Master Boot Record (Plattenabbild aus build.sh, FDISK /MBR)
;
; Klassischer Ablauf: nach 0000:0600 verschieben, aktive Partition suchen,
; deren ersten Sektor nach 0000:7C00 laden und mit DL = Laufwerk, DS:SI =
; Tabelleneintrag hineinspringen. Damit funktioniert auch ein MS-DOS-
; Bootsektor in einer anderen Partition.
;
; Der Sektor wird aus der Sektornummer (LBA in der Tabelle) und der
; Geometrie des BIOS (INT 13h/08h) berechnet, nicht aus dem CHS-Feld der
; Tabelle: FDISK schreibt dort die Geometrie des Controllers, an dem
; partitioniert wurde (IDE z. B. 16/63, Adaptec 64/32). Am anderen
; Controller zeigt dasselbe CHS auf einen anderen Sektor - "Kein
; Betriebssystem". Liefert das BIOS keine Geometrie, gilt das CHS-Feld;
; liegt der Zylinder ueber 1023, liest der MBR per INT 13h/42h (EDD,
; Sektornummer aus der Tabelle) - alte BIOS bleiben beim CHS-Weg.
;
; Logisches Laufwerk (12.12.2026, Kennzeichnung wie DR-DOS 7/PTS-DOS):
; ist der aktive Eintrag die erweiterte Partition (05h/0Fh), folgt der
; MBR der EBR-Kette (hoechstens 32 Glieder) und startet das erste
; logische Laufwerk, dessen EBR-Eintrag 80h traegt. DS:SI zeigt dann auf
; diesen Eintrag (im EBR bei 7E00h) mit absolutem Anfang. 286-Code, gilt
; auch fuer 5.x.

cpu 286
bits 16
org 0x0600

EBR     equ 0x7E00

; Variablen hinter dem verschobenen MBR ab 0800h (nicht im Sektor, kein Platz)
cur     equ 0x0800
spt     equ 0x0802
heads   equ 0x0804
chs_cx  equ 0x0806
chs_h   equ 0x0808
uselba  equ 0x0809
drive   equ 0x080A
tmpent  equ 0x0820              ; Hilfseintrag fuer den EBR, LBA bei +8:
ebr_lo  equ tmpent + 8          ; Sektor des gerade gelesenen EBR
ebr_hi  equ tmpent + 10

        cli
        xor     ax, ax
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     sp, 0x7C00
        sti
        cld
        mov     si, 0x7C00
        mov     di, 0x0600
        mov     cx, 256
        rep     movsw
        jmp     0:main

main:   mov     [drive], dl
        push    es
        mov     ah, 0x08                ; Geometrie des BIOS (einmal)
        int     0x13
        pop     es
        jnc     .geo
        xor     cx, cx
.geo:   and     cx, 0x3F                ; Sektoren je Spur, 0 = keine
        mov     [spt], cx
        jz      .nogeo
        mov     dl, dh
        xor     dh, dh
        inc     dx
        mov     [heads], dx
.nogeo: mov     si, table
        mov     cx, 4
.find:  test    byte [si], 0x80
        jnz     .found
        add     si, 16
        loop    .find
        mov     si, msg_noact
        jmp     fail
.found: mov     al, [si + 4]
        cmp     al, 0x05
        je      .ext
        cmp     al, 0x0F
        jne     .boot
.ext:   push    si                      ; Eintrag der erw. Partition
        mov     ax, [si + 8]            ; ihr Anfang = erstes Glied
        mov     dx, [si + 10]
        mov     bp, 32                  ; hoechstens 32 Glieder
.chain: call    rdsec_ebr               ; EBR (Sektor DX:AX) nach 7E00h
        mov     si, EBR + 0x1BE
        test    byte [si], 0x80
        jnz     .log
        mov     al, [si + 16 + 4]       ; naechstes Glied?
        cmp     al, 0x05
        je      .next
        cmp     al, 0x0F
        jne     .nolog
.next:  dec     bp
        jz      .nolog
        pop     bx                      ; Glied relativ zur erw. Partition
        push    bx
        mov     ax, [bx + 8]
        mov     dx, [bx + 10]
        add     ax, [si + 16 + 8]
        adc     dx, [si + 16 + 10]
        jmp     .chain
.log:   mov     ax, [ebr_lo]            ; absolut = EBR + relativ
        mov     dx, [ebr_hi]
        add     [si + 8], ax
        adc     [si + 10], dx
.boot:  mov     bx, 0x7C00
        call    rdsec                   ; DL = Laufwerk vom BIOS
        jmp     0:0x7C00
.nolog: mov     si, msg_noact
        jmp     fail

; EBR lesen: DX:AX = Sektor. Ohne BIOS-Geometrie gibt es fuer den EBR
; kein CHS aus einer Tabelle - dann nur LBA.
rdsec_ebr:
        mov     [ebr_lo], ax            ; = LBA des Hilfseintrags
        mov     [ebr_hi], dx
        mov     bx, EBR
        mov     si, tmpent
        ; weiter in rdsec

; Sektor des Eintrags SI (LBA bei +8) nach ES:BX lesen; kehrt mit SI
; und DL = Laufwerk zurueck, bei Fehler Meldung und Halt.
rdsec:  mov     [cur], si
        mov     byte [uselba], 0
        mov     al, [si + 1]            ; Rueckfall: CHS aus der Tabelle
        mov     [chs_h], al
        mov     ax, [si + 2]
        mov     [chs_cx], ax
        mov     cx, [spt]
        jcxz    .nogeo
        push    bx
        mov     bx, [si + 8]            ; LBA, untere 16 Bit
        mov     ax, [si + 10]           ;      obere 16 Bit
        xor     dx, dx
        div     cx
        xchg    ax, bx                  ; BX = Quotient oben
        div     cx                      ; AX = Spur unten, DX = Sektor - 1
        inc     dx
        mov     cx, dx                  ; CL = Sektor (1-63)
        mov     dx, bx                  ; DX:AX = Spur
        pop     bx
        cmp     dx, [heads]
        jae     .big                    ; Zylinder zu gross
        div     word [heads]            ; AX = Zylinder, DX = Kopf
        cmp     ax, 1024
        jae     .big
        mov     ch, al
        shl     ah, 6
        or      cl, ah
        mov     [chs_cx], cx
        mov     [chs_h], dl
        jmp     .read
.nogeo: cmp     si, tmpent              ; EBR ohne Geometrie: nur LBA
        jne     .read
.big:   inc     byte [uselba]           ; ueber Zylinder 1023: LBA
.read:  mov     di, 4                   ; Versuche
.again: cmp     byte [uselba], 0
        jne     .lba
        mov     dh, [chs_h]             ; Kopf
        mov     cx, [chs_cx]            ; Sektor/Zylinder
        mov     dl, [drive]
        mov     ax, 0x0201
        int     0x13
        jmp     .done
.lba:   push    word 0                  ; INT 13h/42h (EDD): Disk Address
        push    word 0                  ; Packet auf dem Stapel (SS = DS = 0)
        push    word [si + 10]
        push    word [si + 8]
        push    es
        push    bx
        push    word 1
        push    word 16
        mov     si, sp
        mov     dl, [drive]
        mov     ax, 0x4200              ; AL = 0
        int     0x13
        mov     bx, [si + 4]            ; Puffer aus dem Paket (BX sicher)
        lea     sp, [si + 16]
        mov     si, [cur]
.done:  jnc     .ok
        xor     ax, ax                  ; DL ist noch das Laufwerk
        int     0x13
        dec     di
        jnz     .again
        mov     si, msg_err
        jmp     fail
.ok:    cmp     word [bx + 0x1FE], 0xAA55
        mov     si, msg_nosys
        jne     fail
        mov     si, [cur]
        ret

fail:   lodsb
        test    al, al
        jz      .h
        mov     ah, 0x0E
        mov     bx, 0x0007
        int     0x10
        jmp     fail
.h:     hlt
        jmp     .h

msg_noact db "Keine aktive Partition", 0
msg_err   db "Lesefehler", 0
msg_nosys db "Kein System", 0


        times 440-($-$$) db 0   ; 440: Kennung der Platte (Windows NT)
        times 0x1BE-($-$$) db 0
table:  times 64 db 0
        dw 0xAA55
