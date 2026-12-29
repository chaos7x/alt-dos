; SPDX-License-Identifier: GPL-2.0-or-later
; AT-DOS 7.x - Startblock fuer NTFS-Partitionen (Sektoren 0-15 = $Boot, 8 KB)
;
; Wird vom MBR nach 0000:7C00 geladen, DL = BIOS-Laufwerk. Die Bytes 3..53h
; (BPB, Lage der MFT, Seriennummer) gehoeren dem Dateisystem; SYS ersetzt nur
; den Code und zieht die Kopien des ersten Sektors nach.
;
; Sektor 0 verlegt sich nach 0000:B000 und holt die Sektoren 1-15 dahinter.
; Der Rest sucht ATDOS.SYS im Stamm (B-Baum $I30), sammelt die Stuecke seines
; Inhalts - auch ueber eine Attributliste, wenn Datei oder MFT stark
; zerstueckelt sind -, laedt es nach 1000:0000 und springt mit DL = Laufwerk
; hinein. Der Startsektor bleibt bei 0000:7C00 stehen, loader.asm liest dort
; die Seriennummer (Byte 48h).
;
; Komprimiert oder verschluesselt darf ATDOS.SYS nicht sein. Das Protokoll
; ($LogFile) wird nicht nachgespielt, das macht der Kernel beim Einhaengen.
; Lesen wie hpfsboot.asm: CHS mit der Geometrie des BIOS, ueber Zylinder 1023
; per INT 13h/42h. 386-Befehle, 16 Bit. Eigener Code; Aufbau von NTFS wie in
; kernel7/ntfs.c, mit dem Startcode von Windows hat er nichts gemein.

%include "atver.inc"
cpu 386
bits 16
org 0xB000

KSEG    equ 0x1000
MRUN    equ 0x0600              ; Stuecke der MFT: dd LCN, Cluster
FRUN    equ 0x3600              ; Stuecke der Datei
TRUN    equ 0x6600              ; Stuecke einer Attributliste
STACK   equ 0x7C00
RBUF    equ 0xD000              ; Satz der MFT, bis 4 KB
IBUF    equ 0xE000              ; Block eines Verzeichnisses, bis 4 KB
LBUF    equ 0xF000              ; Attributliste, bis 4 KB

        jmp     short start
        nop
oem         db "NTFS    "
bps         dw 512
spc         db 1
            times 0x18-($-$$) db 0
spt         dw 63
heads       dw 16
hidden      dd 0
            times 0x30-($-$$) db 0
mftlcn      dd 0, 0
mirrlcn     dd 0, 0
crec        db 0
            times 0x54-($-$$) db 0

start:
        cli
        xor     ax, ax
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     sp, STACK
        sti
        cld
        mov     si, 0x7C00
        mov     di, 0xB000
        mov     cx, 256
        rep     movsw
        jmp     0:reloc
reloc:
        mov     [drive], dl
        mov     ah, 0x08                ; Geometrie vom BIOS
        int     0x13
        jc      .geo_bpb
        and     cx, 0x3F
        jz      .geo_bpb
        mov     [spt], cx
        mov     dl, dh
        xor     dh, dh
        inc     dx
        mov     [heads], dx
.geo_bpb:
        push    ds                      ; 08h setzt bei manchem BIOS ES:DI
        pop     es
        mov     eax, 1
        mov     bx, 0xB200
.sec:   call    read
        add     bx, 512
        inc     ax
        cmp     al, 16
        jb      .sec
        jmp     main

; einen Sektor lesen: EAX = Sektor in der Partition, ES:BX = Ziel. Erhaelt
; alle Register
read:   pushad
        add     eax, [hidden]
        mov     di, 4                   ; Versuche
.again: pushad
        xor     edx, edx
        movzx   ecx, word [spt]
        div     ecx
        inc     dx
        push    dx
        xor     edx, edx
        mov     cx, [heads]
        div     ecx                     ; EAX = Zylinder, DX = Kopf
        pop     cx                      ; CL = Sektor ab 1
        cmp     eax, 1024               ; ueber CHS nicht erreichbar
        jae     .lba
        mov     ch, al
        shl     ah, 6
        or      cl, ah
        mov     dh, dl
        mov     dl, [drive]
        mov     ax, 0x0201
        int     0x13
        jmp     .done
.lba:   popad                           ; INT 13h/42h (EDD), nur hier
        pushad
        push    dword 0                 ; Auftrag auf dem Stapel (SS = DS = 0)
        push    eax
        push    es
        push    bx
        push    word 1
        push    word 16
        mov     si, sp
        mov     dl, [drive]
        mov     ah, 0x42
        int     0x13
        lea     sp, [si + 16]
.done:  popad
        jnc     .ok
        pushad
        xor     ax, ax
        mov     dl, [drive]
        int     0x13
        popad
        dec     di
        jnz     .again
        mov     si, msg_err
        jmp     fail
.ok:    popad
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

msg_err   db "Lesefehler", 0
drive     db 0x80

%if ($ - $$) > 510
%error "Sektor 0 zu gross"
%endif
        times 510-($-$$) db 0
        dw 0xAA55

; ---- ab Sektor 1 -------------------------------------------------------------
main:
        mov     si, msg_load
.p:     lodsb
        test    al, al
        jz      .p2
        mov     ah, 0x0E
        mov     bx, 0x0007
        int     0x10
        jmp     .p
.p2:
        movsx   ecx, byte [spc]         ; ueber 80h: Zweierpotenz
        mov     eax, ecx
        cmp     cl, 0x80
        je      .p80
        test    cl, cl
        jns     .spc
        neg     cl
        mov     eax, 1
        shl     eax, cl
        jmp     .spc
.p80:   mov     eax, 128
.spc:   mov     [nspc], eax
        mov     cl, [crec]              ; Groesse eines Satzes: Cluster oder 2^-n
        test    cl, cl
        js      .neg
        movzx   ecx, cl
        mul     ecx
        jmp     .rs
.neg:   neg     cl
        mov     eax, 1
        shl     eax, cl
        shr     eax, 9
.rs:    dec     eax                     ; 1 bis 8 Sektoren
        cmp     eax, 7
        ja      bad
        inc     eax
        mov     [rsec], eax

        mov     eax, [mftlcn]           ; Anfang der MFT, dann alle Stuecke
        mov     [MRUN], eax
        mov     dword [MRUN + 4], 0x1000
        mov     word [mend], MRUN + 8
        xor     eax, eax
        call    getrec
        mov     word [tab], mend
        mov     word [first], MRUN
        mov     word [wtype], 0x80
        call    collect
        jc      bad

        mov     eax, 5                  ; Stammverzeichnis
        call    getrec
        mov     word [tab], fend
        mov     word [first], FRUN
        mov     word [wtype], 0x90
        call    collect
        jc      bad
        cmp     byte [si + 8], 0
        jne     bad
        add     si, [si + 20]
        mov     eax, [si + 8]           ; Groesse eines Blocks
        cmp     eax, 4096
        ja      bad
        shr     eax, 9
        jz      bad
        mov     [isec], eax
        lea     bx, [si + 16]
        add     bx, [bx]
        mov     si, bx
        call    scan
        jc      .child
        jmp     found
.child: push    eax                     ; EAX = Block darunter
        mov     eax, 5
        call    getrec
        mov     word [wtype], 0xA0
        call    collect
        pop     eax
        jc      bad
        mov     cx, 10                  ; tiefer ist kein Baum
.down:  push    cx
        mov     edx, [nspc]             ; Bloecke zaehlen in Clustern, bei
        cmp     edx, [isec]             ; groesseren Clustern in Sektoren
        jbe     .cl
        mov     edx, 1
.cl:    mul     edx
        mov     ecx, [isec]
        mov     bx, IBUF
        mov     bp, FRUN
        call    stream
        mov     bx, IBUF
        cmp     dword [bx], 'INDX'
        jne     bad
        mov     cx, [isec]
        call    fixup
        mov     si, IBUF + 24
        add     si, [si]
        call    scan
        pop     cx
        jnc     found
        loop    .down
        jmp     bad

; EAX = Satz von ATDOS.SYS
found:  call    getrec
        mov     word [wtype], 0x80
        call    collect
        jc      bad
        cmp     byte [resid], 0
        je      bad
        mov     si, msg_comp
        cmp     word [aflags], 0
        jne     fail
        mov     eax, [fsize]
        cmp     eax, 0x88000            ; bis unter die EBDA
        ja      bad
        add     eax, 511
        shr     eax, 9
        jz      bad
        mov     ecx, eax
        xor     eax, eax
        mov     dx, KSEG
.sec:   push    ecx
        mov     es, dx
        mov     ecx, 1
        xor     bx, bx
        mov     bp, FRUN
        call    stream
        add     dx, 0x20
        inc     eax
        pop     ecx
        dec     ecx
        jnz     .sec
        mov     dl, [drive]
        jmp     KSEG:0

bad:    mov     si, msg_bad
        jmp     fail

; ---- Lesen ueber die Stuecke -------------------------------------------------
; ECX Sektoren ab Sektor EAX des Inhalts, dessen Stuecke bei BP stehen
; (Ende: LCN 0 und Laenge 0), nach ES:BX. Erhaelt alle Register
stream: pushad
.next:  push    eax
        mov     di, bp
.run:   mov     edx, [di + 4]
        test    edx, edx
        jz      bad
        imul    edx, [nspc]
        cmp     eax, edx
        jb      .in
        sub     eax, edx
        add     di, 8
        jmp     .run
.in:    mov     edx, [di]
        cmp     edx, -1                 ; Luecke
        je      bad
        imul    edx, [nspc]
        add     eax, edx
        call    read
        pop     eax
        inc     eax
        add     bx, 512
        dec     ecx
        jnz     .next
        popad
        ret

; Satz EAX der MFT nach RBUF
getrec: pushad
        mul     dword [rsec]
        mov     ecx, [rsec]
        mov     bx, RBUF
        mov     bp, MRUN
        mov     di, [mend]              ; Ende der Liste
        mov     dword [di + 4], 0
        call    stream
        cmp     dword [bx], 'FILE'
        jne     bad
        test    byte [bx + 22], 1       ; belegt?
        jz      bad
        mov     cx, [rsec]
        call    fixup
        popad
        ret

; Pruefnummern: BX = Puffer, CX = Sektoren
fixup:  mov     si, [bx + 4]
        inc     cx
        cmp     [bx + 6], cx
        jne     bad
        cmp     si, 512 - 2 * 9
        ja      bad
        add     si, bx
        lodsw
        mov     dx, ax
        lea     di, [bx + 510]
        dec     cx
.s:     cmp     [di], dx
        jne     bad
        lodsw
        mov     [di], ax
        add     di, 512
        loop    .s
        ret

; ---- Attribute ---------------------------------------------------------------
; Attribut [wtype] mit Nummer [winst] (FFFFh: egal) in RBUF -> SI, CF = fehlt
fattr:  mov     si, RBUF
        add     si, [si + 20]
.a:     cmp     si, RBUF + 4096 - 24
        ja      bad
        mov     eax, [si]
        cmp     eax, -1
        je      .no
        cmp     ax, [wtype]
        jne     .n
        cmp     al, 0x80                ; nur der Inhalt ohne Namen
        jne     .i
        cmp     byte [si + 9], 0
        jne     .n
.i:     mov     ax, [winst]
        cmp     ax, 0xFFFF
        je      .yes
        cmp     ax, [si + 14]
        je      .yes
.n:     mov     ax, [si + 4]
        cmp     ax, 24
        jb      bad
        cmp     ax, 4096
        ja      bad
        add     si, ax
        jmp     .a
.yes:   clc
        ret
.no:    stc
        ret

; Alle Stuecke des Attributs [wtype] der Datei in RBUF in die Liste ab [first],
; deren Ende bei [[tab]] steht. SI = zuletzt gefundenes Teil, CF = keins da
collect:
        mov     byte [any], 0
        mov     word [llen], 0
        mov     word [winst], 0xFFFF
        push    word [wtype]            ; erst die Attributliste retten
        mov     word [wtype], 0x20
        call    fattr
        jc      .nolist
        mov     ecx, [si + 16]
        cmp     byte [si + 8], 0
        jne     .far
        cmp     ecx, 4096
        ja      bad
        mov     [llen], cx
        add     si, [si + 20]
        mov     di, LBUF
        rep     movsb
        jmp     .nolist
.far:   mov     ecx, [si + 48]
        cmp     ecx, 4096
        ja      bad
        mov     [llen], cx
        mov     di, TRUN
        call    runs
        add     ecx, 511
        shr     ecx, 9
        xor     eax, eax
        mov     bx, LBUF
        mov     bp, TRUN
        call    stream
.nolist:
        pop     word [wtype]
        call    fattr                   ; dann, was der Satz selbst hat
        jc      .list
        cmp     byte [si + 8], 0
        je      .first
        cmp     dword [si + 16], 0
        jne     .list
.first: call    take
.list:  mov     bp, LBUF
.e:     mov     ax, bp
        sub     ax, LBUF
        cmp     ax, [llen]
        jae     .end
        mov     ax, [bp + 4]
        cmp     ax, 24
        jb      bad
        push    ax
        mov     ax, [bp]
        cmp     ax, [wtype]
        jne     .n
        cmp     al, 0x80
        jne     .t
        cmp     byte [bp + 6], 0
        jne     .n
.t:     cmp     dword [bp + 8], 0       ; der Anfang ist vielleicht schon da
        jne     .get
        cmp     byte [any], 0
        jne     .n
.get:   mov     eax, [bp + 16]
        call    getrec
        mov     ax, [bp + 24]
        mov     [winst], ax
        call    fattr
        jc      bad
        call    take
.n:     pop     ax
        add     bp, ax
        jmp     .e
.end:   cmp     byte [any], 1           ; CF = 1, wenn 0
        ret

; das Teil bei SI in die Liste
take:   mov     bx, [tab]
        cmp     byte [any], 0
        jne     .more
        mov     byte [any], 1
        mov     di, [first]
        mov     [bx], di
        mov     al, [si + 8]
        mov     [resid], al
        mov     ax, [si + 12]
        mov     [aflags], ax
        mov     eax, [si + 48]
        mov     [fsize], eax
.more:  cmp     byte [si + 8], 0
        je      .r
        mov     di, [bx]
        call    runs
        mov     [bx], di
.r:     ret

; Stuecke des Teils bei SI ab DI ablegen, DI = neues Ende (dort steht 0)
runs:   pushad
        mov     bp, di
        add     si, [si + 32]
        xor     edx, edx                ; LCN
.r:     mov     cl, [si]
        test    cl, cl
        jz      .end
        cmp     bp, TRUN + 0x1F0
        ja      bad
        cmp     bp, TRUN
        jae     .room
        cmp     bp, FRUN + 0x2FF0
        ja      bad
        cmp     bp, FRUN
        jae     .room
        cmp     bp, MRUN + 0x2FF0
        ja      bad
.room:  inc     si
        push    cx
        and     cl, 15
        call    num
        pop     cx
        test    eax, eax
        jle     bad
        mov     [ds:bp + 4], eax
        mov     dword [ds:bp], -1       ; Luecke, wenn keine Lage folgt
        shr     cl, 4
        jz      .hole
        call    num
        add     edx, eax
        mov     [ds:bp], edx
.hole:  add     bp, 8
        jmp     .r
.end:   mov     dword [ds:bp + 4], 0
        mov     [rend], bp
        popad
        mov     di, [rend]
        ret

; Zahl mit Vorzeichen aus CL Byte bei SI -> EAX, SI dahinter
num:    push    bx
        xor     ch, ch
        mov     bx, cx
        xor     eax, eax
        test    cl, cl
        jz      .r
        movsx   eax, byte [bx + si - 1]
.b:     dec     bx
        jz      .e
        shl     eax, 8
        mov     al, [bx + si - 1]
        jmp     .b
.e:     add     si, cx
.r:     pop     bx
        ret

; ---- Verzeichnis -------------------------------------------------------------
; Eintraege ab SI: CF = 0: EAX = Satz der Datei; CF = 1: EAX = Block darunter.
; Gibt es keinen, haelt der Start an
scan:   test    byte [si + 12], 2       ; der letzte
        jnz     .below
        mov     di, kname
        movzx   cx, byte [si + 80]
        lea     bx, [si + 82]
.c:     mov     al, [di]
        test    al, al
        jz      .kend
        jcxz    .next                   ; Name zu Ende: Schluessel groesser
        mov     dx, [bx]
        cmp     dx, 'a'
        jb      .up
        cmp     dx, 'z'
        ja      .up
        sub     dx, 32
.up:    xor     ah, ah
        cmp     ax, dx
        jb      .below
        ja      .next
        inc     di
        add     bx, 2
        dec     cx
        jmp     .c
.kend:  test    cx, cx
        jnz     .below
        mov     eax, [si]
        clc
        ret
.next:  mov     ax, [si + 8]
        cmp     ax, 16
        jb      bad
        add     si, ax
        jmp     scan
.below: test    byte [si + 12], 1
        jz      .no
        add     si, [si + 8]
        mov     eax, [si - 8]
        stc
        ret
.no:    mov     si, msg_nokrn
        jmp     fail

kname     db "ATDOS.SYS", 0
msg_load  db "AT-DOS ", ATDOS_VER, " wird geladen (NTFS)", 13, 10, 0
msg_nokrn db "ATDOS.SYS fehlt", 0
msg_comp  db "ATDOS.SYS ist komprimiert (SYS)", 0
msg_bad   db "NTFS besch", 0x84, "digt (CHKDSK)", 0

align 4
nspc      dd 0
rsec      dd 0
isec      dd 0
fsize     dd 0
mend      dw 0
fend      dw 0
tab       dw 0
first     dw 0
wtype     dw 0
winst     dw 0
llen      dw 0
rend      dw 0
aflags    dw 0
resid     db 0
any       db 0

%if ($ - $$) > 8192
%error "Startblock zu gross"
%endif
        times 8192-($-$$) db 0
