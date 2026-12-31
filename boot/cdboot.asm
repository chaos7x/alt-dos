; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 6.6 - Startblock der Setup-CD (El Torito ohne Emulation, wie NT)
;
; Das BIOS laedt die ersten 4 virtuellen Sektoren (2 KB, Boot-Katalog der
; CD, tools/mkiso.py) nach 0000:7C00, DL = Laufwerk der CD (meist E0h).
; Das BIOS des Adaptec AHA-1542CF (2.11) uebergibt in DL aber 06h, die CD
; ist dort 80h bzw. hinter den Platten 81h - cd_find prueft DL und sucht.
; Ohne Diskettenabbild: der Kernel liest die CD spaeter mit IDE.SYS (oder
; einem SCSI-/AHCI-Treiber) und ISO9660.IFS, so wie Windows NT/2000.
;
; Ablauf:
; 1. sich nach 0000:B000 verlegen (wie der HPFS-Bootblock; B000h-FFFFh
;    gibt der Kernel erst nach CONFIG.SYS frei);
; 2. startfaehige Festplatte (80h: MBR mit aktiver Partition, deren erster
;    Sektor mit 55AAh endet, beide mit Code am Anfang)? Dann wie NT: "Taste druecken, um von CD zu
;    starten" - ohne Taste nach 5 s den MBR der Platte starten. Eine
;    frisch partitionierte, noch leere Platte (SETUP nach FDISK) startet
;    so ohne Rueckfrage wieder von der CD;
; 3. Primary Volume Descriptor lesen, bei 0000:7C00 einen Ersatz-BPB
;    ablegen: "CD" bei Byte 54 (Kennung fuer kernel/preload.c),
;    Byte 28 = PVD-Byte 821 (Uhrzeit der Erstellung "HHMM"), Byte 39 =
;    PVD-Byte 80 (Groesse in Bloecken) - daran erkennt find_boot_vol die
;    Start-CD unter den CD-Laufwerken wieder;
; 4. ATDOS.SYS (Stamm) nach 1000:0000 laden, mit DL = Laufwerk hinein.
;
; Micro-FSD fuer den Vorlader (kernel/preload.c, Real Mode) ueber die
; Tabelle bei 0000:B200 wie beim HPFS-Bootblock:
;   B200h  "MUFS"
;   B204h  dw mu_open: DX:AX -> Name in Verzeichnisform ("IDE     SYS"),
;             -> DX:AX = Groesse, FFFFFFFFh = nicht gefunden
;   B206h  dw mu_read: AX = Zielsegment -> AX = 0 ok
; Gesucht wird im Stamm, in \DOS\SYSTEM und in \DOS (ISO-9660-Namen der
; Stufe 1, ";1" und Gross/Klein zaehlen nicht). Dateien auf einer CD
; liegen am Stueck (ein Extent) - Lesen ist nur ein Zaehlen der Bloecke.
;
; Lesen nur per INT 13h/42h (2048-Byte-Bloecke, so verlangt es El Torito
; fuer CDs ohne Emulation), ein Block je Aufruf. Nur 286-Befehle (5.x).
; Eigener Code; Aufbau nach ECMA-119 und der El-Torito-Spezifikation
; (Phoenix/IBM 1995).

%include "atver.inc"             ; ATDOS_VER (aus VERSION)
cpu 286
bits 16
org 0xB000

KSEG    equ 0x1000
DIRBUF  equ 0xD000              ; Verzeichnisblock / PVD (2 KB)
BOUNCE  equ 0xE000              ; letzter, angebrochener Block; MBR
STACK   equ 0xF000
BPB     equ 0x7C00              ; Ersatz-BPB fuer den Kernel

start:
        cli
        xor     ax, ax
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     sp, STACK
        sti
        cld
        mov     si, 0x7C00              ; 2 KB nach B000h verlegen (das
        mov     di, 0xB000              ; BIOS kann CS = 07C0h liefern -
        mov     cx, 1024                ; bis hier nichts Absolutes)
        rep     movsw
        jmp     0:reloc

; ---- Laufwerk der CD pruefen ([drive] aus DL), sonst ab 80h suchen --------
; Steht hier, weil hinten im Startblock kaum noch Platz ist. Zwei Versuche
; mit DL: der erste Zugriff nach einem Wechsel darf scheitern.
cd_find:
        mov     dl, [drive]
        call    cd_try
        je      .r
        call    cd_try
        je      .r
        mov     dl, 0x80
.n:     call    cd_try
        je      .ok
        inc     dl
        jnz     .n
        ret                             ; nichts gefunden: readblk meldet es
.ok:    mov     [drive], dl
.r:     ret

; Block 16 von Laufwerk DL -> ZF = 1: ISO 9660 ("CD001"); erhaelt DL
; (eine Platte liefert hier 512 Byte aus Sektor 16, die Kennung fehlt)
cd_try: push    dx
        mov     word [DIRBUF + 1], 0
        mov     word [dap + 2], 1
        mov     word [dap + 4], DIRBUF
        mov     word [dap + 6], 0
        mov     word [dap + 8], 16
        mov     word [dap + 10], 0
        mov     si, dap
        mov     ah, 0x42
        int     0x13
        pop     dx
        cmp     word [DIRBUF + 1], 'CD'
        jne     .r
        cmp     word [DIRBUF + 3], '00'
.r:     ret

        times 0x200-($-$$) db 0

; ---- B200h: Tabelle des Micro-FSD -----------------------------------------
        db      "MUFS"
        dw      mu_open
        dw      mu_read

reloc:
        mov     [drive], dl
        call    hd_check
        call    cd_find                 ; DL kann falsch sein (AHA-1542CF)
        mov     si, msg_load
        call    puts
        mov     ax, 16                  ; Datentraegerbeschreibungen ab 16
        xor     dx, dx
.vd:    xor     bx, bx
        mov     es, bx
        mov     bx, DIRBUF
        call    readblk
        cmp     word [DIRBUF + 1], 'CD'
        jne     bad
        cmp     byte [DIRBUF], 1        ; Primary Volume Descriptor
        je      .pvd
        cmp     byte [DIRBUF], 0xFF     ; Ende der Liste
        je      bad
        inc     ax
        cmp     ax, 32
        jb      .vd
        jmp     bad
.pvd:   mov     ax, [DIRBUF + 156 + 2]  ; Stammverzeichnis: Extent, Laenge
        mov     [rootlba], ax
        mov     ax, [DIRBUF + 156 + 4]
        mov     [rootlba + 2], ax
        mov     ax, [DIRBUF + 156 + 10]
        mov     [rootsz], ax
        mov     ax, [DIRBUF + 156 + 12]
        mov     [rootsz + 2], ax
        mov     di, BPB                 ; Ersatz-BPB (64 Byte)
        mov     cx, 32
        xor     ax, ax
        rep     stosw
        mov     ax, [DIRBUF + 821]
        mov     [BPB + 28], ax
        mov     ax, [DIRBUF + 823]
        mov     [BPB + 30], ax
        mov     ax, [DIRBUF + 80]
        mov     [BPB + 39], ax
        mov     ax, [DIRBUF + 82]
        mov     [BPB + 41], ax
        mov     word [BPB + 54], 'CD'
        mov     si, kname
        mov     di, nm83
        mov     cx, 11
        rep     movsb
        call    open83
        jnc     .ok
        mov     si, msg_nokrn
        jmp     fail
.ok:    mov     word [tseg], KSEG
        call    loadfile
        mov     dl, [drive]
        jmp     KSEG:0

; ---- Festplatte startfaehig? Dann wie NT nachfragen ------------------------
hd_check:
        xor     ax, ax
        mov     es, ax
        mov     ax, 0x0201              ; MBR von 80h
        mov     cx, 1
        mov     dx, 0x0080
        mov     bx, BOUNCE
        int     0x13
        jc      .no
        cmp     word [BOUNCE + 510], 0xAA55
        jne     .no
        cmp     word [BOUNCE], 0        ; Tabelle ohne Startcode (sfdisk):
        je      .no                     ; der Sprung liefe in Nullen
        mov     si, BOUNCE + 446
        mov     cx, 4
.p:     cmp     byte [si], 0x80
        je      .act
        add     si, 16
        loop    .p
        jmp     .no
.act:   mov     ax, 0x4100              ; EDD? Dann Startsektor per LBA
        mov     bx, 0x55AA
        mov     dl, 0x80
        int     0x13
        jc      .chs
        cmp     bx, 0xAA55
        jne     .chs
        test    cl, 1
        jz      .chs
        mov     ax, [si + 8]
        mov     dx, [si + 10]
        mov     word [dap + 2], 1
        mov     word [dap + 4], BOUNCE + 512
        mov     word [dap + 6], 0
        mov     [dap + 8], ax
        mov     [dap + 10], dx
        push    si
        mov     si, dap
        mov     ah, 0x42
        mov     dl, 0x80
        int     0x13
        pop     si
        jc      .chs
        cmp     word [BOUNCE + 512 + 510], 0xAA55
        je      .ask                    ; sonst noch per CHS: das Award-BIOS
                                        ; des P3B-F liefert bei einer Tabelle
                                        ; mit 16 Koepfen per LBA nur Nullen
.chs:   mov     dh, [si + 1]            ; CHS aus dem Partitionseintrag
        mov     cx, [si + 2]
        mov     dl, 0x80
        mov     ax, 0x0201
        mov     bx, BOUNCE + 512
        int     0x13
.rd:    jc      .no
        cmp     word [BOUNCE + 512 + 510], 0xAA55
        jne     .no
.ask:   cmp     word [BOUNCE + 512], 0  ; Partition ohne Startcode
        je      .no
        mov     si, msg_key
        call    puts
        call    kbc_ff                  ; sonst schweigt die USB-Tastatur
        mov     bx, [0x46C]             ; BIOS-Takt, 18,2 je Sekunde
        mov     di, bx
.w:     mov     ah, 1
        int     0x16
        jnz     .key
        mov     ax, [0x46C]
        cmp     ax, di                  ; je Sekunde ein Punkt
        je      .w
        mov     di, ax
        sub     ax, bx
        cmp     ax, 91
        jae     .hd
        test    al, 15
        jnz     .w
        mov     al, '.'
        mov     ah, 0x0E
        push    bx
        mov     bx, 0x0007
        int     0x10
        pop     bx
        jmp     .w
.hd:    mov     si, msg_crlf            ; Platte starten: MBR nach 7C00h
        call    puts
        mov     si, BOUNCE
        mov     di, 0x7C00
        mov     cx, 256
        rep     movsw
        mov     dl, 0x80
        jmp     0:0x7C00
.key:   xor     ah, ah
        int     0x16
        mov     si, msg_crlf
        call    puts
.no:    xor     ax, ax
        mov     es, ax
        ret

; ---- A20-Folge am Tastaturcontroller abschliessen --------------------------
; USB-Tastatur ueber das BIOS (LEGSUP des UHCI-Controllers): schaltet das
; BIOS A20 ueber 64h <- D1h, 60h <- Wert, laesst der Chip die Folge durch
; und meldet bis zu ihrem Ende (64h <- FFh) kein USB-Ereignis mehr (UHCI
; Design Guide 1.1, 5.2.1, PSS). Das Award-BIOS des P3B-F laesst sie offen:
; INT 16h sah dann keine Taste. FFh ist fuer den 8042 ein Leerbefehl.
;
; Kam in dieser Zeit schon ein USB-Ereignis (Taste, Maus, SCSI-BIOS braucht
; lange), steht die Meldung noch an, und der Chip loest beim Ende der Folge
; keinen neuen SMI aus - auch dann schweigt die Tastatur. Deshalb danach bei
; jedem UHCI-Controller USBSMIEN (C0h Bit 4) einmal aus und wieder an, wenn
; das BIOS es gesetzt hat: das meldet das Ereignis neu, das BIOS holt es ab.
kbc_ff:
        xor     cx, cx
.w:     in      al, 0x64                ; Eingangspuffer leer? (begrenzt)
        test    al, 2
        loopnz  .w
        jnz     .pci
        mov     al, 0xFF
        out     0x64, al
.pci:   mov     ax, 0xB101              ; PCI-BIOS? Dann ist es kein 286
        int     0x1A
        jc      .r
        cmp     dx, 'PC'
        jne     .r
cpu 386
        xor     si, si
.dev:   mov     ecx, 0x0C0300           ; naechster UHCI-Controller -> BX
        mov     ax, 0xB103
        int     0x1A
        jc      .r
        mov     di, 0xC0                ; LEGSUP
        mov     ax, 0xB108
        int     0x1A
        jc      .nx
        test    cl, 0x10
        jz      .nx
        push    cx
        and     cl, ~0x10
        mov     ax, 0xB10B
        int     0x1A
        pop     cx
        mov     ax, 0xB10B
        int     0x1A
.nx:    inc     si
        cmp     si, 8
        jb      .dev
cpu 286
.r:     ret

; ---- einen Block (2048 Byte) lesen: DX:AX = Block, ES:BX = Ziel ----------
readblk:
        pusha
        mov     [dap + 8], ax
        mov     [dap + 10], dx
        mov     [dap + 4], bx
        mov     [dap + 6], es
        mov     di, 4                   ; Versuche
.again: mov     word [dap + 2], 1
        mov     si, dap
        mov     dl, [drive]
        mov     ah, 0x42
        int     0x13
        jnc     .ok
        xor     ax, ax
        mov     dl, [drive]
        int     0x13
        dec     di
        jnz     .again
        mov     si, msg_err
        jmp     ioerr
.ok:    popa
        ret

; Fehler: im Micro-FSD -1 zurueck, beim Start Meldung und Halt
bad:    mov     si, msg_bad
ioerr:  cmp     byte [in_mu], 0
        je      fail
        mov     ax, 0xFFFF
        mov     dx, ax
        jmp     mu_exit

fail:   call    puts
.h:     hlt
        jmp     .h

puts:   pusha
.l:     lodsb
        test    al, al
        jz      .done
        mov     ah, 0x0E
        mov     bx, 0x0007
        int     0x10
        jmp     .l
.done:  popa
        ret

; ---- Einsprung vom Vorlader (fern, Watcom-Register) ----------------------
mu_open:                                ; DX:AX -> Name (11 Byte)
        push    ds
        push    es
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        mov     si, ax
        mov     ds, dx
        xor     ax, ax
        mov     es, ax
        mov     di, nm83
        mov     cx, 11
        cld
        rep     movsb
        mov     ds, ax
        mov     byte [mode], 0
        call    mu_enter
        call    open83
        jnc     mu_exit                 ; DX:AX = Groesse
        mov     ax, 0xFFFF
        mov     dx, ax
        jmp     mu_exit

mu_read:                                ; AX = Zielsegment
        push    ds
        push    es
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        xor     bx, bx
        mov     ds, bx
        mov     es, bx
        cld
        mov     [tseg], ax
        mov     byte [mode], 1
        call    mu_enter
        call    loadfile
        xor     ax, ax
        jmp     mu_exit

; eigenen Stapel nehmen (Ruecksprung bleibt auf dem neuen Stapel)
mu_enter:
        pop     bx                      ; Ruecksprung
        mov     [mu_ss], ss
        mov     [mu_sp], sp
        cli
        xor     cx, cx
        mov     ss, cx
        mov     sp, STACK
        sti
        mov     byte [in_mu], 1
        jmp     bx

mu_exit:                                ; AX/DX = Ergebnis, DS = 0
        mov     [res], ax
        mov     [res2], dx
        cli
        mov     ss, [mu_ss]
        mov     sp, [mu_sp]
        sti
        mov     byte [in_mu], 0
        pop     bp
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        pop     es
        pop     ds
        mov     ax, [cs:res]
        cmp     byte [cs:mode], 0
        jne     .r
        mov     dx, [cs:res2]
.r:     retf

; ---- Datei suchen ----------------------------------------------------------
; nm83 ("IDE     SYS") im Stamm, in \DOS\SYSTEM und in \DOS suchen
; -> CF = 0: DX:AX = Groesse, curlba/cursz gesetzt
open83:
        mov     ax, [rootlba]
        mov     dx, [rootlba + 2]
        mov     cx, [rootsz]
        mov     word [key], nm83
        mov     byte [want], 0
        call    lookup
        jnc     .found
        mov     ax, [rootlba]           ; \DOS
        mov     dx, [rootlba + 2]
        mov     cx, [rootsz]
        mov     word [key], kdos
        mov     byte [want], 2
        call    lookup
        jc      .ret
        mov     ax, [curlba]
        mov     dx, [curlba + 2]
        mov     cx, [cursz]
        mov     [doslba], ax
        mov     [doslba + 2], dx
        mov     [dossz], cx
        mov     word [key], ksys        ; \DOS\SYSTEM
        call    lookup
        jc      .dos
        mov     ax, [curlba]
        mov     dx, [curlba + 2]
        mov     cx, [cursz]
        mov     word [key], nm83
        mov     byte [want], 0
        call    lookup
        jnc     .found
.dos:   mov     ax, [doslba]
        mov     dx, [doslba + 2]
        mov     cx, [dossz]
        mov     word [key], nm83
        mov     byte [want], 0
        call    lookup
        jc      .ret
.found: mov     ax, [cursz]
        mov     dx, [cursz + 2]
        clc
.ret:   ret

; Verzeichnis ab Block DX:AX, CX = Laenge (Verzeichnisse unter 64 KB)
; nach [key] (11 Byte) durchsuchen, [want] = 2 Verzeichnis / 0 Datei
; -> CF = 0: curlba, cursz
lookup:
        add     cx, 2047
        rcr     cx, 1                   ; Bloecke = (Laenge + 2047) / 2048,
        shr     cx, 10                  ; Uebertrag beim Runden mitnehmen
.blk:   jcxz    .no
        xor     bx, bx
        mov     es, bx
        mov     bx, DIRBUF
        call    readblk
        mov     si, DIRBUF
.rec:   cmp     si, DIRBUF + 2048 - 33
        jae     .next
        mov     bl, [si]
        test    bl, bl
        jz      .next                   ; Rest des Blocks leer
        mov     bh, [si + 25]
        and     bh, 2
        cmp     bh, [want]
        jne     .skip
        call    iso83
        push    si
        push    cx
        mov     si, iname
        mov     di, [key]
        mov     cx, 11
        repe    cmpsb
        pop     cx
        pop     si
        jne     .skip
        mov     ax, [si + 2]
        mov     [curlba], ax
        mov     ax, [si + 4]
        mov     [curlba + 2], ax
        mov     ax, [si + 10]
        mov     [cursz], ax
        mov     ax, [si + 12]
        mov     [cursz + 2], ax
        clc
        ret
.skip:  xor     bh, bh
        add     si, bx
        jmp     .rec
.next:  add     ax, 1
        adc     dx, 0
        dec     cx
        jmp     .blk
.no:    stc
        ret

; Name des Eintrags bei SI ("IDE.SYS;1") -> iname ("IDE     SYS");
; was nicht in 8.3 passt, bekommt ein '?' (passt dann zu keinem Schluessel)
iso83:
        pusha
        xor     ax, ax
        mov     es, ax
        mov     di, iname
        mov     cx, 11
        mov     al, ' '
        rep     stosb
        mov     cl, [si + 32]           ; Laenge des Namens
        add     si, 33
        mov     di, iname
        mov     dx, iname + 8           ; Ende des Teils
.c:     jcxz    .e
        lodsb
        dec     cx
        cmp     al, ';'
        je      .e
        cmp     al, '.'
        jne     .ch
        mov     di, iname + 8
        mov     dx, iname + 11
        jmp     .c
.ch:    cmp     al, 'a'
        jb      .st
        cmp     al, 'z'
        ja      .st
        sub     al, 32
.st:    cmp     di, dx
        jae     .bad
        cmp     al, 2                   ; "." und ".." (00h/01h)
        jb      .bad
        stosb
        jmp     .c
.bad:   mov     byte [iname], '?'
.e:     popa
        ret

; Datei (curlba, cursz) nach tseg:0 lesen; der letzte Teilblock ueber BOUNCE
loadfile:
        mov     ax, [cursz]
        mov     [left], ax
        mov     ax, [cursz + 2]
        mov     [left + 2], ax
        mov     ax, [curlba]
        mov     dx, [curlba + 2]
.blk:   cmp     word [left + 2], 0
        jne     .full
        cmp     word [left], 2048
        jb      .tail
.full:  mov     bx, [tseg]
        mov     es, bx
        xor     bx, bx
        call    readblk
        add     word [tseg], 0x80
        sub     word [left], 2048
        sbb     word [left + 2], 0
        add     ax, 1
        adc     dx, 0
        jmp     .blk
.tail:  mov     cx, [left]
        jcxz    .done
        xor     bx, bx
        mov     es, bx
        mov     bx, BOUNCE
        call    readblk
        mov     si, BOUNCE
        mov     es, [tseg]
        xor     di, di
        rep     movsb
.done:  xor     ax, ax
        mov     es, ax
        ret

kname     db "ATDOS   SYS"
kdos      db "DOS        "
ksys      db "SYSTEM     "
msg_load  db "AT-DOS ", ATDOS_VER, " wird von CD geladen", 13, 10, 0
msg_key   db "Zum Starten von CD eine Taste dr", 0x81, "cken", 0
msg_crlf  db 13, 10, 0
msg_nokrn db "ATDOS.SYS fehlt auf der CD", 0
msg_bad   db "Keine AT-DOS-CD (ISO 9660)", 0
msg_err   db "Lesefehler auf der CD", 0

        align 4
dap       db 16, 0
          dw 1, 0, 0
          dd 0, 0
rootlba   dd 0
rootsz    dd 0
doslba    dd 0
dossz     dw 0
curlba    dd 0
cursz     dd 0
left      dd 0
mu_ss     dw 0
mu_sp     dw 0
res       dw 0
res2      dw 0
tseg      dw 0
key       dw 0
want      db 0
drive     db 0
in_mu     db 0
mode      db 0
nm83      times 11 db 0
iname     times 11 db 0

%if ($-$$) > 2048
%error "cdboot.asm: mehr als 2 KB (BIOS laedt nur 4 virtuelle Sektoren)"
%endif
        times 2048-($-$$) db 0
