; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 6.6 - Bootblock fuer HPFS-Partitionen (Sektoren 0-15, 8 KB)
;
; Wird vom MBR nach 0000:7C00 geladen, DL = BIOS-Laufwerk. Der BPB (Bytes
; 3..61, "HPFS    " bei 54) gehoert dem Dateisystem: UHPFS /FORMAT,
; tools/mkhpfs.py und SYS legen ihn an und ersetzen nur den Code.
;
; Sektor 0 verlegt sich nach 0000:B000 (bis zum Ende von CONFIG.SYS
; ungenutzt, danach gibt der Kernel B000h-FFFFh frei) und laedt die
; Sektoren 1-15 dahinter. Der Rest ist ein Micro-FSD wie bei OS/2: er
; sucht eine Datei im Stamm, in \DOS\SYSTEM und in \DOS (Superblock ->
; Fnode des Stamms -> Dnode-B-Baum, Namen ohne Gross/Klein), folgt dem
; Bereichsbaum im Fnode (bis 8 Bereiche direkt, sonst Anodes) und liest
; sie an eine Segmentgrenze. Damit laedt der Bootblock ATDOS.SYS nach
; 1000:0000 und springt mit DL = Laufwerk hinein; der Vorlader des
; Kernels (kernel/preload.c, Real Mode) ruft ihn danach fern ueber die
; Tabelle bei 0000:B200 fuer CONFIG.SYS und die DEVICE=/IFS=-Dateien:
;
;   B200h  "MUFS"
;   B204h  dw mu_open: DX:AX -> Name in Verzeichnisform ("HPFS    IFS"),
;             -> DX:AX = Groesse, FFFFFFFFh = nicht gefunden
;   B206h  dw mu_read: AX = Zielsegment -> AX = 0 ok (Datei aus mu_open)
;
; Beide erhalten alle Register ausser dem Ergebnis (Watcom) und arbeiten
; auf einem eigenen Stapel bei 0000:F000. Der BPB bleibt bei 0000:7C00
; stehen (Startsektor, Seriennummer bei 27h) - der Kernel liest ihn dort.
;
; Wie hdboot.asm: Lesen per CHS (INT 13h/02h) mit der Geometrie des BIOS,
; nur 286-Befehle (auch fuer 5.x); Sektoren ueber Zylinder 1023 (ab ~8 GB)
; per INT 13h/42h (EDD) - alte BIOS bleiben beim erprobten CHS-Weg.
; Eigener Code; Aufbau des HPFS nachgelesen in "Inside the HPFS" (MSJ
; 9/1989) und fs/hpfs/hpfs.h von Linux (nur gelesen).

%include "atver.inc"             ; ATDOS_VER, ATDOS_OEM (aus VERSION)
cpu 286
bits 16
org 0xB000

KSEG    equ 0x1000
DNBUF   equ 0xD000              ; Dnode, 2 KB (D000h-D7FFh)
NODE    equ 0xD800              ; Fnode, dahinter Anodes je Tiefe (512)
MAXDEP  equ 3                   ; Anode-Tiefen (D800h-DFFFh)
BOUNCE  equ 0xE000              ; letzter, angebrochener Sektor
STACK   equ 0xF000

        jmp     short start
        nop
oem         db ATDOS_OEM
bps         dw 512
spc         db 1
reserved    dw 1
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
fstype      db "HPFS    "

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
        mov     ah, 0x08                ; Geometrie vom BIOS
        int     0x13
        push    ds                      ; 08h setzt bei manchem BIOS ES:DI
        pop     es                      ; (laesst CF)
        jc      .geo_bpb
        and     cx, 0x3F
        mov     [spt], cx
        mov     dl, dh
        xor     dh, dh
        inc     dx
        mov     [heads], dx
.geo_bpb:
        mov     ax, 1                   ; Sektoren 1-15 nach B200h
        xor     dx, dx
        mov     bx, 0xB200
.more:  call    read
        add     bx, 512
        inc     ax
        cmp     ax, 16
        jb      .more
        jmp     stage2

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

msg_err   db "Lesefehler", 0

        times 510-($-$$) db 0
        dw 0xAA55

; ---- Sektor 1 (B200h): Tabelle des Micro-FSD -------------------------------
        db      "MUFS"
        dw      mu_open
        dw      mu_read

stage2:
        mov     si, msg_load
        call    puts
        call    init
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

; Superblock (Sektor 16) -> Fnode des Stamms
init:
        mov     ax, 16
        xor     dx, dx
        mov     bx, DNBUF
        call    read
        cmp     word [DNBUF], 0xE849
        jne     bad
        cmp     word [DNBUF + 2], 0xF995
        jne     bad
        mov     ax, [DNBUF + 12]
        mov     [rootfn], ax
        mov     ax, [DNBUF + 14]
        mov     [rootfn + 2], ax
        ret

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
; nm83 ("HPFS    IFS") im Stamm, in \DOS\SYSTEM und in \DOS suchen
; -> CF = 0: DX:AX = Groesse, curfn/cursz gesetzt
open83:
        mov     si, nm83                ; -> fkey "HPFS.IFS"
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
        mov     ax, [rootfn]
        mov     dx, [rootfn + 2]
        call    sfile
        jnc     .found
        mov     word [kptr], kdos       ; \DOS
        mov     word [klen], 3
        mov     ax, [rootfn]
        mov     dx, [rootfn + 2]
        call    search
        jc      .nf
        test    byte [fattr], 0x10
        jz      .nf
        mov     [dosfn], ax
        mov     [dosfn + 2], dx
        mov     word [kptr], ksys       ; \DOS\SYSTEM
        mov     word [klen], 6
        call    search
        jc      .dos
        test    byte [fattr], 0x10
        jz      .dos
        call    sfile
        jnc     .found
.dos:   mov     ax, [dosfn]
        mov     dx, [dosfn + 2]
        call    sfile
        jnc     .found
.nf:    stc
        ret
.found: mov     [curfn], ax
        mov     [curfn + 2], dx
        mov     ax, [fsize]
        mov     dx, [fsize + 2]
        clc
        ret

; Datei fkey im Verzeichnis DX:AX (keine Unterverzeichnisse)
sfile:  mov     word [kptr], fkey
        push    word [fklen]
        pop     word [klen]
        call    search
        jc      .r
        test    byte [fattr], 0x10
        jz      .r
        stc
.r:     ret

; [kptr]/[klen] im Verzeichnis mit Fnode DX:AX suchen
; -> CF = 0: DX:AX = Fnode, fsize, fattr
search:
        mov     bx, NODE
        call    read
        cmp     word [NODE], 0x0AAE     ; Kennung F7E40AAEh
        jne     bad
        cmp     word [NODE + 2], 0xF7E4
        jne     bad
        mov     ax, [NODE + 72]         ; Wurzel-Dnode (Eintrag im Fnode)
        mov     dx, [NODE + 74]
.dnode: mov     bx, DNBUF
        mov     cx, 4
.rd:    call    read
        add     bx, 512
        add     ax, 1
        adc     dx, 0
        loop    .rd
        cmp     word [DNBUF], 0x0AAE    ; Kennung 77E40AAEh
        jne     bad
        cmp     word [DNBUF + 2], 0x77E4
        jne     bad
        mov     si, DNBUF + 20
.ent:   mov     al, [si + 2]            ; Kennungen
        test    al, 1                   ; ^A^A (erster Eintrag)
        jnz     .next
        test    al, 8                   ; Schluss: nur noch nach unten
        jnz     .down
        call    compare
        je      .hit
        jb      .down                   ; gesuchter Name kleiner
.next:  mov     ax, [si]
        test    ax, ax
        jz      bad
        add     si, ax
        cmp     si, DNBUF + 2048
        jb      .ent
        jmp     bad
.down:  test    byte [si + 2], 4
        jz      .miss
        mov     bx, [si]                ; Zeiger in den letzten 4 Bytes
        mov     ax, [si + bx - 4]
        mov     dx, [si + bx - 2]
        jmp     .dnode
.miss:  stc
        ret
.hit:   mov     al, [si + 3]
        mov     [fattr], al
        mov     ax, [si + 12]
        mov     [fsize], ax
        mov     ax, [si + 14]
        mov     [fsize + 2], ax
        mov     ax, [si + 4]
        mov     dx, [si + 6]
        clc
        ret

; Schluessel mit dem Namen im Eintrag SI vergleichen (a-z wie A-Z);
; Flags: JE gleich, JB Schluessel kleiner
compare:
        push    si
        mov     cl, [si + 30]           ; Laenge im Eintrag
        xor     ch, ch
        lea     di, [si + 31]
        mov     si, [kptr]
        mov     dx, [klen]
.c:     jcxz    .endn
        test    dx, dx
        jz      .endk
        lodsb
        mov     ah, [di]
        inc     di
        call    upc
        xchg    al, ah
        call    upc
        xchg    al, ah
        dec     cx
        dec     dx
        cmp     al, ah
        je      .c
        jmp     .out
.endn:  test    dx, dx                  ; Eintrag zu Ende
        jz      .out                    ; beide: gleich (ZF von test)
        mov     al, 1                   ; Schluessel laenger -> groesser
        cmp     al, 0
        jmp     .out
.endk:  mov     al, 0                   ; Schluessel zu Ende -> kleiner
        cmp     al, 1
.out:   pop     si
        ret

upc:    cmp     al, 'a'
        jb      .r
        cmp     al, 'z'
        ja      .r
        sub     al, 32
.r:     ret

; ---- Datei lesen -------------------------------------------------------------
; Datei curfn (Groesse cursz) ab tseg:0000 lesen
loadfile:
        mov     ax, [fsize]
        mov     [left], ax
        mov     ax, [fsize + 2]
        mov     [left + 2], ax
        mov     ax, [curfn]
        mov     dx, [curfn + 2]
        mov     bx, NODE
        call    read
        mov     bp, NODE
        mov     di, 56                  ; Kopf im Fnode
        mov     cx, 64                  ; Eintraege
        mov     byte [depth], 0
        xor     ax, ax
        mov     [fpos], ax              ; Dateisektor des naechsten Bereichs
        mov     [fpos + 2], ax
        call    walk
        xor     ax, ax
        mov     es, ax
        ret

; Bereichsbaum im Knoten BP (Kopf BP+DI, Eintraege BP+CX) ablaufen
walk:
        mov     al, [bp + di + 5]       ; benutzte Eintraege (SS = 0)
        xor     ah, ah
        mov     si, bp
        add     si, cx
        test    byte [bp + di], 0x80    ; innerer Knoten?
        jnz     .inner
        mov     di, ax                  ; Blatt: (Dateisektor, Laenge, Platte)
.leaf:  test    di, di
        jz      .ret
        mov     ax, [si]                ; Bereiche lueckenlos? Sonst liefe
        cmp     ax, [fpos]              ; der Kernel verschoben an (18.12.2026)
        jne     bad
        mov     ax, [si + 2]
        cmp     ax, [fpos + 2]
        jne     bad
        mov     cx, [si + 4]            ; Laenge (unter 64 K)
        cmp     word [si + 6], 0
        jne     bad
        add     [fpos], cx
        adc     word [fpos + 2], 0
        mov     ax, [si + 8]
        mov     dx, [si + 10]
        jcxz    .nx
.sec:   call    rdsec
        add     ax, 1
        adc     dx, 0
        loop    .sec
.nx:    add     si, 12
        dec     di
        jmp     .leaf
.inner: mov     di, ax                  ; (Dateisektor, Anode)
        inc     byte [depth]
        cmp     byte [depth], MAXDEP
        ja      bad
.in2:   test    di, di
        jz      .up
        push    bp
        push    si
        push    di
        mov     ax, [si + 4]
        mov     dx, [si + 6]
        add     bp, 512                 ; Puffer der naechsten Tiefe
        xor     bx, bx
        mov     es, bx
        mov     bx, bp
        call    read
        cmp     word [bp], 0x0AAE       ; Kennung 37E40AAEh
        jne     bad
        cmp     word [bp + 2], 0x37E4
        jne     bad
        mov     di, 12
        mov     cx, 20
        call    walk
        pop     di
        pop     si
        pop     bp
        add     si, 8
        dec     di
        jmp     .in2
.up:    dec     byte [depth]
.ret:   ret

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

kname     db "ATDOS   SYS"
kdos      db "DOS"
ksys      db "SYSTEM"
msg_load  db "AT-DOS ", ATDOS_VER, " wird geladen (HPFS)", 13, 10, 0
msg_nokrn db "ATDOS.SYS fehlt", 0
msg_bad   db "HPFS besch", 0x84, "digt", 0

        align 4
rootfn    dd 0
dosfn     dd 0
curfn     dd 0
fsize     dd 0
left      dd 0
fpos      dd 0
mu_ss     dw 0
mu_sp     dw 0
res       dw 0
res2      dw 0
tseg      dw 0
kptr      dw 0
klen      dw 0
fklen     dw 0
in_mu     db 0
mode      db 0
depth     db 0
fattr     db 0
nm83      times 11 db 0
fkey      times 12 db 0

        times 8192-($-$$) db 0
