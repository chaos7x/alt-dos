; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 6.6 - Startcode fuer ext2/ext3-Partitionen
;
; ext2 laesst vor dem Superblock 1 KB frei (Sektoren 0 und 1 der
; Partition) - zu wenig fuer einen Micro-FSD wie bei HPFS (8 KB). Der
; Rest liegt deshalb im Inode 5, den ext2 fuer einen Startlader vorsieht
; (EXT2_BOOT_LOADER_INO; e2fsck prueft seine Bloecke wie bei einer Datei,
; resize2fs verschiebt sie mit, kein Verzeichnis zeigt auf ihn). Diese
; Datei wird als Ganzes gebaut (EXTBOOT.BIN): die ersten 1024 Byte
; schreibt UEXT /BOOT (SYS) in die Sektoren 0 und 1, den Rest in die
; Bloecke des Inode 5 - beides aus demselben Bau, die Adressen passen.
;
; Sektor 0 traegt einen BPB wie hpfsboot.asm (Partitionsanfang bei 1Ch,
; Seriennummer bei 27h, "EXT2    " bei 36h; ext2 selbst liest dort
; nichts), verlegt sich nach 0000:B000 und laedt Sektor 1 dahinter.
; Sektor 1 liest den Superblock, sucht Inode 5 und laedt dessen Bloecke
; (nur direkte, hoechstens 7 KB) nach B400h. Dort sucht der Micro-FSD
; eine Datei im Stamm, in \DOS\SYSTEM und in \DOS (Verzeichnisse linear,
; htree-Verzeichnisse lesen sich genauso; Namen ohne Gross/Klein fuer
; a-z), folgt den direkten, einfach und zweifach indirekten Bloecken und
; laedt ATDOS.SYS nach 1000:0000. Der Vorlader des Kernels (preload.c)
; ruft ihn danach wie bei HPFS fern ueber die Tabelle bei 0000:B200:
;
;   B200h  "MUFS"
;   B204h  dw mu_open: DX:AX -> Name in Verzeichnisform ("EXT     IFS"),
;             -> DX:AX = Groesse, FFFFFFFFh = nicht gefunden
;   B206h  dw mu_read: AX = Zielsegment -> AX = 0 ok (Datei aus mu_open)
;
; Eigener Stapel bei 0000:F000, Puffer D000h-EBFFh. Das Journal (ext3)
; spielt der Startcode nicht nach - das macht EXT.IFS beim Einhaengen;
; gelesen wird der Stand an Ort und Stelle (wie bei GRUB). ext4 geht seit
; 29.12.2026 auch (Extents, Deskriptoren zu 64 Byte, bis 2^32 Bloecke);
; der Inode 5 selbst bleibt ohne Extents. Lesen wie hdboot.asm/hpfsboot.asm: CHS mit der Geometrie
; des BIOS, ueber Zylinder 1023 per INT 13h/42h; nur 286-Befehle (5.x).
; Eigener Code; Aufbau von ext2 nach "The Second Extended File System"
; (Dave Poirier, nongnu.org/ext2-doc) und dem Verhalten von e2fsck.

%include "atver.inc"             ; ATDOS_VER, ATDOS_OEM (aus VERSION)
cpu 286
bits 16
org 0xB000

KSEG    equ 0x1000
STAGE2  equ 0xB400              ; Inhalt des Inode 5
S2END   equ 0xD000
DBUF    equ 0xD000              ; Verzeichnisblock/Superblock, 4 KB
CACHE   equ 0xE000              ; indirekte Bloecke: je Stufe ein Sektor
ISEC    equ 0xE600              ; Sektor mit Inode bzw. Deskriptor
BOUNCE  equ 0xE800              ; letzter, angebrochener Sektor
STACK   equ 0xF000

        jmp     short start
        nop
oem         db ATDOS_OEM
bps         dw 512
spc         db 1
reserved    dw 2
nfats       db 0
rootents    dw 0
totalsec    dw 0
media       db 0xF8
spf         dw 0
spt         dw 63
heads       dw 16
hidden      dd 0
totalsec32  dd 0
drive       db 0x80
            db 0
bootsig     db 0x28
serial      dd 0
label       db "AT-DOS     "
fstype      db "EXT2    "

start:
        cli
        xor     ax, ax
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     sp, STACK
        sti
        cld
        mov     si, 0x7C00              ; nach B000h verlegen
        mov     di, 0xB000
        mov     cx, 256
        rep     movsw
        jmp     0:reloc
reloc:
        mov     [drive], dl
        mov     byte [in_mu], 0
        mov     ah, 0x08                ; Geometrie vom BIOS
        int     0x13
        jc      .geo_bpb
        and     cx, 0x3F
        mov     [spt], cx
        mov     dl, dh
        xor     dh, dh
        inc     dx
        mov     [heads], dx
.geo_bpb:
        push    ds                      ; 08h setzt bei manchem BIOS ES:DI
        pop     es
        mov     ax, 1                   ; Sektor 1 nach B200h
        xor     dx, dx
        mov     bx, 0xB200
        call    read
        jmp     stage1

; einen Sektor lesen: DX:AX = Sektor in der Partition, ES:BX = Ziel.
; Erhaelt alle Register; Fehler -> ioerr.
read:   pusha
        add     ax, [hidden]
        adc     dx, [hidden + 2]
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

; DX:AX <<= Blockgroesse (Block -> Sektor)
b2s:    push    cx
        mov     cl, [bshift]
.s:     shl     ax, 1
        rcl     dx, 1
        dec     cl
        jnz     .s
        pop     cx
        ret

msg_err   db "Lesefehler", 0

%if ($ - $$) > 510
%error "Sektor 0 zu gross"
%endif
        times 510-($-$$) db 0
        dw 0xAA55

; ---- Sektor 1 (B200h): Tabelle, Superblock, Inode 5 ------------------------
        db      "MUFS"
        dw      mu_open
        dw      mu_read

stage1:
        mov     ax, 2                   ; Superblock (Byte 1024 der Partition)
        xor     dx, dx
        mov     bx, DBUF
        call    read
        inc     ax
        add     bx, 512
        call    read
        cmp     word [DBUF + 56], 0xEF53
        jne     bad
        mov     ax, [DBUF + 24]         ; Blockgroesse 1, 2 oder 4 KB
        cmp     word [DBUF + 26], 0
        jne     bad
        cmp     ax, 2
        ja      bad
        inc     ax
        mov     [bshift], al
        mov     cl, al
        add     al, 7
        mov     [pshift], al
        mov     ax, 1
        shl     ax, cl
        mov     [spb], ax
        shl     ax, 9
        mov     [bsz], ax
        mov     word [isize], 128
        mov     word [gdsh], 5
        mov     ax, [DBUF + 76]         ; Revision 0: feste Werte
        or      ax, [DBUF + 78]
        jz      .rev0
        test    word [DBUF + 96], 0xDD39    ; incompat ausser filetype,
        jnz     bad                         ; recover, Extents, 64bit, flex_bg,
                                            ; Startwert der Pruefsummen
        cmp     word [DBUF + 98], 0
        jne     bad
        mov     ax, [DBUF + 88]
        mov     [isize], ax
        test    byte [DBUF + 96], 0x80      ; 64bit: Deskriptoren 64 Byte
        jz      .rev0
        cmp     word [DBUF + 254], 64
        jne     bad
        inc     word [gdsh]
.rev0:  cmp     word [DBUF + 42], 0     ; Inodes je Gruppe (16 Bit)
        jne     bad
        mov     ax, [DBUF + 40]
        test    ax, ax
        jz      bad
        mov     [ipg], ax
        mov     ax, [DBUF + 20]         ; Deskriptoren hinter dem Superblock
        mov     dx, [DBUF + 22]
        add     ax, 1
        adc     dx, 0
        call    b2s
        mov     [gdtsec], ax
        mov     [gdtsec + 2], dx
        mov     di, ctag                ; Puffer der indirekten Bloecke leer
        mov     ax, 0xFFFF
        mov     [dtag], ax
        mov     [dtag + 2], ax
        mov     cx, 6
        rep     stosw
        mov     ax, 5                   ; Inode 5: der Startlader
        xor     dx, dx
        call    iget
        mov     ax, [icur + 4]
        cmp     word [icur + 6], 0
        jne     nold
        cmp     ax, S2END - STAGE2
        ja      nold
        cmp     ax, 8
        jb      nold
        add     ax, 511
        shr     ax, 9
        mov     bp, ax                  ; Sektoren
        mov     bx, STAGE2
        xor     si, si
.sec:   mov     ax, si                  ; Block si >> bshift (direkt)
        mov     cl, [bshift]
        shr     ax, cl
        shl     ax, 2
        mov     di, ax
        mov     ax, [icur + 40 + di]
        mov     dx, [icur + 42 + di]
        mov     cx, ax
        or      cx, dx
        jz      nold
        call    b2s
        mov     cx, [spb]
        dec     cx
        and     cx, si
        add     ax, cx
        adc     dx, 0
        call    read
        add     bx, 512
        inc     si
        dec     bp
        jnz     .sec
        cmp     word [STAGE2], 'EX'
        jne     nold
        cmp     word [STAGE2 + 2], 'TL'
        jne     nold
        jmp     stage2

nold:   mov     si, msg_nold
        jmp     fail
bad:    mov     si, msg_bad
        jmp     ioerr

; Inode DX:AX nach icur (128 Byte)
iget:   pusha
        sub     ax, 1
        sbb     dx, 0
        mov     cx, ax                  ; (ino - 1) / ipg in zwei Schritten
        mov     ax, dx
        xor     dx, dx
        div     word [ipg]
        mov     bx, ax
        mov     ax, cx
        div     word [ipg]              ; BX:AX = Gruppe, DX = Index
        push    dx
        mov     dx, bx
        mov     cx, [gdsh]              ; Deskriptor: 32 oder 64 Byte
.g:     shl     ax, 1
        rcl     dx, 1
        loop    .g
        mov     si, ax
        and     si, 511
        call    shr9
        add     ax, [gdtsec]
        adc     dx, [gdtsec + 2]
        mov     bx, ISEC
        call    read
        mov     ax, [ISEC + si + 8]     ; bg_inode_table
        mov     dx, [ISEC + si + 10]
        call    b2s
        mov     [itsec], ax
        mov     [itsec + 2], dx
        pop     ax
        mul     word [isize]            ; Index * Inodegroesse
        mov     si, ax
        and     si, 511
        call    shr9
        add     ax, [itsec]
        adc     dx, [itsec + 2]
        call    read
        add     si, ISEC
        mov     di, icur
        mov     cx, 64
        rep     movsw
        popa
        ret

shr9:   push    cx
        mov     cx, 9
.r:     shr     dx, 1
        rcr     ax, 1
        loop    .r
        pop     cx
        ret

msg_nold  db "Startlader fehlt (SYS)", 0
msg_bad   db "ext unlesbar", 0

%if ($ - $$) > 1024
%error "Sektoren 0 und 1 zu gross"
%endif
        times 1024-($-$$) db 0

; ---- Inode 5 (B400h): Micro-FSD -------------------------------------------
        db      "EXTL"

stage2:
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
; nm83 ("EXT     IFS") im Stamm, in \DOS\SYSTEM und in \DOS suchen
; -> CF = 0: DX:AX = Groesse, icur = Inode der Datei
open83:
        mov     si, nm83                ; -> fkey "EXT.IFS"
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
        mov     ax, 2                   ; Stamm: Inode 2
        xor     dx, dx
        call    sfile
        jnc     .found
        mov     word [kptr], kdos       ; \DOS
        mov     word [klen], 3
        mov     ax, 2
        xor     dx, dx
        call    search
        jc      .nf
        call    isdir
        jne     .nf
        mov     [dosino], ax
        mov     [dosino + 2], dx
        mov     word [kptr], ksys       ; \DOS\SYSTEM
        mov     word [klen], 6
        call    search
        jc      .dos
        call    isdir
        jne     .dos
        call    sfile
        jnc     .found
.dos:   mov     ax, [dosino]
        mov     dx, [dosino + 2]
        call    sfile
        jnc     .found
.nf:    stc
        ret
.found: mov     ax, [icur + 4]
        mov     dx, [icur + 6]
        clc
        ret

; Datei fkey im Verzeichnis DX:AX (nur gewoehnliche Dateien)
sfile:  mov     word [kptr], fkey
        push    word [fklen]
        pop     word [klen]
        call    search
        jc      .r
        mov     cl, [icur + 1]
        and     cl, 0xF0
        cmp     cl, 0x80
        je      .r                      ; CF = 0 (CMP gleich)
        stc
.r:     ret

isdir:  push    ax
        mov     al, [icur + 1]
        and     al, 0xF0
        cmp     al, 0x40
        pop     ax
        ret

; [kptr]/[klen] im Verzeichnis mit Inode DX:AX suchen
; -> CF = 0: DX:AX = Inode, icur = sein Inhalt
search:
        call    iget
        call    isdir
        jne     bad
        mov     ax, [icur + 4]          ; Bloecke = Groesse / Blockgroesse
        mov     dx, [icur + 6]
        mov     cl, [bshift]
        add     cl, 9
.sh:    shr     dx, 1
        rcr     ax, 1
        dec     cl
        jnz     .sh
        mov     [nleft], ax
        mov     word [lbw], 0
.blk:   cmp     word [nleft], 0
        je      .miss
        mov     ax, [lbw]
        xor     dx, dx
        call    bmap
        mov     cx, ax
        or      cx, dx
        jz      .next                   ; Loch: leer
        call    rddbuf
        mov     si, DBUF
.ent:   mov     ax, [si + 4]            ; rec_len
        test    ax, ax
        jz      bad
        test    al, 3
        jnz     bad
        cmp     ax, [bsz]
        ja      bad
        mov     cx, [si]                ; Inode 0: leer
        or      cx, [si + 2]
        jz      .skip
        mov     cl, [si + 6]            ; name_len
        xor     ch, ch
        cmp     cx, [klen]
        jne     .skip
        call    compare
        je      .hit
.skip:  add     si, [si + 4]
        mov     ax, DBUF
        add     ax, [bsz]
        cmp     si, ax
        jb      .ent
.next:  inc     word [lbw]
        dec     word [nleft]
        jmp     .blk
.miss:  stc
        ret
.hit:   mov     ax, [si]
        mov     dx, [si + 2]
        call    iget
        clc
        ret

; CX Zeichen des Namens im Eintrag SI mit dem Schluessel vergleichen
; (a-z wie A-Z) -> ZF = gleich
compare:
        push    si
        push    cx
        lea     si, [si + 8]
        mov     di, [kptr]
.c:     mov     al, [si]
        call    upc
        mov     ah, al
        mov     al, [di]
        call    upc
        cmp     al, ah
        jne     .o
        inc     si
        inc     di
        loop    .c
        cmp     al, al                  ; gleich (INC hat ZF veraendert)
.o:     pop     cx
        pop     si
        ret

; Block DX:AX nach DBUF (merkt sich, welcher darin steht)
rddbuf: cmp     ax, [dtag]
        jne     .rd
        cmp     dx, [dtag + 2]
        je      .r
.rd:    pusha
        mov     [dtag], ax
        mov     [dtag + 2], dx
        call    b2s
        mov     bx, DBUF
        mov     cx, [spb]
.s:     call    read
        add     bx, 512
        add     ax, 1
        adc     dx, 0
        loop    .s
        popa
.r:     ret

upc:    cmp     al, 'a'
        jb      .r
        cmp     al, 'z'
        ja      .r
        sub     al, 32
.r:     ret

; ---- Bloecke -----------------------------------------------------------------
; Block DX:AX der Datei in icur -> DX:AX = Block auf dem Datentraeger
; (0 = Loch). Direkt, einfach und zweifach indirekt (Dateien bis 64 MB
; bei 1-KB-Bloecken); dreifach indirekt wird nicht gebraucht.
bmap:   push    bx
        push    cx
        push    si
        test    byte [icur + 34], 0x08  ; i_flags: Extents (ext4)
        jnz     .ext
        test    dx, dx
        jnz     .ind
        cmp     ax, 12
        jae     .ind
        mov     si, ax
        shl     si, 2
        mov     ax, [icur + 40 + si]
        mov     dx, [icur + 42 + si]
        jmp     .r
.ind:   sub     ax, 12
        sbb     dx, 0
        mov     cl, [pshift]            ; Zeiger je Block: 256/512/1024
        mov     bx, 1
        shl     bx, cl
        test    dx, dx
        jnz     .dbl
        cmp     ax, bx
        jae     .dbl
        mov     bx, ax
        xor     cx, cx
        mov     ax, [icur + 88]         ; i_block[12]
        mov     dx, [icur + 90]
        call    ind
        jmp     .r
.dbl:   sub     ax, bx
        sbb     dx, 0
        mov     cl, [pshift]            ; Grenze 1 << (2 * pshift)
        shl     cl, 1
        sub     cl, 16
        mov     bx, 1
        shl     bx, cl
        cmp     dx, bx
        jae     bad
        mov     si, ax                  ; SI = Index unten
        mov     cl, [pshift]
        mov     bx, 1
        shl     bx, cl
        dec     bx
        and     si, bx
.sp:    shr     dx, 1                   ; BX = Index oben
        rcr     ax, 1
        dec     cl
        jnz     .sp
        mov     bx, ax
        mov     ax, [icur + 92]         ; i_block[13]
        mov     dx, [icur + 94]
        mov     cx, 1
        call    ind
        mov     bx, si
        xor     cx, cx
        call    ind
.r:     pop     si
        pop     cx
        pop     bx
        ret

; ext4: im Baum der Extents hinunter; Knoten liegen in DBUF
.ext:   mov     [want], ax
        mov     [want + 2], dx
        mov     si, icur + 40           ; Wurzel im Inode
        mov     word [xdep], 6
.node:  cmp     word [si], 0xF30A
        jne     .xbad
        mov     ax, [si + 6]            ; Tiefe, muss abnehmen
        cmp     ax, [xdep]
        jae     .xbad
        mov     [xdep], ax
        mov     cx, [si + 2]            ; Eintraege
        cmp     cx, 340                 ; mehr passt nicht in 4 KB
        ja      .xbad
        xor     bx, bx                  ; letzter Eintrag mit Block <= want
        jcxz    .hole
.e:     add     si, 12
        mov     ax, [want]
        mov     dx, [want + 2]
        sub     ax, [si]
        sbb     dx, [si + 2]
        jc      .last
        mov     bx, si
        loop    .e
.last:  test    bx, bx
        jz      .hole
        cmp     word [xdep], 0
        je      .leaf
        cmp     word [bx + 8], 0        ; ueber 2^32 Bloecken
        jne     .xbad
        mov     ax, [bx + 4]
        mov     dx, [bx + 6]
        call    rddbuf
        mov     si, DBUF
        jmp     .node
.leaf:  mov     ax, [want]
        mov     dx, [want + 2]
        sub     ax, [bx]
        sbb     dx, [bx + 2]
        jnz     .hole
        cmp     word [bx + 4], 0x8000   ; darueber: belegt, nie beschrieben
        ja      .hole
        cmp     ax, [bx + 4]
        jae     .hole
        cmp     word [bx + 6], 0
        jne     .xbad
        add     ax, [bx + 8]
        adc     dx, [bx + 10]
        jmp     .r
.hole:  xor     ax, ax
        xor     dx, dx
        jmp     .r
.xbad:  jmp     bad

; Eintrag BX des indirekten Blocks DX:AX (CX = Stufe, je ein Sektor
; Zwischenspeicher) -> DX:AX
ind:    push    si
        push    di
        push    bx
        mov     si, ax
        or      si, dx
        jz      .z
        call    b2s
        mov     si, bx                  ; Sektor im Block
        shr     si, 7
        add     ax, si
        adc     dx, 0
        and     bx, 127
        shl     bx, 2
        mov     di, cx
        shl     di, 2
        add     di, ctag
        mov     si, cx
        shl     si, 9
        add     si, CACHE
        cmp     ax, [di]
        jne     .rd
        cmp     dx, [di + 2]
        je      .hit
.rd:    push    bx
        mov     bx, si
        call    read
        pop     bx
        mov     [di], ax
        mov     [di + 2], dx
.hit:   mov     ax, [bx + si]
        mov     dx, [bx + si + 2]
.z:     pop     bx
        pop     di
        pop     si
        ret

; ---- Datei lesen -------------------------------------------------------------
; Datei in icur ab tseg:0000 lesen
loadfile:
        mov     ax, [icur + 4]
        mov     [left], ax
        mov     ax, [icur + 6]
        mov     [left + 2], ax
        mov     word [lbw], 0
.b:     mov     ax, [left]
        or      ax, [left + 2]
        jz      .done
        mov     ax, [lbw]
        xor     dx, dx
        call    bmap
        mov     cx, [spb]
        mov     bx, ax
        or      bx, dx
        jz      .hole
        call    b2s
.s:     call    rdsec
        add     ax, 1
        adc     dx, 0
        loop    .s
.nx:    inc     word [lbw]
        jmp     .b
.hole:  call    zsec                    ; Loch (mke2fs -d: Nullbloecke)
        loop    .hole
        jmp     .nx
.done:  xor     ax, ax
        mov     es, ax
        ret

; Sektor DX:AX nach tseg:0000, hoechstens left Byte; tseg += 20h
rdsec:  pusha
        cmp     word [left + 2], 0
        jne     .full
        cmp     word [left], 0
        je      .done
        cmp     word [left], 512
        jae     .full
        xor     bx, bx                  ; angebrochen: ueber BOUNCE
        mov     es, bx
        mov     bx, BOUNCE
        call    read
        mov     cx, [left]
        mov     es, [tseg]
        xor     di, di
        mov     si, BOUNCE
        rep     movsb
        mov     word [left], 0
        jmp     .adv
.full:  mov     es, [tseg]
        xor     bx, bx
        call    read
        sub     word [left], 512
        sbb     word [left + 2], 0
.adv:   add     word [tseg], 0x20
.done:  xor     ax, ax
        mov     es, ax
        popa
        ret

; Nullen statt eines Sektors (Loch in der Datei), sonst wie rdsec
zsec:   pusha
        mov     cx, 512
        cmp     word [left + 2], 0
        jne     .n
        cmp     [left], cx
        jae     .n
        mov     cx, [left]
.n:     sub     [left], cx
        sbb     word [left + 2], 0
        mov     es, [tseg]
        xor     di, di
        xor     al, al
        rep     stosb
        add     word [tseg], 0x20
        xor     ax, ax
        mov     es, ax
        popa
        ret

kname     db "ATDOS   SYS"
kdos      db "DOS"
ksys      db "SYSTEM"
msg_load  db "AT-DOS ", ATDOS_VER, " wird geladen (ext2)", 13, 10, 0
msg_nokrn db "ATDOS.SYS fehlt", 0

%if ($ - $$) > S2END - 0xB000
%error "Startlader zu gross"
%endif

; ---- Variablen (ungeladen, hinter den Puffern) -----------------------------
absolute 0xEA00
in_mu     resb 1
mode      resb 1
bshift    resb 1
pshift    resb 1
spb       resw 1
bsz       resw 1
ipg       resw 1
isize     resw 1
gdsh      resw 1
dtag      resd 1
want      resd 1
xdep      resw 1
gdtsec    resd 1
itsec     resd 1
ctag      resd 3
dosino    resd 1
left      resd 1
tseg      resw 1
lbw       resw 1
nleft     resw 1
kptr      resw 1
klen      resw 1
fklen     resw 1
mu_ss     resw 1
mu_sp     resw 1
res       resw 1
res2      resw 1
nm83      resb 12
fkey      resb 14
icur      resb 128
