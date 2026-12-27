; SPDX-License-Identifier: GPL-2.0-or-later
; FMPDRV.EXE - ReelMagic-Treiber fuer die DOS-Box (docs/REELMAGIC.md)
;
; Spiele fuer die MPEG-Karte ReelMagic (Sigma Designs) suchen zwei Treiber:
; RMDEV.SYS (INT 2Fh, AX = 98xxh) und FMPDRV.EXE (ein freier Vektor ab 80h,
; die Routine beginnt mit "FMPDriver"). Dieses kleine TSR beantwortet beide
; und reicht jeden Aufruf an das Box-Modul VRMAGIC.SYS weiter; den Film
; zeigt RMAGIC.EXE. Schnittstelle nachgelesen in RMDOS_API.md und
; reelmagic_driver.cpp von github.com/jrdennisoss/dosboxrm (GPL-2.0-or-later),
; Code neu geschrieben.
;
; Aufruf: FMPDRV      laden (noch einmal: ohne Wirkung)
;         FMPDRV /u   Treiber abmelden (INT 2Fh bleibt, wie bei RMDEV.SYS)
bits 16
cpu 386

RM_PORT equ     9800h
RM_SIGN equ     524Dh
C_OPEN  equ     1
C_UNLOAD equ    0Dh
C_POLL  equ     0FEh
C_ABORT equ     0FDh
C_RESET equ     0FCh
C_VOL   equ     0FBh
NCB     equ     4

; ---- Kopf: Abbild wie ein .COM (CS = DS = PSP) -------------------------
        org     0
hdr:    db      'MZ'
        dw      (fend - hdr) & 511, (fend - hdr + 511) / 512
        dw      0, 2                    ; keine Relokationen, Kopf 32 Byte
        dw      50h, 0FFFFh             ; Stapel
        dw      0FFF0h, stk - B         ; SS:SP
        dw      0, init - B, 0FFF0h     ; IP, CS
        dw      1Ch, 0
        times   32 - ($ - hdr) db 0
B       equ     hdr + 32 - 100h         ; Marke - B = Offset im PSP-Segment
%define O(x) ((x) - B)

; ---- FMPDriver-Vektor --------------------------------------------------
fmp:    jmp     short fmp_go            ; EB 1A
        db      9, 'FMPDriver', 0
        db      13, 'ReelMagic(TM)', 0
fmp_go: sti
        cld
        push    bp
        mov     bp, sp
        push    ds
        push    es
        push    si
        push    di
        push    cs
        pop     ds
        push    cs
        pop     es
        mov     [O(blk.cmd)], bh
        mov     [O(blk.handle)], bl
        mov     [O(blk.sub)], cx
        mov     [O(blk.p1)], ax
        mov     [O(blk.p2)], dx
        cmp     bh, C_OPEN
        jne     .run
        call    getpath
.run:   call    exec
        cmp     byte [O(blk.st)], 1
        jne     .done
        call    wait_open
.done:  mov     al, [O(blk.cmd)]
        cmp     al, C_UNLOAD
        jne     .n0
        call    unhook
        jmp     .nu
.n0:    cmp     al, 0Eh                 ; Ruecksetzen: kein Rueckruf mehr
        jne     .n1
        and     dword [O(cbptr)], 0
        and     word [O(cbtype)], 0
        jmp     .nu
.n1:    cmp     al, 0Bh                 ; Rueckruf anmelden
        jne     .nu
        push    word [O(blk.p1)]
        pop     word [O(cbptr)]
        push    word [O(blk.p2)]
        pop     word [O(cbptr)+2]
        push    word [O(blk.sub)]
        pop     word [O(cbtype)]
.nu:    movzx   cx, byte [O(blk.ncb)]
        push    word [O(blk.rlo)]
        push    word [O(blk.rhi)]
        or      cx, cx
        jz      .ret
        ; Liste auf den Stapel (der Rueckruf darf den Treiber selbst rufen),
        ; der letzte Eintrag zuerst - so kommt der erste zuerst herunter
        push    dword [O(cbptr)]
        push    word [O(cbtype)]
        mov     bx, cx                  ; Anzahl
        mov     si, cx
        shl     si, 3
        add     si, O(blk.cb) - 8
.cp:    push    word [si+6]             ; p2
        push    word [si+4]             ; p1
        push    word [si+2]             ; Handle
        push    word [si]               ; Befehl
        sub     si, 8
        loop    .cp
        ; [bp-2] DS, [bp-4] ES, -6 SI, -8 DI, -10 AX, -12 DX, -16 Zeiger,
        ; -18 Art, darunter die Eintraege
.next:  push    bx
        mov     ds, [bp-2]              ; Register des Programms
        mov     es, [bp-4]
        mov     si, [bp-6]
        mov     di, [bp-8]
        cmp     word [bp-18], 2000h
        je      .stk
        mov     bx, sp
        mov     ax, [ss:bx+6]           ; Art 0: BH Befehl, BL Handle,
        mov     dx, [ss:bx+8]           ; AX, DX Werte
        mov     cx, [ss:bx+2]
        mov     bx, [ss:bx+4]
        mov     bh, cl
        xor     cx, cx
        push    bp
        call    far [bp-16]
        pop     bp
        jmp     .back
.stk:   mov     bx, sp                  ; Art 2000h: vier Worte ueber der
        push    word [ss:bx+8]          ; Ruecksprungadresse
        push    word [ss:bx+6]
        push    word [ss:bx+4]
        push    word [ss:bx+2]
        xor     ax, ax
        xor     bx, bx
        xor     cx, cx
        xor     dx, dx
        call    far [bp-16]
        add     sp, 8
.back:  sti
        cld
        pop     bx
        add     sp, 8
        dec     bx
        jnz     .next
        add     sp, 6
.ret:   pop     dx
        pop     ax
        pop     di
        pop     si
        pop     es
        pop     ds
        pop     bp
        xor     bx, bx
        xor     cx, cx
        iret

; Block ausfuehren (DS = CS)
exec:   mov     dx, RM_PORT + 2
        mov     ax, cs
        out     dx, ax
        mov     dx, RM_PORT
        mov     ax, O(blk)
        out     dx, ax
        ret

; Oeffnen dauert (der Spieler startet, liest die Datei an): abgeben und
; weiter fragen, hoechstens 15 s
wait_open:
        push    es
        push    40h
        pop     es
        mov     di, [es:6Ch]
.w:     mov     ax, 1680h
        int     2Fh
        mov     byte [O(blk.cmd)], C_POLL
        call    exec
        cmp     byte [O(blk.st)], 1
        jne     .ok
        mov     ax, [es:6Ch]
        sub     ax, di
        cmp     ax, 273
        jb      .w
        mov     byte [O(blk.cmd)], C_ABORT
        call    exec
.ok:    pop     es
        ret

; Dateiname DX:AX -> blk.path mit Laufwerk und ganzem Pfad. CX Bit 12: das
; erste Byte ist die Laenge.
getpath:
        mov     si, ax
        mov     ds, dx
        mov     di, O(name)
        mov     dx, cx
        mov     cx, 79
        test    dh, 10h
        jz      .z
        lodsb
        cmp     al, cl
        jae     .z
        mov     cl, al
.z:     jcxz    .e
.c:     lodsb
        or      al, al
        jz      .e
        stosb
        loop    .c
.e:     xor     al, al
        stosb
        push    cs
        pop     ds
        mov     si, O(name)             ; Rest nach "/" gehoert nicht dazu
        xor     bx, bx
.s:     lodsb
        cmp     al, '/'
        jne     .n
        lea     bx, [si-1]
.n:     or      al, al
        jnz     .s
        or      bx, bx
        jz      .t
        mov     byte [bx], 0
.t:     mov     si, O(name)
        mov     di, O(full)
        mov     ah, 60h                 ; ganzer Name
        int     21h
        mov     si, O(full)
        jnc     .k
        mov     si, O(name)
.k:     push    cs
        pop     es
        mov     di, O(blk.path)
        mov     cx, 79
        rep     movsb
        ret

; Vektor abmelden, wenn er noch unserer ist
unhook: movzx   bx, byte [O(vec)]
        or      bx, bx
        jz      .r
        shl     bx, 2
        push    es
        push    0
        pop     es
        cmp     word [es:bx], O(fmp)
        jne     .p
        mov     ax, cs
        cmp     [es:bx+2], ax
        jne     .p
        push    dword [O(oldv)]
        pop     dword [es:bx]
        mov     byte [O(vec)], 0
.p:     pop     es
.r:     and     dword [O(cbptr)], 0
        ret

; Vektor belegen -> AL = Nummer, 0 = keiner frei (DS = CS)
hook:   mov     al, [O(vec)]
        or      al, al
        jnz     .r
        push    es
        push    0
        pop     es
        mov     bx, 80h * 4
.s:     cmp     word [es:bx+2], 0F000h  ; frei: 0 oder der IRET im BIOS
        je      .f
        cmp     dword [es:bx], 0
        je      .f
        add     bx, 4
        cmp     bx, 400h
        jb      .s
        pop     es
        xor     al, al
        ret
.f:     push    dword [es:bx]
        pop     dword [O(oldv)]
        cli
        mov     word [es:bx], O(fmp)
        mov     [es:bx+2], cs
        sti
        pop     es
        shr     bx, 2
        mov     [O(vec)], bl
        mov     al, bl
.r:     ret

; ---- INT 2Fh, AX = 98xxh: RMDEV.SYS ------------------------------------
i2f:    cmp     ah, 98h
        je      .us
        jmp     far [cs:O(old2f)]
.us:    push    ds
        push    cs
        pop     ds
        cmp     al, 0
        je      .q
        cmp     al, 1
        je      .set
        cmp     al, 3
        je      .dir
        cmp     al, 1Eh
        je      .res
        cmp     al, 0FFh
        je      .res
        cmp     al, 0F0h                ; eigen: neu anmelden -> AL Vektor
        je      .hook
.out:   pop     ds
        iret
.hook:  push    bx
        call    hook
        pop     bx
        mov     ah, 0A7h                ; Kennung
        jmp     .out
.res:   push    dx
        mov     byte [O(blk.cmd)], C_RESET
        call    exec
        pop     dx
        xor     ax, ax
        jmp     .out
.dir:   push    es                      ; DX:BX = Pfad mit "\" am Ende
        push    si
        push    di
        mov     es, dx
        mov     di, bx
        mov     si, O(dir)
.d:     lodsb
        mov     [es:di], al
        inc     di
        or      al, al
        jnz     .d
        pop     di
        pop     si
        pop     es
        xor     ax, ax
        jmp     .out
.q:     push    si
        cmp     bx, 1Eh                 ; (1Eh: AX bleibt)
        jae     .q1
        mov     si, bx
        add     si, si
        cmp     word [O(qtab)+si], 0FFFFh
        je      .q1
        mov     ax, [O(qtab)+si]
.q1:    pop     si
        jmp     .out
.set:   cmp     bx, 10h                 ; Lautstaerken: nur die des Films
        jb      .out                    ; wirkt (12h, 13h)
        cmp     bx, 1Dh
        ja      .out
        push    si
        push    dx
        mov     si, bx
        add     si, si
        mov     [O(qtab)+si], dx
        mov     byte [O(blk.cmd)], C_VOL
        mov     dx, [O(qtab)+12h*2]
        mov     [O(blk.p1)], dx
        mov     dx, [O(qtab)+13h*2]
        mov     [O(blk.p2)], dx
        push    ax
        call    exec
        pop     ax
        pop     dx
        pop     si
        jmp     .out

align 2, db 0
qtab:   dw      RM_SIGN, 0215h, RM_PORT, 5, 1, 0FFFFh, 11, 1    ; 0-7
        dw      220h, 7, 1, 0FFFFh, 0FFFFh, 0FFFFh, 0FFFFh, 0FFFFh
        dw      100, 100, 100, 100, 100, 100, 100, 100          ; 10h-17h
        dw      0FFFFh, 0FFFFh, 0FFFFh, 0FFFFh, 100, 100        ; 18h-1Dh
old2f:  dd      0
cbptr:  dd      0                       ; Rueckruf des Programms (0Bh)
cbtype: dw      0
oldv:   dd      0                       ; Vektor vorher
vec:    db      0
align 2, db 0
blk:                                    ; struct rm_blk (rmagic.h)
blk.cmd:    db  0
blk.handle: db  0
blk.sub:    dw  0
blk.p1:     dw  0
blk.p2:     dw  0
blk.rlo:    dw  0
blk.rhi:    dw  0
blk.st:     db  0
blk.ncb:    db  0
blk.cb:     times NCB * 8 db 0
blk.path:   times 80 db 0
blk.exe:    times 80 db 0
dir:        times 80 db 0
name:       times 80 db 0
full:       times 128 db 0
resend:

; ---- Laden --------------------------------------------------------------
init:   push    cs
        pop     ds
        cld
        mov     si, 81h                 ; /u ?
.a:     lodsb
        cmp     al, ' '
        je      .a
        cmp     al, 9
        je      .a
        cmp     al, 13
        je      .load
        cmp     al, '/'
        je      .a
        cmp     al, '-'
        je      .a
        or      al, 20h
        cmp     al, 'u'
        je      .unload
        mov     dx, O(m_help)
        jmp     say_err
.unload:
        mov     bx, 80h * 4             ; Treiber suchen wie die Spiele
        push    0
        pop     es
.u:     les     di, [es:bx]
        mov     ax, es
        or      ax, di
        jz      .un
        add     di, 3
        mov     si, O(fmp) + 3
        mov     cx, 9
        repe    cmpsb
        je      .uf
.un:    push    0
        pop     es
        add     bx, 4
        cmp     bx, 400h
        jb      .u
        mov     dx, O(m_none)
        jmp     say_err
.uf:    shr     bx, 2
        mov     [O(.ui)+1], bl
        jmp     short $+2
        mov     bx, C_UNLOAD << 8
        xor     cx, cx
        xor     ax, ax
        xor     dx, dx
.ui:    int     0
        mov     dx, O(m_off)
        jmp     say_ok

.load:  mov     dx, RM_PORT             ; Modul da?
        in      ax, dx
        cmp     ax, RM_SIGN
        mov     dx, O(m_nomod)
        jne     say_err
        mov     ax, 98F0h               ; schon im Speicher?
        int     2Fh
        cmp     ah, 0A7h
        je      .again
        mov     ax, [2Ch]               ; eigener Pfad hinter der Umgebung
        mov     es, ax
        xor     di, di
        xor     al, al
        mov     cx, 7FFFh
.env:   repne   scasb
        scasb
        jne     .env
        add     di, 2
        push    es
        pop     ds
        push    cs
        pop     es
        mov     si, di
        mov     di, O(dir)
        mov     bx, di
        mov     cx, 66
.p:     lodsb
        stosb
        cmp     al, '\'
        jne     .p1
        mov     bx, di
.p1:    or      al, al
        jz      .p2
        loop    .p
.p2:    push    cs
        pop     ds
        mov     byte [bx], 0
        mov     si, O(dir)
        mov     di, O(blk.exe)
.x:     lodsb
        stosb
        or      al, al
        jnz     .x
        dec     di
        mov     si, O(m_exe)
        mov     cx, 11
        rep     movsb
        mov     ax, 3D00h
        mov     dx, O(blk.exe)
        int     21h
        mov     dx, O(m_noexe)
        jc      say_err
        mov     bx, ax
        mov     ah, 3Eh
        int     21h
        call    hook
        or      al, al
        mov     dx, O(m_full)
        jz      say_err
        call    num
        mov     ax, 352Fh
        int     21h
        mov     [O(old2f)], bx
        mov     [O(old2f)+2], es
        mov     dx, O(i2f)
        mov     ax, 252Fh
        int     21h
        mov     dx, O(m_ok)
        mov     ah, 9
        int     21h
        mov     es, [2Ch]               ; Umgebung freigeben
        mov     ah, 49h
        int     21h
        mov     dx, (O(resend) + 15) / 16
        mov     ax, 3100h
        int     21h
.again: or      al, al
        mov     dx, O(m_full)
        jz      say_err
        call    num
        mov     dx, O(m_ok)
say_ok: mov     ah, 9
        int     21h
        mov     ax, 4C00h
        int     21h
say_err:
        mov     ah, 9
        int     21h
        mov     ax, 4C01h
        int     21h

num:    mov     ah, al                  ; AL -> m_nr
        shr     al, 4
        call    .h
        mov     [O(m_nr)], al
        mov     al, ah
        and     al, 15
        call    .h
        mov     [O(m_nr)+1], al
        ret
.h:     cmp     al, 10
        sbb     al, 69h
        das
        ret

m_exe:  db      'RMAGIC.EXE', 0
m_ok:   db      'ReelMagic-Treiber (AT-DOS) an INT '
m_nr:   db      '00h', 13, 10, '$'
m_off:  db      'ReelMagic-Treiber abgemeldet.', 13, 10, '$'
m_none: db      'Der ReelMagic-Treiber ist nicht geladen.', 13, 10, '$'
m_nomod: db     'VRMAGIC.SYS fehlt: DEVICE=VRMAGIC.SYS in die CONFIG.SYS von AT-DOS', 13, 10
        db      'eintragen (oder DEVLOAD VRMAGIC.SYS) und die DOS-Box neu starten.', 13, 10, '$'
m_noexe: db     'RMAGIC.EXE muss neben FMPDRV.EXE stehen.', 13, 10, '$'
m_full: db      'Kein freier Interrupt ab 80h.', 13, 10, '$'
m_help: db      'FMPDRV      ReelMagic-Treiber laden', 13, 10
        db      'FMPDRV /u   abmelden', 13, 10, '$'
fend:
stk     equ     fend + 400h
