; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 6.6 - Startcode fuer exFAT-Partitionen
;
; exFAT hat keinen BPB, aber einen Startbereich mit Platz fuer Ladecode:
; Sektor 0 (390 Byte ab Offset 120) und die erweiterten Startsektoren 1-8
; (je 508 Byte, die letzten 4 Byte fest 00 00 55 AA). Sektor 11 traegt
; die Pruefsumme ueber 0-10, die Sektoren 12-23 sind eine Kopie
; (Spezifikation von Microsoft, 2019 offengelegt; docs/EXFAT-BOOT.md).
;
; Gebaut in zwei Schritten aus dieser einen Datei:
;   nasm boot/exfatboot.asm        -> exfatflat.bin: Sektor 0 und der
;        Micro-FSD am Stueck, so wie er im Speicher ab B200h steht
;   nasm -DPACK boot/exfatboot.asm -> exfatboot.bin (EXFATBOO.BIN):
;        Sektor 0 und je 508 Byte mit der Kennung 00 00 55 AA dahinter
; Sektor 0 laedt die Sektoren 1-8 nach D000h und schiebt sie ohne die
; Kennungen nach B200h zusammen - der Code muss also nirgends ueber die
; Kennungen springen. UEXFAT /BOOT (SYS) schreibt Sektor 0 (ohne die
; Felder des Datentraegers, Byte 3-119), die Sektoren 1-8, die Pruefsumme
; und die Kopie ab Sektor 12.
;
; Der Micro-FSD sucht eine Datei im Stamm, in \DOS\SYSTEM und in \DOS
; (Eintragsgruppen 85h/C0h/C1h, Namen in UTF-16, ohne Gross/Klein nur
; fuer a-z), folgt der FAT-Kette oder liest zusammenhaengend (NoFatChain)
; und laedt ATDOS.SYS nach 1000:0000. Der Vorlader (preload.c) ruft ihn
; danach wie bei HPFS und ext fern ueber die Tabelle bei 0000:B200:
;
;   B200h  "MUFS"
;   B204h  dw mu_open: DX:AX -> Name in Verzeichnisform ("EXFAT   IFS"),
;             -> DX:AX = Groesse, FFFFFFFFh = nicht gefunden
;   B206h  dw mu_read: AX = Zielsegment -> AX = 0 ok (Datei aus mu_open)
;
; Gelesen wird bis zur Groesse (DataLength), nicht nur bis zur gueltigen
; Laenge - die Systemdateien schreibt AT-DOS am Stueck. Nur 512-Byte-
; Sektoren und eine FAT (kein TexFAT). Steht im Startsektor kein
; Partitionsanfang (Byte 64, manche Formatierer lassen 0), nimmt der
; Startcode den Eintrag, auf den DS:SI des MBR zeigt, und traegt ihn in
; die Kopie bei 0000:7C00 ein (preload.c liest ihn dort). Lesen wie
; hdboot.asm/hpfsboot.asm: CHS mit der Geometrie des BIOS, ueber
; Zylinder 1023 per INT 13h/42h; nur 286-Befehle (5.x). Eigener Stapel
; bei 0000:F000, Puffer C200h-C7FFh, Variablen ab E000h.
; Eigener Code nach der Spezifikation.

%include "atver.inc"             ; ATDOS_VER, ATDOS_OEM (aus VERSION)
cpu 286
bits 16

%ifdef PACK
; ---- EXFATBOO.BIN: Sektoren 0-8 des Startbereichs ------------------------
        incbin  "exfatflat.bin", 0, 512
%assign i 0
%rep 8
        incbin  "exfatflat.bin", 512 + i * 508, 508
        dd      0xAA550000              ; 00 00 55 AA
%assign i i+1
%endrep
%else

org 0xB000

KSEG    equ 0x1000
STAGE2  equ 0xB200              ; Sektoren 1-8 ohne Kennungen
S2END   equ STAGE2 + 8 * 508
DBUF    equ 0xC200              ; Verzeichnissektor
FBUF    equ 0xC400              ; FAT-Sektor
BOUNCE  equ 0xC600              ; letzter, angebrochener Sektor
LOADB   equ 0xD000              ; Sektoren 1-8 vor dem Zusammenschieben
STACK   equ 0xF000

        jmp     short start             ; EB 76 90 (Spezifikation)
        nop
        db      "EXFAT   "
        times   64-($-$$) db 0          ; MustBeZero
part_off    dd 0, 0                     ; 64 PartitionOffset
vol_len     dd 0, 0                     ; 72 VolumeLength
fat_off     dd 0                        ; 80 FatOffset
fat_len     dd 0                        ; 84 FatLength
heap_off    dd 0                        ; 88 ClusterHeapOffset
clus_cnt    dd 0                        ; 92 ClusterCount
root_clus   dd 0                        ; 96 FirstClusterOfRootDirectory
vol_serial  dd 0                        ; 100 VolumeSerialNumber
fs_rev      dw 0x0100                   ; 104 FileSystemRevision
vol_flags   dw 0                        ; 106 VolumeFlags
bps_sh      db 9                        ; 108 BytesPerSectorShift
spc_sh      db 0                        ; 109 SectorsPerClusterShift
nfats       db 1                        ; 110 NumberOfFats
            db 0x80                     ; 111 DriveSelect
            db 0xFF                     ; 112 PercentInUse
        times   120-($-$$) db 0         ; Reserved

start:
        cli
        xor     ax, ax
        mov     ss, ax
        mov     sp, STACK
        sti
        cld
        push    ds                      ; DS:SI des MBR (Partitionseintrag)
        push    si
        mov     ds, ax
        mov     es, ax
        mov     si, 0x7C00              ; nach B000h verlegen
        mov     di, 0xB000
        mov     cx, 256
        rep     movsw
        jmp     0:reloc
reloc:
        mov     [drive], dl
        mov     byte [in_mu], 0
        pop     si
        pop     es
        mov     ax, [part_off]
        or      ax, [part_off + 2]
        jnz     .po
        mov     ax, [es:si + 8]         ; Startsektor aus dem MBR-Eintrag
        mov     dx, [es:si + 10]
        mov     [part_off], ax
        mov     [part_off + 2], dx
        mov     [0x7C00 + 64], ax       ; fuer preload.c
        mov     [0x7C00 + 66], dx
.po:    push    ds
        pop     es
        mov     si, msg_po
        mov     ax, [part_off + 4]      ; ueber 2 TB / unbekannt: nein
        or      ax, [part_off + 6]
        jnz     fail
        mov     ax, [part_off]
        or      ax, [part_off + 2]
        jz      fail
        mov     word [spt], 63
        mov     word [heads], 16
        mov     dl, [drive]
        mov     ah, 0x08                ; Geometrie vom BIOS
        int     0x13
        jc      .geo
        and     cx, 0x3F
        mov     [spt], cx
        mov     dl, dh
        xor     dh, dh
        inc     dx
        mov     [heads], dx
.geo:   push    ds                      ; 08h setzt bei manchem BIOS ES:DI
        pop     es
        mov     ax, 1                   ; Sektoren 1-8 nach D000h
        xor     dx, dx
        mov     bx, LOADB
.ld:    call    read
        inc     ax
        add     bx, 512
        cmp     al, 9
        jb      .ld
        mov     si, LOADB               ; ohne 00 00 55 AA nach B200h
        mov     di, STAGE2
        mov     dl, 8
.pk:    mov     cx, 254
        rep     movsw
        add     si, 4
        dec     dl
        jnz     .pk
        jmp     stage1

; einen Sektor lesen: DX:AX = Sektor in der Partition, ES:BX = Ziel.
; Erhaelt alle Register; Fehler -> ioerr.
read:   pusha
        add     ax, [part_off]
        adc     dx, [part_off + 2]
        mov     di, 4                   ; Versuche
.again: pusha
        xchg    ax, cx                  ; LBA / spt in zwei Schritten, sonst
        mov     ax, dx                  ; laeuft DIV ab 2 GB ueber
        xor     dx, dx
        div     word [spt]
        xchg    ax, cx                  ; CX = oberer Teil der Spur
        div     word [spt]              ; AX = Spur (unten), DX = Sektor
        inc     dx
        cmp     cx, [heads]             ; Zylinder ueber 64K: nur LBA
        jae     .lba
        push    dx
        mov     dx, cx
        div     word [heads]            ; AX = Zylinder, DX = Kopf
        pop     cx                      ; CL = Sektor ab 1
        cmp     ax, 1024                ; ueber CHS nicht erreichbar
        jae     .lba
        mov     ch, al
        shl     ah, 6
        or      cl, ah
        mov     dh, dl
        mov     dl, [drive]
        mov     ax, 0x0201
        int     0x13
        jmp     .done
.lba:   popa                            ; INT 13h/42h (EDD), nur hier - alte
        pusha                           ; BIOS bleiben beim CHS-Weg
        push    word 0                  ; Disk Address Packet auf dem Stapel
        push    word 0                  ; (SS = DS = 0)
        push    dx
        push    ax
        push    es
        push    bx
        push    word 1
        push    word 16
        mov     si, sp
        mov     dl, [drive]
        mov     ah, 0x42
        int     0x13
        lea     sp, [si + 16]
.done:  popa
        jnc     .ok
        pusha
        xor     ax, ax
        mov     dl, [drive]
        int     0x13
        popa
        dec     di
        jnz     .again
        mov     si, msg_err
        jmp     ioerr
.ok:    popa
        ret

; Fehler: im Micro-FSD -1 zurueck, beim Start Meldung und Halt
ioerr:  cmp     byte [in_mu], 0
        je      fail
        mov     ax, 0xFFFF
        mov     dx, ax
        jmp     mu_exit

fail:   call    puts
.h:     hlt
        jmp     .h

puts:   lodsb
        test    al, al
        jz      .done
        mov     ah, 0x0E
        mov     bx, 0x0007
        int     0x10
        jmp     puts
.done:  ret

msg_err   db "Lesefehler", 0
msg_po    db "Partitionsanfang fehlt", 0

%if ($ - $$) > 510
%error "Sektor 0 zu gross"
%endif
        times 510-($-$$) db 0
        dw 0xAA55

; ---- Sektoren 1-8 (ab B200h am Stueck): Tabelle und Micro-FSD --------------
        db      "MUFS"
        dw      mu_open
        dw      mu_read

stage1:
        mov     si, msg_ns
        cmp     byte [bps_sh], 9        ; nur 512-Byte-Sektoren
        jne     fail
        cmp     byte [nfats], 1         ; TexFAT (zwei FATs): nein
        jne     fail
        mov     cl, [spc_sh]            ; Cluster bis 32 MB
        cmp     cl, 16
        ja      fail
        mov     ax, 1                   ; spcd = 1 << spc_sh (32 Bit)
        xor     dx, dx
        test    cl, cl
        jz      .s1
.s:     shl     ax, 1
        rcl     dx, 1
        dec     cl
        jnz     .s
.s1:    mov     [spcd], ax
        mov     [spcd + 2], dx
        mov     word [ftag], 0xFFFF
        mov     word [ftag + 2], 0xFFFF
        mov     si, msg_load
        call    puts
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

bad:    mov     si, msg_bad
        jmp     ioerr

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
; nm83 ("EXFAT   IFS") im Stamm, in \DOS\SYSTEM und in \DOS suchen
; -> CF = 0: DX:AX = Groesse, fcl/flen/fnof = die Datei
open83:
        mov     si, nm83                ; -> fkey "EXFAT.IFS"
        mov     di, fkey
        mov     cx, 8
.b:     lodsb
        cmp     al, ' '
        je      .bs
        stosb
.bs:    loop    .b
        cmp     byte [nm83 + 8], ' '
        je      .noext
        mov     al, '.'
        stosb
        mov     cx, 3
.e:     lodsb
        cmp     al, ' '
        je      .es
        stosb
.es:    loop    .e
.noext: sub     di, fkey
        mov     [fklen], di
        call    setroot
        call    sfile
        jnc     .found
        call    setroot
        mov     word [kptr], kdos       ; \DOS
        mov     word [klen], 3
        call    search
        jc      .nf
        test    byte [fattr], 0x10
        jz      .nf
        mov     si, fcl                 ; merken
        mov     di, dosd
        mov     cx, 10
        rep     movsb
        mov     word [kptr], ksys       ; \DOS\SYSTEM
        mov     word [klen], 6
        call    search
        jc      .dos
        test    byte [fattr], 0x10
        jz      .dos
        call    sfile
        jnc     .found
.dos:   mov     si, dosd
        mov     di, fcl
        mov     cx, 10
        rep     movsb
        call    sfile
        jnc     .found
.nf:    stc
        ret
.found: mov     ax, [flen]
        mov     dx, [flen + 2]
        clc
        ret

setroot:
        mov     ax, [root_clus]
        mov     [fcl], ax
        mov     ax, [root_clus + 2]
        mov     [fcl + 2], ax
        mov     ax, 0xFFFF              ; Laenge offen: bis Kettenende
        mov     [flen], ax
        mov     [flen + 2], ax
        mov     byte [fnof], 0
        ret

; Datei fkey im Verzeichnis fcl/flen/fnof (nur gewoehnliche Dateien)
sfile:  mov     word [kptr], fkey
        push    word [fklen]
        pop     word [klen]
        call    search
        jc      .r
        test    byte [fattr], 0x10      ; CF = 0
        jz      .r
        stc
.r:     ret

; [kptr]/[klen] im Verzeichnis fcl/flen/fnof suchen
; -> CF = 0: fcl/flen/fnof/fattr = der Eintrag
search:
        call    opencur
        mov     byte [sleft], 0
.sec:   mov     bx, DBUF
        call    nextsec
        jc      .miss
        mov     si, DBUF
.ent:   mov     al, [si]
        test    al, al                  ; Ende des Verzeichnisses
        jz      .miss
        cmp     al, 0x85                ; Datei/Verzeichnis
        jne     .n85
        mov     al, [si + 1]            ; SecondaryCount
        mov     [sleft], al
        mov     al, [si + 4]            ; FileAttributes
        mov     [sattr2], al
        mov     byte [sok], 0
        jmp     .nx
.n85:   cmp     byte [sleft], 0
        je      .nx
        dec     byte [sleft]
        cmp     al, 0xC0                ; Stream: Cluster, Laenge, Namenslaenge
        jne     .nc0
        mov     al, [si + 1]
        and     al, 2                   ; NoFatChain
        mov     [snof], al
        mov     al, [si + 3]
        xor     ah, ah
        mov     byte [sok], 0
        cmp     ax, [klen]
        jne     .nl
        inc     byte [sok]
.nl:        mov     word [spos], 0
        mov     ax, [si + 20]           ; FirstCluster
        mov     [scl], ax
        mov     ax, [si + 22]
        mov     [scl + 2], ax
        mov     ax, [si + 24]           ; DataLength (bis 4 GB)
        mov     [slen], ax
        mov     ax, [si + 26]
        mov     [slen + 2], ax
        mov     ax, [si + 28]
        or      ax, [si + 30]
        jz      .end
        mov     byte [sok], 0
        jmp     .end
.nc0:   cmp     al, 0xC1                ; 15 Zeichen des Namens
        jne     .end
        cmp     byte [sok], 0
        je      .end
        push    si
        mov     cx, [klen]
        sub     cx, [spos]
        cmp     cx, 15
        jbe     .c15
        mov     cx, 15
.c15:   mov     di, [kptr]
        add     di, [spos]
        add     [spos], cx
        add     si, 2
        jcxz    .cd
.c:     lodsw
        test    ah, ah
        jnz     .ne
        call    upc
        mov     ah, al
        mov     al, [di]
        call    upc
        inc     di
        cmp     al, ah
        jne     .ne
        loop    .c
        jmp     .cd
.ne:    mov     byte [sok], 0
.cd:    pop     si
.end:   cmp     byte [sleft], 0         ; Satz zu Ende?
        jne     .nx
        cmp     byte [sok], 0
        je      .nx
        mov     ax, [spos]
        cmp     ax, [klen]
        jne     .nx
        mov     si, scl                 ; Treffer
        mov     di, fcl
        mov     cx, 10
        rep     movsb
        clc
        ret
.nx:    add     si, 32
        cmp     si, DBUF + 512
        jb      .ent
        jmp     .sec
.miss:  stc
        ret

upc:    cmp     al, 'a'
        jb      .r
        cmp     al, 'z'
        ja      .r
        sub     al, 32
.r:     ret

; ---- Cluster und Sektoren ----------------------------------------------------
; Lesezeiger auf fcl/flen/fnof setzen (leere Datei: cleft = 0)
opencur:
        mov     ax, [flen]
        mov     [cleft], ax
        mov     ax, [flen + 2]
        mov     [cleft + 2], ax
        mov     al, [fnof]
        mov     [cnof], al
        mov     ax, [fcl]
        mov     dx, [fcl + 2]
        call    setcl
        jnc     .r
        xor     ax, ax
        mov     [cleft], ax
        mov     [cleft + 2], ax
.r:     ret

; Cluster DX:AX -> ccl, csec (erster Sektor), crem; CF = 1 ausserhalb
setcl:  push    cx
        mov     [ccl], ax
        mov     [ccl + 2], dx
        sub     ax, 2
        sbb     dx, 0
        jc      .bad
        cmp     dx, [clus_cnt + 2]
        ja      .bad
        jb      .in
        cmp     ax, [clus_cnt]
        jae     .bad
.in:    mov     cl, [spc_sh]
        test    cl, cl
        jz      .ns
.s:     shl     ax, 1
        rcl     dx, 1
        dec     cl
        jnz     .s
.ns:    add     ax, [heap_off]
        adc     dx, [heap_off + 2]
        mov     [csec], ax
        mov     [csec + 2], dx
        mov     ax, [spcd]
        mov     [crem], ax
        mov     ax, [spcd + 2]
        mov     [crem + 2], ax
        clc
        pop     cx
        ret
.bad:   stc
        pop     cx
        ret

; naechsten Sektor des Lesezeigers nach ES:BX -> CF = 1 am Ende
nextsec:
        push    ax
        push    dx
        mov     ax, [cleft]
        or      ax, [cleft + 2]
        jz      .end
        mov     ax, [crem]
        or      ax, [crem + 2]
        jnz     .rd
        mov     ax, [ccl]               ; naechster Cluster
        mov     dx, [ccl + 2]
        cmp     byte [cnof], 0
        je      .fat
        add     ax, 1                   ; zusammenhaengend
        adc     dx, 0
        jmp     .set
.fat:   call    fatnext
.set:   call    setcl
        jc      .end                    ; Kettenende (FFFFFFFFh) o. Fehler
.rd:    mov     ax, [csec]
        mov     dx, [csec + 2]
        call    read
        add     word [csec], 1
        adc     word [csec + 2], 0
        sub     word [crem], 1
        sbb     word [crem + 2], 0
        mov     ax, 512
        cmp     word [cleft + 2], 0
        jne     .sub
        cmp     [cleft], ax
        jae     .sub
        mov     ax, [cleft]
.sub:   sub     [cleft], ax
        sbb     word [cleft + 2], 0
        clc
        pop     dx
        pop     ax
        ret
.end:   stc
        pop     dx
        pop     ax
        ret

; FAT-Eintrag des Clusters DX:AX -> DX:AX (ein Sektor Zwischenspeicher)
fatnext:
        push    bx
        push    cx
        push    si
        push    es
        push    word 0
        pop     es
        mov     si, ax
        and     si, 127
        shl     si, 2
        mov     cx, 7
.sh:    shr     dx, 1
        rcr     ax, 1
        loop    .sh
        add     ax, [fat_off]
        adc     dx, [fat_off + 2]
        cmp     ax, [ftag]
        jne     .rd
        cmp     dx, [ftag + 2]
        je      .h
.rd:    mov     bx, FBUF
        call    read
        mov     [ftag], ax
        mov     [ftag + 2], dx
.h:     mov     ax, [FBUF + si]
        mov     dx, [FBUF + si + 2]
        pop     es
        pop     si
        pop     cx
        pop     bx
        ret

; ---- Datei lesen -------------------------------------------------------------
; Datei fcl/flen/fnof ab tseg:0000 lesen
loadfile:
        call    opencur
.l:     mov     ax, [cleft]
        or      ax, [cleft + 2]
        jz      .done
        cmp     word [cleft + 2], 0
        jne     .full
        mov     cx, [cleft]
        cmp     cx, 512
        jae     .full
        mov     bx, BOUNCE              ; angebrochen: ueber BOUNCE
        call    nextsec
        jc      bad
        mov     es, [tseg]
        xor     di, di
        mov     si, BOUNCE
        rep     movsb
        push    word 0
        pop     es
        jmp     .done
.full:  mov     es, [tseg]
        xor     bx, bx
        call    nextsec
        push    word 0
        pop     es
        jc      bad                     ; Kette zu kurz
        add     word [tseg], 0x20
        jmp     .l
.done:  ret

kname     db "ATDOS   SYS"
kdos      db "DOS"
ksys      db "SYSTEM"
msg_load  db "AT-DOS ", ATDOS_VER, " wird geladen (exFAT)", 13, 10, 0
msg_nokrn db "ATDOS.SYS fehlt", 0
msg_ns    db "exFAT: nicht startf", 0x84, "hig", 0
msg_bad   db "exFAT besch", 0x84, "digt", 0

%if ($ - $$) > S2END - 0xB000
%error "Startlader zu gross"
%endif
        times S2END - 0xB000 - ($ - $$) db 0

; ---- Variablen (ungeladen) ---------------------------------------------------
absolute 0xE000
in_mu     resb 1
mode      resb 1
drive     resb 1
sleft     resb 1
sok       resb 1
cnof      resb 1
          resb 2
spt       resw 1
heads     resw 1
kptr      resw 1
klen      resw 1
fklen     resw 1
spos      resw 1
tseg      resw 1
mu_ss     resw 1
mu_sp     resw 1
res       resw 1
res2      resw 1
spcd      resd 1
ftag      resd 1
ccl       resd 1
csec      resd 1
crem      resd 1
cleft     resd 1
fcl       resd 1                        ; aktuelle Datei/Verzeichnis:
flen      resd 1                        ;   10 Byte am Stueck
fnof      resb 1
fattr     resb 1
scl       resd 1                        ; Satz in Arbeit, gleicher Aufbau
slen      resd 1
snof      resb 1
sattr2    resb 1
dosd      resb 10
nm83      resb 12
fkey      resb 14
%endif
