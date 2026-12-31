; SPDX-License-Identifier: GPL-2.0-or-later
; BOXSHELL.COM - erster Prozess der DOS-Box von AT-DOS 6.0 (SHELL= in der
; CONFIG.SYS des Startabbilds). Holt sich ueber die Box-Schnittstelle
; (INT E0h) die Befehlszeile, mit der die Box gestartet wurde, startet
; FreeCOM damit (leer: interaktiv mit AUTOEXEC.BAT, sonst /C Befehl) und
; beendet die Box mit dessen Rueckgabewert, sobald FreeCOM endet (EXIT).
;
; Zuvor haengt BOXSHELL die AT-DOS-Laufwerke ab C: als Netzlaufwerke ein:
; CDS-Eintraege mit Flags C000h, INT 2Fh 11xxh (Redirector) geht ueber
; INT E0h 10h an den Kernel (kernel/redir.c). BOXSHELL bleibt als Eltern-
; prozess von FreeCOM im Speicher, der Haken also gueltig.
;
; INT E0h (nur in AT-DOS-Boxen): AH=00h Befehlszeile nach ES:DI (bis 120
; Zeichen, ohne Null) -> CX = Laenge; AH=01h Box beenden, AL = Rueckgabe-
; wert; AH=10h Redirector-Aufruf AL (ZF=1 erledigt, CF/AX Ergebnis);
; AH=11h SDA ist DS:SI; AH=12h -> DX:AX Bitmaske der AT-DOS-Laufwerke;
; AH=13h -> AL = Startlaufwerk der AT-DOS (0 = A:); AH=14h aktuelles
; Laufwerk:Verzeichnis des Aufrufers (8.3) nach ES:DI; AH=15h Programm
; fertig, AL = Rueckgabewert: der Kernel parkt die Box bis zum naechsten
; DOS-Programm des Aufrufers (kehrt dann zurueck) oder beendet sie;
; AH=1Dh -> AL Bit i: Handle i des Box-Tasks umgeleitet; AH=1Eh Handle
; AL (0 lesen, 1/2 schreiben), ES:DI Puffer, CX Bytes -> AX.

%include "atver.inc"             ; ATDOS_VER, ATDOS_OEM (aus VERSION)
cpu 8086
org 100h

        mov     sp, stack_top
        mov     bx, PARAS
        mov     ah, 4Ah                 ; Speicher auf das Noetige kuerzen
        int     21h
        call    go_high                 ; wenn moeglich in eine UMB

        mov     ax, 3100h               ; eigener Kern ATDOSCM.SYS? Der
        int     0E0h                    ; kennt die AT-DOS-Laufwerke selbst
        cmp     ax, 4D43h               ; (DEM), kein Redirector noetig
        jne     .fd
        mov     byte [owncm], 1
        jmp     .ri
.fd:    call    redir_install
.ri:    mov     ah, 13h                 ; Startlaufwerk der AT-DOS,
        int     0E0h                    ; AH = 1: Notstart (F5)
        mov     [nstart], ah
        mov     dl, al                  ; Vorgabe-Laufwerk der Box: das
        push    ax                      ; Startlaufwerk (A: kann jetzt die
        mov     ah, 0Eh                 ; AT-DOS-Diskette sein, ggf. leer)
        int     21h
        pop     ax
        add     al, 'A'
        mov     si, drvpos              ; Laufwerksbuchstaben eintragen
.dl:    mov     bx, [si]
        test    bx, bx
        jz      .dd
        mov     [bx], al
        inc     si
        inc     si
        jmp     .dl
.dd:    cmp     byte [owncm], 0
        jne     .dd2
        call    other_dos               ; MS-DOS u. a. statt FreeDOS?
.dd2:
        call    setver_load             ; liest in envbuf, daher zuerst
        call    build_env
        cmp     byte [nstart], 0        ; Notstart: ohne AUTOEXEC.BAT
        jne     .noab
        call    ab_merge                ; PATH/SET/PROMPT aus AUTOEXEC.BAT
.noab:
        mov     ax, [2Ch]               ; eigene Umgebung wird nicht mehr
        test    ax, ax                  ; gebraucht (Kinder bekommen envbuf)
        jz      .noenv
        mov     es, ax
        mov     ah, 49h
        int     21h
.noenv:
        mov     ax, cs
        mov     bx, envbuf
        mov     cl, 4
        shr     bx, cl
        add     ax, bx
        mov     [2Ch], ax

next:   cmp     byte [owncm], 0
        jne     .ns
        call    cds_sync                ; (nach dem Parken: naechstes Programm)
.ns:
        mov     byte [kauto], 0
        push    cs
        pop     es
        mov     di, cmd
        xor     ah, ah                  ; Befehlszeile der Box
        int     0E0h
        push    cx
        jcxz    .cwd                    ; /C: Bildschirm leeren - die Box
        mov     ax, 0003h               ; gibt beim Ende nur die Ausgabe
        int     10h                     ; des Programms an CMD zurueck
.cwd:   call    goto_cwd
        pop     cx
        call    get_pname               ; DOSBOX.INI: Einstellungen fuer
        call    ini_apply               ; dieses Programm
        jcxz    .viacom
        call    direct                  ; .COM/.EXE: ohne FreeCOM
        jnc     .run
.viacom:
        mov     si, t_cmd               ; "X:\DOS\MDOS\ /E:1024 /C befehl"
        mov     di, tail + 1
        call    copystr
        jcxz    .inter
        jmp     .c2
.inter: mov     dx, t_hello             ; interaktiv: Meldung, dazu
        cmp     byte [notfd], 0
        je      .ih0
        mov     dx, t_hello2
.ih0:   cmp     byte [owncm], 0
        je      .ih
        mov     dx, t_hello3
.ih:
        mov     ah, 9                   ; X:\AUTOEXEC.BAT, wenn es sie gibt
        int     21h                     ; (gehoert der DOS-Box)
        dec     di                      ; "/C " wieder weg
        dec     di
        dec     di
        cmp     byte [nok], 0           ; COMMAND.COM vor DOS 6.0 kennt
        jne     .c1                     ; kein /K (der Pfad gaelte als
        cmp     byte [nstart], 0        ; Notstart: ohne AUTOEXEC.BAT
        jne     .c1
        mov     dx, t_autoexec          ; Suchpfad - Umgebung weg)
        mov     ax, 4300h
        int     21h
        jc      .c1
        mov     si, t_kauto
        cmp     byte [mdos_miss], 0     ; setzt die AUTOEXEC.BAT den PATH
        je      .kk                     ; ohne sie: ueber BOXAUTO.BAT,
        mov     si, t_kbox              ; die es danach wieder anhaengt
.kk:    call    copystr
        mov     byte [kauto], 1
        mov     si, t_autoexec
        call    copystr
        cmp     byte [mdos_miss], 0
        je      .c1
        mov     si, t_bpath
        call    copystr
.c1:    xor     cx, cx
.c2:    mov     si, cmd                 ; Befehl anhaengen (cx Zeichen)
        rep     movsb
        mov     al, 13
        stosb
        mov     ax, di
        sub     ax, tail + 2
        mov     [tail], al
        mov     dx, t_comspec

.run:   mov     ax, cs                  ; Umgebung mit MDOS=
        mov     bx, envbuf
        mov     cl, 4
        shr     bx, cl
        add     ax, bx
        cmp     byte [kauto], 0         ; ohne /K: mit PATH/SET/PROMPT
        jne     .pb                     ; aus der AUTOEXEC.BAT
        cmp     word [abseg], 0
        je      .pb
        mov     ax, [abseg]
.pb:    mov     [pblock], ax
        mov     [pb_tail+2], cs
        mov     [pb_fcb1+2], cs
        mov     [pb_fcb2+2], cs
        push    dx                      ; Dateiname fuer 4B00h
        call    set_fcbs
        call    std_on                  ; prog > datei aus CMD
        pop     dx
        mov     bx, pblock
        mov     ax, 4B00h               ; FreeCOM starten und warten
        int     21h
        pushf
        call    std_off
        popf
        mov     al, 0FFh
        jc      .exit
        mov     ah, 4Dh                 ; dessen Rueckgabewert
        int     21h
.exit:  cmp     word [dosver], 0        ; DOS_VERSION zuruecknehmen
        je      .park
        push    ax
        mov     ax, 122Fh
        xor     dx, dx
        int     2Fh
        pop     ax
.park:  mov     ah, 15h                 ; fertig: der Kernel parkt die Box
        int     0E0h                    ; (wie NTVDM offen halten) oder
        cli                             ; beendet sie; zurueck kommt sie
        mov     ax, cs                  ; erst mit dem naechsten Programm
        mov     ss, ax
        mov     sp, stack_top
        sti
        jmp     next

; ---- Umleitung aus CMD ----------------------------------------------------
; Hat der Box-Task im Kernel umgeleitete Standard-Handles (CMD: prog > datei,
; prog < datei, a | prog), bekommt das Programm statt CON die Geraete von
; ATBOX.SYS (ATIN$/ATOUT$/ATERR$, roh), die ueber INT E0h 1Eh lesen und
; schreiben. Danach wieder CON.
std_on: mov     ah, 1Dh                 ; -> AL Bit i: Handle i umgeleitet
        int     0E0h
        mov     [redm], al
        xor     si, si
.l:     mov     byte [saved+si], 0FFh
        mov     al, [redm]
        mov     cx, si
        shr     al, cl
        test    al, 1
        jz      .nx
        mov     bx, si
        shl     bx, 1
        mov     dx, [devtab+bx]
        mov     ax, 3D02h
        int     21h
        jc      .nx
        mov     di, ax                  ; neues Handle
        mov     bx, ax
        mov     ax, 4400h               ; roh (Bit 5), sonst liest DOS
        int     21h                     ; zeilenweise und wertet ^Z aus
        or      dl, 20h
        xor     dh, dh
        mov     ax, 4401h
        int     21h
        mov     bx, si                  ; CON merken
        mov     ah, 45h
        int     21h
        jc      .cl
        mov     [saved+si], al
        mov     bx, di                  ; Geraet auf Handle si
        mov     cx, si
        mov     ah, 46h
        int     21h
.cl:    mov     bx, di
        mov     ah, 3Eh
        int     21h
.nx:    inc     si
        cmp     si, 3
        jb      .l
        ret

std_off:
        xor     si, si
.l:     mov     bl, [saved+si]
        cmp     bl, 0FFh
        je      .nx
        xor     bh, bh
        mov     cx, si
        mov     ah, 46h                 ; CON zurueck
        push    bx
        int     21h
        pop     bx
        mov     ah, 3Eh
        int     21h
        mov     byte [saved+si], 0FFh
.nx:    inc     si
        cmp     si, 3
        jb      .l
        ret

redm:   db      0
saved:  db      0FFh, 0FFh, 0FFh
devtab: dw      n_in, n_out, n_err
n_in:   db      "ATIN$", 0
n_out:  db      "ATOUT$", 0
n_err:  db      "ATERR$", 0

; ---- sich selbst in eine UMB verlegen ------------------------------------
; Spiele wie Elvira (1990) brauchen fast den ganzen konventionellen Speicher
; (unter MS-DOS 6.22 mit QEMM laeuft es mit 635 KB, die Box hatte 618 KB).
; BOXSHELL bleibt als Wurzelprozess resident (~6 KB) - liegt es in einer
; UMB, hat das DOS-Programm diese 6 KB mehr. Ablauf: Block nur oben
; holen (5801h 41h, UMBs eingebunden), PSP + Programm + Stapel hinueber-
; kopieren, im PSP Elternverweis, JFT-Zeiger und INT 22h-24h auf das neue
; Segment, Besitzer von Block und Umgebung umtragen, dort weiter (SS:SP
; gleich, die Ruecksprungadresse liegt mit im kopierten Stapel), 50h, alten
; Block frei. Kein Platz oben: alles bleibt, wie es war.
PARAS   equ     ((trans_end - $$) + 100h + 15) / 16   ; mit ab_merge
go_high:
        mov     ax, 5800h               ; Strategie und UMB-Verbindung merken
        int     21h
        push    ax
        mov     ax, 5802h
        int     21h
        push    ax
        mov     ax, 5803h               ; UMBs einbinden
        mov     bx, 1
        int     21h
        mov     ax, 5801h               ; nur oben, bester Treffer
        mov     bx, 41h
        int     21h
        mov     bx, PARAS
        mov     ah, 48h
        int     21h
        jc      .none
        cmp     ax, 0A000h
        jae     .got
        mov     es, ax                  ; doch unten gelandet: zurueck
        mov     ah, 49h
        int     21h
.none:  xor     ax, ax
.got:   mov     dx, ax                  ; DX = neues Segment oder 0
        pop     bx                      ; UMB-Verbindung wie vorher
        xor     bh, bh
        mov     ax, 5803h
        int     21h
        pop     bx                      ; Strategie wie vorher
        mov     ax, 5801h
        int     21h
        test    dx, dx
        jz      .ret
        mov     es, dx                  ; alles kopieren (ab PSP)
        xor     si, si
        xor     di, di
        mov     cx, PARAS * 8
        cld
        rep     movsw
        mov     bx, cs                  ; BX = altes Segment
        mov     [es:16h], dx            ; Elternverweis = sich selbst
        cmp     [es:36h], bx            ; JFT-Zeiger
        jne     .j1
        mov     [es:36h], dx
.j1:    mov     di, 0Ch                 ; INT 22h/23h/24h (Segmente)
.vec:   cmp     [es:di], bx
        jne     .v1
        mov     [es:di], dx
.v1:    add     di, 4
        cmp     di, 0Ch + 12
        jb      .vec
        dec     dx                      ; Besitzer und Name des neuen Blocks
        mov     es, dx
        inc     dx
        mov     [es:1], dx
        mov     word [es:8], 'BO'
        mov     word [es:10], 'XS'
        mov     word [es:12], 'HE'
        mov     word [es:14], 'LL'
        mov     ax, [cs:2Ch]            ; Besitzer der Umgebung
        test    ax, ax
        jz      .noenv
        dec     ax
        mov     es, ax
        cmp     [es:1], bx
        jne     .noenv
        mov     [es:1], dx
.noenv: mov     bp, bx                  ; altes Segment
        cli                             ; Stapel und Code umsetzen
        mov     ss, dx
        sti
        push    dx
        mov     ax, .there
        push    ax
        retf
.there: push    cs
        pop     ds
        mov     ah, 50h                 ; neuer PSP
        mov     bx, cs
        int     21h
        mov     es, bp                  ; alten Block frei
        mov     ah, 49h
        int     21h
        push    cs
        pop     es
.ret:   ret

copystr:                                ; DS:SI -> ES:DI ohne die Null
        lodsb
        test    al, al
        jz      .r
        stosb
        jmp     copystr
.r:     ret

; ---- DOSBOX.INI (X:\DOS\MDOS) -------------------------------------------
; Einstellungen je Programm, die beim Programmstart wirken koennen (DOS=
; und RMSIZE= gelten beim Start der Box und stehen in der CONFIG.SYS):
;   [*]           fuer alle Programme
;   [NAME.EXT]    fuer ein Programm (geht vor)
;   XMS_MEMORY_LIMIT=KB   (0-3008, Vorgabe 2048) -> INT E0h 16h
;   EMS_MEMORY_LIMIT=KB   (0-32768, Vorgabe 2048) -> INT E0h 17h
;   DOS_VERSION=n.nn      -> INT 2Fh 122Fh fuer das naechste Programm
;                            (ein Eintrag in SETVER.LST geht vor)
;   POPF_PATCH=ON|OFF     Hilfen der Nachbildung fuer DPMI-Programme,
;   SB_IRQ_IDLE=ON|OFF    Vorgabe ON (siehe v86.c, box_hk) -> INT E0h 18h
;   IF_WATCHDOG=ON|OFF    (BL Bit 0/1/2/3 = an)
;   PVI=ON|OFF            CLI/STI ohne Falle (ab Pentium, CR4.PVI)
;   IDLE_SENSITIVITY=n    0-100 wie OS/2 (Vorgabe 75, 100 = aus)
;                         -> INT E0h 19h, BX = n + 1 (0 = Vorgabe)
;   RMSIZE=KB             konventioneller Speicher (256 bis RMSIZE= der
;                         CONFIG.SYS), liest nur der Kernel (boxld.c)
;   DPMI_MEMORY_LIMIT=MB  wie OS/2, -1 = keine Grenze (Vorgabe keine,
;                         Windows 64 MB) -> INT E0h 25h, BX = MB + 1
;                         (0 = nicht gesetzt, FFFFh = keine Grenze)
; Wird vor jedem Programm neu gelesen: Aenderungen gelten sofort. Danach
; kommt BOXINI= aus der Umgebung des Aufrufers (INT E0h 32h, dieselben
; Schluessel): die Einstellungen eines einzelnen Starts, z. B. PIF-Dateien.

get_pname:                              ; Name aus cmd (CX Zeichen) -> pname
        push    cx
        push    si
        push    di
        push    bx
        mov     di, pname
        mov     si, t_cmdcom
        jcxz    .cp
        xor     si, si
        xor     bx, bx                  ; Anfang des Namens
.w:     cmp     si, cx
        jae     .we
        mov     al, [cmd+si]
        inc     si
        cmp     al, ' '
        je      .we1
        cmp     al, '\'
        je      .bs
        cmp     al, ':'
        jne     .w
.bs:    mov     bx, si
        jmp     .w
.we1:   dec     si
.we:    mov     cx, si
        sub     cx, bx
        cmp     cx, 12
        jbe     .cn
        mov     cx, 12
.cn:    lea     si, [cmd+bx]
.c:     jcxz    .z
        lodsb
        call    upcase
        stosb
        dec     cx
        jmp     .c
.cp:    lodsb
        stosb
        test    al, al
        jnz     .cp
        jmp     .r
.z:     mov     byte [di], 0
.r:     pop     bx
        pop     di
        pop     si
        pop     cx
        ret

upcase: cmp     al, 'a'
        jb      .u
        cmp     al, 'z'
        ja      .u
        sub     al, 20h
.u:     ret

ini_apply:
        push    cx
        push    es
        mov     word [xmskb], 2048
        mov     word [emskb], 2048
        mov     word [dosver], 0
        mov     byte [hk], 79           ; Bits 0-3 und 6 (SHARE) an
        mov     word [idles], 0
        mov     word [dpmimb], 0
        cmp     byte [nstart], 0        ; Notstart: DOSBOX.INI nicht lesen
        jne     .set
        mov     ah, 48h                 ; 4 KB Lesepuffer
        mov     bx, 256
        int     21h
        jc      .set
        mov     [ibuf], ax
        mov     es, ax
        mov     byte [es:0], 0
        mov     dx, t_ini
        mov     ax, 3D00h
        int     21h
        jc      .env
        mov     bx, ax
        push    ds
        mov     ds, [cs:ibuf]
        xor     dx, dx
        mov     cx, 4095
        mov     ah, 3Fh
        int     21h
        pop     ds
        jc      .close
        mov     di, ax
        mov     byte [es:di], 0
.close: mov     ah, 3Eh
        int     21h
        mov     bx, t_star              ; erst [*], dann [NAME.EXT]
        call    ini_pass
        mov     bx, pname
        call    ini_pass
.env:   mov     es, [ibuf]              ; zuletzt BOXINI= des Aufrufers (PIF-
        xor     di, di                  ; Datei, SET BOXINI=...), gilt vor
        mov     byte [es:di], 0         ; der Datei
        mov     ah, 32h
        int     0E0h
        mov     bp, 1
        call    ini_pass.go
.free:  mov     es, [ibuf]
        mov     ah, 49h
        int     21h
.set:   mov     bl, [hk]
        mov     ah, 18h
        int     0E0h
        mov     bx, [idles]
        mov     ah, 19h
        int     0E0h
        mov     bx, [dpmimb]
        mov     ah, 25h
        int     0E0h
        mov     bx, [xmskb]
        mov     ah, 16h
        int     0E0h
        call    set_xmssize
        mov     bx, [emskb]
        mov     ah, 17h
        int     0E0h
        mov     dx, [dosver]
        test    dx, dx
        jz      .r
        mov     ax, 122Fh
        int     2Fh
.r:     pop     es
        pop     cx
        ret

ini_pass:                               ; BX = Abschnittsname, ES = Puffer
        xor     bp, bp                  ; 1: Abschnitt gilt
.go:    mov     es, [ibuf]
        xor     si, si
.line:  mov     al, [es:si]
        test    al, al
        jz      .done
        cmp     al, ' '
        ja      .tx
        inc     si
        jmp     .line
.tx:    cmp     al, ';'
        je      .skip
        cmp     al, '['
        jne     .key
        inc     si
        xor     bp, bp
        mov     di, bx
.sc:    mov     al, [es:si]
        call    upcase
        cmp     al, ']'
        je      .se
        cmp     al, [di]
        jne     .skip
        inc     si
        inc     di
        jmp     .sc
.se:    cmp     byte [di], 0
        jne     .skip
        mov     bp, 1
        jmp     .skip
.key:   test    bp, bp
        jz      .skip
        mov     di, k_xms
        call    kmatch
        jc      .k2
        call    pnum
        mov     [xmskb], ax
        jmp     .skip
.k2:    mov     di, k_ems
        call    kmatch
        jc      .k3
        call    pnum
        mov     [emskb], ax
        jmp     .skip
.k3:    mov     di, k_ver
        call    kmatch
        jc      .k3b
        mov     dl, [es:si]             ; Hauptversion
        sub     dl, '0'
        xor     dh, dh
        inc     si
        cmp     byte [es:si], '.'
        jne     .vs
        inc     si
        mov     al, [es:si]
        sub     al, '0'
        cmp     al, 9
        ja      .vs
        mov     ah, 10
        mul     ah
        mov     dh, al
        inc     si
        mov     al, [es:si]
        sub     al, '0'
        cmp     al, 9
        ja      .vs
        add     dh, al
.vs:    cmp     dl, 2
        jb      .skip
        cmp     dl, 9
        ja      .skip
        mov     [dosver], dx
.skip:  mov     al, [es:si]
        test    al, al
        jz      .done
        inc     si
        cmp     al, 10
        jne     .skip
        jmp     .line
.done:  ret
.k3b:   mov     di, k_idle              ; IDLE_SENSITIVITY=n
        call    kmatch
        jc      .k3c
        call    pnum
        inc     ax
        mov     [idles], ax
        jmp     .skip
.k3c:   mov     di, k_dpmi              ; DPMI_MEMORY_LIMIT=MB
        call    kmatch
        jc      .k4
        call    pnum
        cmp     ax, 0FFFFh              ; -1: keine Grenze
        je      .k3d
        inc     ax
.k3d:   mov     [dpmimb], ax
        jmp     .skip
.k4:    mov     di, k_hk                ; Schalter ON/OFF (1/0)
        mov     dl, 1
.k5:    push    di
        call    kmatch
        pop     di
        jnc     .k6
        add     di, 12
        shl     dl, 1
        cmp     dl, 128
        jb      .k5
        jmp     .skip
.k6:    mov     al, [es:si]
        call    upcase
        cmp     al, 'O'
        jne     .k7
        mov     al, [es:si+1]
        call    upcase
        cmp     al, 'N'
        je      .on
        cmp     al, 'F'
        je      .off
        jmp     .skip
.k7:    cmp     al, '1'
        je      .on
        cmp     al, '0'
        jne     .skip
.off:   not     dl
        and     [hk], dl
        jmp     .skip
.on:    or      [hk], dl
        jmp     .skip

kmatch:                                 ; [ES:SI] = Name an DI, dann "=" ?
        push    si                      ; -> SI hinter "=", CF = 0
.k:     mov     al, [di]
        test    al, al
        jz      .eq
        mov     ah, al
        mov     al, [es:si]
        call    upcase
        cmp     al, ah
        jne     .no
        inc     si
        inc     di
        jmp     .k
.eq:    cmp     byte [es:si], ' '
        jne     .e2
        inc     si
        jmp     .eq
.e2:    cmp     byte [es:si], '='
        jne     .no
        inc     si
.e3:    cmp     byte [es:si], ' '
        jne     .ok
        inc     si
        jmp     .e3
.ok:    add     sp, 2
        clc
        ret
.no:    pop     si
        stc
        ret

pnum:                                   ; Dezimalzahl an ES:SI -> AX
        mov     ax, 0FFFFh              ; -1 (jede negative Zahl) = so viel
        cmp     byte [es:si], '-'       ; wie moeglich, der Kernel kappt
        je      .x
        xor     ax, ax
.n:     mov     cl, [es:si]
        sub     cl, '0'
        cmp     cl, 9
        ja      .x
        mov     dx, 10
        mul     dx
        xor     ch, ch
        add     ax, cx
        inc     si
        jmp     .n
.x:     ret

; ---- die ersten zwei Argumente als FCB (PSP:5Ch/6Ch) ---------------------
; COMMAND.COM fuellt sie vor jedem Start, alte Programme (DOS 1.x) nehmen
; ihre Dateinamen nur von dort - hier fuer die direkt gestarteten.
set_fcbs:
        push    cs
        pop     es
        cld
        mov     si, tail + 1
        mov     di, fcb
        call    .one
        mov     di, fcb2
.one:   lodsb                           ; Trenner davor
        call    .sep
        je      .one
        dec     si
        push    si
        mov     ax, 2901h
        int     21h
        pop     si
.w:     lodsb                           ; Ende des Arguments
        call    .sep
        je      .back
        cmp     al, 13
        jne     .w
.back:  dec     si
        ret
.sep:   cmp     al, ' '
        je      .r
        cmp     al, 9
        je      .r
        cmp     al, ','
        je      .r
        cmp     al, ';'
        je      .r
        cmp     al, '='
.r:     ret

; ---- Programm direkt starten ---------------------------------------------
; Endet das erste Wort der Befehlszeile (cmd, CX Zeichen) auf .COM oder
; .EXE, braucht es FreeCOM nicht (93 KB laden und einrichten - auf dem
; 386SX mehrere Sekunden): Rest als Befehlszeile nach tail, Name mit 0
; abschliessen -> DX = Name, CF = 0. Sonst CF = 1 (.BAT ueber FreeCOM).
direct: push    cx
        mov     bx, cx
        xor     bp, bp                  ; Ende des ersten Worts
.w:     cmp     bp, bx
        jae     .we
        cmp     byte [cmd+bp], ' '
        je      .we
        inc     bp
        jmp     .w
.we:    cmp     bp, 5
        jb      .no
        mov     ax, [cmd+bp-4]          ; "." und C/E
        mov     dx, [cmd+bp-2]          ; "OM" / "XE"
        and     dx, 0DFDFh
        and     ah, 0DFh
        cmp     al, '.'
        jne     .no
        cmp     ah, 'C'
        jne     .exe
        cmp     dx, 4D4Fh               ; "OM"
        je      .yes
.exe:   cmp     ah, 'E'
        jne     .no
        cmp     dx, 4558h               ; "XE"
        jne     .no
.yes:   push    cs
        pop     es
        lea     si, [cmd+bp]            ; Rest ab dem Leerzeichen
        mov     cx, bx
        sub     cx, bp
        mov     di, tail + 1
        mov     [tail], cl
        rep     movsb
        mov     al, 13
        stosb
        mov     byte [cmd+bp], 0
        mov     dx, cmd
        pop     cx
        clc
        ret
.no:    pop     cx
        stc
        ret

; ---- Laufwerk und Verzeichnis des Aufrufers (INT E0h 14h, 8.3) ----------
goto_cwd:
        push    cs
        pop     es
        mov     di, tail                ; tail ist hier noch frei
        mov     ah, 14h
        int     0E0h
        cmp     byte [tail+1], ':'
        jne     .ret
        mov     dl, [tail]
        and     dl, 0DFh
        sub     dl, 'A'
        mov     ah, 0Eh                 ; Laufwerk wechseln
        int     21h
        mov     dx, tail                ; Verzeichnis
        mov     ah, 3Bh
        int     21h
.ret:   ret

; ---- Umgebung: eigene + MDOS=X:\DOS\MDOS --------------------------------
; (wie unter AT-DOS; SETVER und spaeter andere Werkzeuge finden darueber
; das Startlaufwerk)
build_env:
        push    ds
        mov     di, envbuf
        push    cs
        pop     es
        mov     ax, [2Ch]               ; eigene Umgebung (MS-DOS gibt der
        test    ax, ax                  ; SHELL= keine: 0)
        jz      .e3
        mov     ds, ax
        xor     si, si
.e1:    cmp     byte [si], 0            ; Ende der Liste?
        je      .e3
        cmp     word [si], 'BL'         ; BLASTER= schon gesetzt?
        jne     .e1p
        cmp     word [si+2], 'AS'
        jne     .e1p
        cmp     word [si+4], 'TE'
        jne     .e1p
        cmp     word [si+6], 'R='
        jne     .e1p
        mov     byte [cs:has_bl], 1
.e1p:   cmp     word [si], 'CO'         ; eigenes COMSPEC= weglassen
        jne     .e1q                    ; (zeigt auf BOXSHELL bzw. A:)
        cmp     word [si+2], 'MS'
        jne     .e1q
        cmp     word [si+4], 'PE'
        jne     .e1q
        cmp     word [si+6], 'C='
        je      .skip
.e1q:   cmp     word [si], 'PA'         ; eigenes PATH= weglassen
        jne     .e2
        cmp     word [si+2], 'TH'
        jne     .e2
        cmp     byte [si+4], '='
        jne     .e2
.skip:  lodsb
        test    al, al
        jnz     .skip
        jmp     .e1
.e2:    lodsb
        stosb
        cmp     di, envbuf + ENVSZ - 80
        jae     .e3
        test    al, al
        jnz     .e2
        jmp     .e1
.e3:    pop     ds
        mov     si, t_mdos
.e4:    lodsb
        stosb
        test    al, al
        jnz     .e4
        mov     si, t_cspec             ; COMSPEC: Programme, die eine
.e4a:   lodsb                           ; DOS-Shell starten (CheckIt
        stosb                           ; meldete "-1 bytes")
        test    al, al
        jnz     .e4a
        dec     di
        mov     si, t_comspec
.e4b:   lodsb
        stosb
        test    al, al
        jnz     .e4b
        mov     si, t_path              ; PATH wie \OS2\MDOS bei OS/2,
        cmp     byte [notfd], 0         ; (anderes DOS: dessen Werkzeuge
        je      .e5                     ; vorn, siehe other_dos)
        mov     si, t_path2
.e4c:   lodsb
        stosb
        test    al, al
        jnz     .e4c
        mov     si, t_prompt            ; MS-DOS 5 nimmt sonst $N$G
.e4d:   lodsb
        stosb
        test    al, al
        jnz     .e4d
        mov     si, t_nls
.e5:    lodsb                           ; dazu NLSPATH/LANG (Meldungen
        stosb                           ; von FreeDOS-MEM, MEM.DE)
        cmp     si, t_envend
        jb      .e5
        cmp     byte [has_bl], 0        ; virtuelle Sound Blaster (v86.c)
        jne     .e7
        mov     si, t_blaster
.e6:    lodsb
        stosb
        test    al, al
        jnz     .e6
.e7:    stosb                           ; zweite Null: Ende
        ret

; ---- PATH, SET und PROMPT aus X:\AUTOEXEC.BAT ---------------------------
; Die AUTOEXEC.BAT laeuft nur interaktiv mit FreeDOS (/K); fuer direkt
; gestartete Programme und COMMAND.COM vor DOS 6.0 (kein /K) uebernimmt
; BOXSHELL die Zeilen PATH, SET und PROMPT selbst in envbuf (@ vorn,
; %NAME% ersetzt, SET COMSPEC nicht) - Setup-Programme wie das von Word
; tragen dort ihren Pfad ein. Doppelte PATH-Teile fallen weg. Arbeitsblock per 48h: Umgebung vorn
; (Kopie von envbuf), dahinter Datei (bis 4 KB) und Puffer; danach auf
; menv kopiert (abseg) - dort lagen die Hilfsroutinen, sie werden danach
; mit dem Rest hinter stack_top freigegeben. Mit /K X:\AUTOEXEC.BAT bekommt FreeCOM
; envbuf wie bisher (sonst stuende alles doppelt).
AB_ENV  equ     ENVSZ
AB_FILE equ     ENVSZ
AB_FSZ  equ     0x1000
AB_LINE equ     0x1410
AB_VAL  equ     0x1500
AB_VSZ  equ     0x1F0
AB_NAME equ     0x1700
AB_TNAM equ     0x1780
AB_OUT  equ     0x1800
AB_PARA equ     0x1A0

ab_merge:
        push    cs
        pop     ds
        mov     dx, t_autoexec
        mov     ax, 3D00h
        int     21h
        jc      .r0
        mov     [abh], ax
        mov     ah, 48h
        mov     bx, AB_PARA
        int     21h
        jc      .cl0
        mov     es, ax
        mov     si, envbuf              ; envbuf -> Block
        xor     di, di
        mov     cx, ENVSZ
        rep     movsb
        mov     bx, [abh]
        push    es
        pop     ds
        mov     dx, AB_FILE
        mov     cx, AB_FSZ - 1
        mov     ah, 3Fh
        int     21h
        jnc     .rd
        xor     ax, ax
.rd:    mov     si, ax
        mov     byte [si + AB_FILE], 0
        mov     ah, 3Eh
        int     21h
        push    ds                      ; ES gilt nach dem Redirector nicht
        pop     es                      ; mehr (Lesepuffer rd_cache)
        mov     si, AB_FILE
.ln:    cmp     byte [si], 0
        je      .done
        call    ab_getline
        push    si
        call    ab_doline
        pop     si
        jmp     .ln
.done:  call    env_end                 ; Umgebung nach menv (dort lag
        inc     di                      ; der Code zum Auswerten)
        mov     cx, di
        push    cs
        pop     es
        xor     si, si
        mov     di, menv
        rep     movsb
        push    ds
        pop     es
        mov     ah, 49h                 ; Arbeitsblock frei
        int     21h
        push    cs
        pop     ds
        mov     ax, cs
        mov     bx, menv
        mov     cl, 4
        shr     bx, cl
        add     ax, bx
        mov     [abseg], ax
        mov     bx, di                  ; behalten bis zum Ende von menv
        jmp     .sh
.cl0:   push    cs
        pop     ds
.cl:    mov     bx, [abh]
        mov     ah, 3Eh
        int     21h
.r0:    push    cs
        pop     ds
        mov     bx, stack_top           ; keine Umgebung: nur bis stack_top
.sh:    add     bx, 15                  ; (Code dahinter wird frei)
        mov     cl, 4
        shr     bx, cl
        push    cs
        pop     es
        mov     ah, 4Ah
        int     21h
        ret
abh:    dw      0
abseg:  dw      0                       ; Umgebung mit AUTOEXEC.BAT
kauto:  db      0                       ; 1: dieser Start mit /K


; ---- anderes DOS als FreeDOS (MKDOSIMG, DOSBOX.INI DOS_IMAGE=) --------
; Dann ist COMMAND.COM das des Abbilds (A:\), nicht FreeCOM aus \DOS\MDOS,
; und dessen Werkzeuge liegen in \DOS\MDOS\<Abbild ohne .IMG> - vorn im
; PATH (MEM, MSD ... des DOS vor denen von FreeDOS).
other_dos:
        mov     ah, 30h
        int     21h
        cmp     bh, 0FDh                ; FreeDOS: alles wie bisher
        je      .r
        mov     byte [notfd], 1
        cmp     al, 6
        jae     .k6
        mov     byte [nok], 1
.k6:
        push    cs
        pop     es
        mov     si, t_acom
        mov     di, t_comspec
        call    copyz
        mov     si, t_acmd + 4          ; " /E:1024 /C " - ohne Verzeichnis:
        mov     di, t_cmd               ; COMMAND.COM von MS-DOS erbt mit
        call    copyz                   ; einem Suchpfad die Umgebung nicht
        mov     di, t_path2 + 5         ; "PATH=" + X:\DOS\MDOS + "\" + Name
        mov     si, t_path + 5
        mov     cx, 11
        rep     movsb
        mov     al, '\'
        stosb
        mov     ah, 22h                 ; Name des Abbilds (ohne .IMG)
        int     0E0h
        cmp     byte [di], 0
        jne     .nn
        mov     di, t_path2 + 5         ; kein Name: nur der alte PATH
        jmp     .noname
.nn:    inc     di
        cmp     byte [di], 0
        jne     .nn
        push    di                      ; COMMAND.COM aus X:\DOS\MDOS\Name
        mov     si, t_path2 + 5         ; (A: ist nach dem Start die
        mov     cx, di                  ; Diskette von AT-DOS, nicht mehr
        sub     cx, si                  ; das Abbild)
        push    cx
        mov     di, t_comspec
        rep     movsb
        mov     si, t_bscom
        call    copyz
        pop     cx
        pop     di
        mov     al, ';'
        stosb
.noname:
        mov     si, t_path + 5          ; X:\DOS\MDOS;X:\DOS\COMMAND
        call    copyz
.r:     ret

copyz:                                  ; DS:SI -> ES:DI mit der Null
        lodsb
        stosb
        test    al, al
        jnz     copyz
        ret

; ---- SETVER: X:\DOS\MDOS\SETVER.LST -> Versionstabelle (LoL+37h) --------
; Zeilen "NAME.EXT n.nn", ';' Kommentar. Tabelle wie beim SETVER-Treiber
; von MS-DOS: Laenge, Name, Haupt-, Nebenversion; 0 = Ende.
setver_load:
        push    cs
        pop     es
        mov     ax, 3D00h
        mov     dx, t_setver
        int     21h
        jc      .ret
        mov     bx, ax
        mov     ah, 3Fh
        mov     cx, RDSZ - 1
        mov     dx, rdbuf
        int     21h
        jc      .close
        mov     si, rdbuf
        add     si, ax
        mov     byte [si], 0
        mov     si, rdbuf
        mov     di, svtab
.line:  lodsb                           ; Leerraum uebergehen
        test    al, al
        jz      .end
        cmp     al, ' '
        jbe     .line
        cmp     al, ';'
        je      .skip
        dec     si
        cmp     di, svtab + SVSZ - 16   ; Platz fuer einen Eintrag?
        jae     .end
        push    di
        inc     di                      ; Laengenbyte
        xor     cx, cx
.name:  lodsb
        cmp     al, ' '
        jbe     .nend
        cmp     al, 'a'
        jb      .n1
        cmp     al, 'z'
        ja      .n1
        sub     al, 20h
.n1:    cmp     cx, 12
        jae     .name
        stosb
        inc     cx
        jmp     .name
.nend:  dec     si
.sp:    lodsb                           ; Leerzeichen bis zur Version
        cmp     al, ' '
        je      .sp
        cmp     al, 9
        je      .sp
        sub     al, '0'
        cmp     al, 9
        ja      .bad
        stosb                           ; Hauptversion (eine Ziffer)
        xor     dl, dl                  ; Nebenversion
        lodsb
        cmp     al, '.'
        jne     .minor
        lodsb
        sub     al, '0'
        cmp     al, 9
        ja      .minor
        mov     ah, 10
        mul     ah
        mov     dl, al
        lodsb
        sub     al, '0'
        cmp     al, 9
        ja      .minor
        add     dl, al
.minor: mov     al, dl
        stosb
        pop     bx                      ; Laengenbyte nachtragen
        jcxz    .drop
        mov     [bx], cl
        dec     si
        jmp     .skip
.drop:  mov     di, bx
        dec     si
        jmp     .skip
.bad:   pop     di                      ; Zeile verwerfen
        dec     si
.skip:  lodsb                           ; bis zum Zeilenende
        test    al, al
        jz      .end
        cmp     al, 10
        jne     .skip
        jmp     .line
.end:   mov     byte [di], 0
        cmp     di, svtab
        je      .close                  ; leer: nichts eintragen
        push    bx
        mov     ah, 52h
        int     21h
        mov     word [es:bx+37h], svtab
        mov     [es:bx+39h], cs
        pop     bx
.close: mov     ah, 3Eh
        int     21h
.ret:   ret

;
; ---- LoL+45h: erweiterter Speicher in KB (MS-DOS-MEM nimmt das als
; Gesamtgroesse von XMS; FreeDOS setzt es nie). Wert aus CMOS 30h/31h,
; das der Kernel als HMA + XMS-Grenze dieser Box nachbildet.
set_xmssize:
        push    ax
        push    bx
        push    es
        mov     al, 31h
        out     70h, al
        in      al, 71h
        mov     ah, al
        mov     al, 30h
        out     70h, al
        in      al, 71h
        push    ax
        mov     ah, 52h
        int     21h
        pop     word [es:bx+45h]
        pop     es
        pop     bx
        pop     ax
        ret

; ---- Redirector ----------------------------------------------------------
redir_install:
        push    ds
        mov     ax, 5D06h               ; DS:SI = SDA
        int     21h
        mov     [cs:sda], si            ; fuer den Lesepuffer
        mov     [cs:sda + 2], ds
        mov     ah, 30h                 ; welches DOS? (BH: FDh FreeDOS,
        int     21h                     ; FFh MS-DOS) - DS:SI bleibt
        mov     bl, bh
        test    bh, bh                  ; PC DOS (OEM 00h IBM) ab 6.30
        jnz     .nibm                   ; meldet bei 4409h Bit 14 mit
        cmp     al, 6                   ; (PC DOS 5.0 nicht)
        jb      .nibm
        ja      .ibm
        cmp     ah, 30
        jb      .nibm
.ibm:   mov     word [cs:a4409], 48C2h
.nibm:  mov     ah, 11h                 ; dem Kernel melden
        int     0E0h
        pop     ds
        call    cds_sync
        mov     ax, 352Fh
        int     21h
        mov     [old2f], bx
        mov     [old2f+2], es
        mov     dx, int2f
        mov     ax, 252Fh
        int     21h
        mov     ah, 1Ch                 ; Kernel: INT 2Fh geht jetzt zuerst
        int     0E0h                    ; hierher (mit VME ohne Falle)
        mov     ax, 3521h               ; Laufwerksabfragen (IOCTL)
        int     21h
        mov     [old21], bx
        mov     [old21+2], es
        mov     dx, int21
        mov     ax, 2521h
        int     21h
        ret

;
; AT-DOS-Laufwerke in die CDS eintragen - beim Start und vor jedem Programm
; (die Box bleibt offen; LOOP/DEVLOAD haengen derweil Laufwerke ein oder
; aus). Schon eingetragene behalten ihr aktuelles Verzeichnis, nicht mehr
; vorhandene (Flags C000h) werden ungueltig.
cds_sync:
        push    es
        mov     ah, 12h                 ; welche Laufwerke hat AT-DOS?
        int     0E0h
        mov     [dmask], ax
        mov     [dmask+2], dx
        mov     ah, 52h                 ; Liste der Listen
        int     21h
        mov     cl, [es:bx+21h]         ; LASTDRIVE
        les     di, [es:bx+16h]         ; CDS
        xor     ch, ch
        xor     si, si                  ; Laufwerk
.d:     cmp     si, cx
        jae     .done
        mov     bx, si
        mov     ax, [dmask]
        mov     dx, [dmask+2]
.sh:    test    bx, bx                  ; Bit si nach unten schieben
        jz      .tst
        shr     dx, 1
        rcr     ax, 1
        dec     bx
        jmp     .sh
.tst:   test    al, 1
        jz      .gone
        mov     ax, [es:di+43h]
        and     ax, 0FF7Fh
        cmp     ax, 0C000h
        je      .next                   ; schon da: Verzeichnis bleibt
        push    cx
        mov     ax, 200Bh               ; CD-ROM? (wie MSCDEX 150Bh)
        mov     cx, si
        int     0E0h
        pop     cx
        cmp     ax, 5AD8h
        je      .cd
        mov     ax, si
        add     al, 'A'
        mov     [es:di], al             ; "X:"
        mov     word [es:di+1], 5C3Ah
        mov     byte [es:di+3], 0
        mov     word [es:di+43h], 0C000h    ; Netz + physisch
        mov     word [es:di+4Fh], 2     ; Stamm-Backslash
        mov     byte [mine+si], 1
        jmp     .next
.cd:    mov     word [es:di], 5C5Ch     ; wie MSCDEX: "\\X.\A.", Flags
        mov     ax, si                  ; C080h, Stamm ab Stelle 7 (CheckIt
        add     al, 'A'                 ; erkennt CDs daran)
        mov     ah, '.'
        mov     [es:di+2], ax
        mov     word [es:di+4], 415Ch   ; "\A"
        mov     word [es:di+6], 002Eh   ; ".", 0
        mov     word [es:di+43h], 0C080h
        mov     word [es:di+4Fh], 7
        mov     byte [mine+si], 1
        jmp     .next
.gone:  cmp     byte [mine+si], 0       ; nur eigene: NET USE eines
        je      .next                   ; Redirectors in der Box bleibt
        mov     byte [mine+si], 0
        mov     ax, [es:di+43h]
        and     ax, 0FF7Fh
        cmp     ax, 0C000h
        jne     .next
        mov     word [es:di+43h], 0     ; ausgehaengt
.next:  add     di, 58h
        inc     si
        jmp     .d
.done:  pop     es
        ret

; INT 2Fh: DPMI-/XMS-Abfragen beantwortet der Monitor (INT E0h 1Bh, AX in
; DX) - mit VME laeuft INT 2Fh ohne Falle bis hierher, FreeDOS reicht 43h
; nicht an den alten Vektor weiter.
; INT 21h: die AT-DOS-Laufwerke wie lokale melden (Wunsch des Nutzers,
; BIOSCMP gegen MS-DOS 6.22) - FreeDOS beantwortet IOCTL fuer Netzlauf-
; werke mit Fehlern oder "fern". Abgefangen: 4408h (Wechselmedium),
; 4409h (fern?), 440Ah (Handle fern?), 440Dh 0860h/0866h/0846h (Parameter,
; Seriennummer lesen/setzen), 440Eh/440Fh (logische Laufwerke), 6900h/
; 6901h. Die Werte kommen vom Kernel (INT E0h 21h -> dbuf). CD-ROMs und
; Laufwerke ohne Medium bleiben, was sie waren.
int21:  cmp     ah, 44h
        je      .io
        cmp     ah, 69h
        jne     .ch
        cmp     al, 1
        jbe     .dr
.ch:    jmp     far [cs:old21]
.io:    cmp     al, 0Ah
        je      .rh
        cmp     al, 08h
        je      .dr
        cmp     al, 09h
        je      .dr
        cmp     al, 0Eh
        je      .dr
        cmp     al, 0Fh
        je      .dr
        cmp     al, 0Dh
        jne     .ch
        cmp     ch, 08h                 ; Kategorie Platte
        jne     .ch
        cmp     cl, 60h
        je      .dr
        cmp     cl, 66h
        je      .dr
        cmp     cl, 46h
        jne     .ch
.dr:    call    dmine                   ; Laufwerk BL ein AT-DOS-Laufwerk?
        jc      .ch                     ; nein: wie bisher
        cmp     ah, 69h
        je      .sn
        cmp     al, 08h
        jne     .n9
        mov     ax, 1                   ; fest = 1, Wechselmedium = 0
        cmp     byte [cs:dbuf], 2       ; (2 Diskette, 3 Wechselplatte)
        jb      .ok
        dec     ax
        jmp     .ok
.n9:    cmp     al, 09h
        jne     .ne
        mov     dx, [cs:a4409]          ; Geraeteattribute wie MS-DOS,
        jmp     .ok                     ; Bit 12 (fern) aus
.ne:    cmp     al, 0Dh
        je      .gd
        xor     al, al                  ; 440Eh/440Fh: nur ein Buchstabe
        jmp     .ok
.gd:    cmp     cl, 60h
        je      .par
        cmp     cl, 46h
        je      .deny
.mid:   push    di                      ; 0866h/6900h: Info-Stufe, Serie,
        push    si                      ; Bezeichnung, Dateisystem
        push    cx
        push    es
        push    ds
        pop     es
        mov     di, dx
        xor     ax, ax
        stosw
        mov     si, dbuf + 8
        mov     cx, 4 + 11 + 8
.cp:    mov     al, [cs:si]
        stosb
        inc     si
        loop    .cp
        pop     es
        pop     cx
        pop     si
        pop     di
        xor     ax, ax
        jmp     .ok
.sn:    test    al, al
        jz      .mid
.deny:  mov     ax, 5                   ; setzen: nicht erlaubt
        stc
        sti
        retf    2
.par:   push    bx                      ; 0860h: Geraeteparameter mit BPB
        push    di
        mov     di, dx
        mov     al, 5                   ; fest: 5, Diskette 1,44 MB: 7
        cmp     byte [cs:dbuf], 2
        jne     .p1
        mov     al, 7
.p1:    mov     [di + 1], al
        xor     ax, ax
        cmp     byte [cs:dbuf], 2
        jae     .p2
        inc     ax                      ; nicht wechselbar
.p2:    mov     [di + 2], ax
        mov     word [di + 4], 1024     ; Zylinder (geschaetzt)
        mov     byte [di + 6], 0
        mov     ax, [cs:dbuf + 2]
        mov     [di + 7], ax            ; Bytes je Sektor
        mov     al, [cs:dbuf + 1]
        mov     [di + 9], al            ; Sektoren je Cluster
        mov     word [di + 10], 1       ; reservierte Sektoren
        mov     byte [di + 12], 2       ; FATs
        mov     word [di + 13], 512     ; Stammeintraege
        mov     word [di + 15], 0       ; Sektoren (16 Bit)
        mov     al, [cs:dbuf + 31]
        mov     [di + 17], al           ; Medienbyte
        mov     ax, [cs:dbuf + 4]       ; Sektoren je FAT ~ Cluster/256
        mov     bx, [cs:dbuf + 6]
        mov     al, ah
        mov     ah, bl
        inc     ax
        mov     [di + 18], ax
        mov     word [di + 20], 63      ; Sektoren je Spur
        mov     word [di + 22], 16      ; Koepfe
        mov     word [di + 24], 0       ; versteckte Sektoren
        mov     word [di + 26], 0
        mov     ax, [cs:dbuf + 4]       ; Sektoren gesamt = Cluster *
        mov     bx, [cs:dbuf + 6]       ; Sektoren je Cluster
        mov     cl, [cs:dbuf + 1]
.mul:   shr     cl, 1
        jz      .mdn
        shl     ax, 1
        rcl     bx, 1
        jmp     .mul
.mdn:   mov     [di + 28], ax
        mov     [di + 30], bx
        mov     cx, 0860h
        pop     di
        pop     bx
        xor     ax, ax
.ok:    clc
        sti
        retf    2
.rh:    pushf                           ; 440Ah: Handle fern? FreeDOS
        call    far [cs:old21]          ; setzt Bit 15 (SFT ueber den
        jc      .rhe                    ; Redirector) - lokal melden
        and     dh, 7Fh
        clc
.rhe:   sti
        retf    2

; Laufwerk BL (0 = aktuelles, 1 = A:) ein AT-DOS-Laufwerk? -> CF = 0 und
; dbuf gefuellt, sonst CF = 1; Register bleiben
dmine:  push    ax
        push    bx
        push    cx
        push    di
        push    es
        mov     al, bl
        dec     al
        test    bl, bl
        jnz     .k
        mov     ah, 19h
        pushf
        call    far [cs:old21]
.k:     cmp     al, 31
        ja      .no
        mov     bl, al
        xor     bh, bh
        mov     cl, bl
        and     cl, 7
        shr     bx, 1
        shr     bx, 1
        shr     bx, 1
        mov     ch, 1
        shl     ch, cl
        test    [cs:dmask + bx], ch
        jz      .no
        push    cs
        pop     es
        mov     di, dbuf
        mov     ah, 21h
        int     0E0h                    ; CF = 1: CD, leer, unbekannt
        jmp     .e
.no:    stc
.e:     pop     es
        pop     di
        pop     cx
        pop     bx
        pop     ax
        ret

int2f:  cmp     ah, 15h                 ; MSCDEX: Kernel (INT E0h 20h,
        je      .cd                     ; AL = Unterfunktion)
        cmp     ax, 1687h
        je      .mon
        cmp     ax, 4300h
        je      .mon
        cmp     ax, 4309h
        je      .mon
        cmp     ax, 4310h
        je      .mon
        cmp     ah, 10h                 ; SHARE: die Freigabe pruefen
        je      .share                  ; Redirector und Kernel
        cmp     ah, 11h
        jne     .chain
        test    al, al                  ; Installationsabfrage
        jnz     .op
        mov     al, 0FFh
        iret
.op:    cmp     al, 08h                 ; READ: Lesepuffer (rd_cache, wie
        jne     .inval                  ; RBSHELL in 5.1)
        cmp     cx, CSZ
        ja      .inval
        jmp     rd_cache
.share: test    al, al                  ; 1000h: geladen (FFh). Die
        jnz     .shf                    ; Aufrufe des FreeDOS-Kerns fuer
        mov     al, 0FFh                ; lokale Dateien (nur das Start-
        iret                            ; abbild A:) 10A0h-10A6h: erlaubt
.shf:   xor     ax, ax                  ; (Platz 0, keine Sperre)
        iret
.inval: mov     byte [cs:cvalid], 0     ; alles andere: Puffer verwerfen
.pass:  push    ax
        mov     ah, 10h
        int     0E0h                    ; Kernel: ZF=1 erledigt
        jnz     .not
        inc     sp                      ; AX bleibt das Ergebnis; INC
        inc     sp                      ; laesst CF stehen (ADD nicht!)
        sti
        retf    2                       ; CF des Kernels zurueckgeben
.not:   pop     ax
.chain: jmp     far [cs:old2f]
.cd:    push    ax
        mov     ah, 20h
        int     0E0h                    ; ZF=1 erledigt, CF Fehler
        jnz     .cdn
        inc     sp                      ; AX ist das Ergebnis; INC laesst
        inc     sp                      ; CF stehen
        pushf                           ; (CMP aendert CF)
        cmp     ah, 20h                 ; AX nicht gesetzt: wie vorher
        jne     .cdr
        mov     ah, 15h
.cdr:   popf
        sti
        retf    2
.cdn:   pop     ax
        jmp     far [cs:old2f]
.mon:   mov     [cs:m2fax], ax
        push    dx
        mov     dx, ax
        mov     ah, 1Bh
        int     0E0h                    ; ZF=1: erledigt
        jnz     .mnot
        cmp     word [cs:m2fax], 1687h  ; DPMI liefert DX (Version)
        je      .mdx
        pop     dx
        iret
.mdx:   inc     sp
        inc     sp
        iret
.mnot:  pop     dx
        mov     ax, [cs:m2fax]
        jmp     far [cs:old2f]
m2fax:  dw      0

; ---- Lesepuffer fuer kleine READs ----------------------------------------
; Jeder Redirector-Aufruf ist ein Weg durch den Kernel (Falle in den
; V86-Monitor, Redirector, FAPI; aus RBSHELL von 5.1). Programme, die byteweise lesen (MEM von FreeDOS liest MEM.DE so,
; 5 KB = 5.000 Ausfluege), holen sich hier 1 KB auf einmal: READ mit
; CX <= CSZ an derselben SFT innerhalb des Puffers wird ohne Ausflug
; bedient. Jeder andere Redirector-Aufruf (WRITE, CLOSE, ...) verwirft den
; Puffer; die Lage steht in der SFT (+15h), Seek setzt sie dort direkt.
CSZ     equ     1024
rd_cache:
        push    bx
        push    dx
        push    si
        push    ds
        mov     [cs:cwant], cx
        mov     byte [cs:cfail], 0
.again: cmp     byte [cs:cvalid], 0
        je      .fill
        cmp     di, [cs:csft]
        jne     .fill
        mov     bx, es
        cmp     bx, [cs:csft + 2]
        jne     .fill
        mov     bx, [es:di + 0x0B]      ; Handle von RBOX
        cmp     bx, [cs:chnd]
        jne     .fill
        mov     ax, [es:di + 0x15]      ; Lage - Pufferanfang
        mov     dx, [es:di + 0x17]
        sub     ax, [cs:cpos]
        sbb     dx, [cs:cpos + 2]
        jnz     .fill                   ; davor oder weit dahinter
        cmp     ax, [cs:clen]
        jae     .fill2                  ; hinter dem Puffer
        mov     bx, [cs:clen]
        sub     bx, ax                  ; BX = noch im Puffer
        mov     cx, [cs:cwant]
        cmp     cx, bx
        jbe     .serve
        cmp     word [cs:clen], CSZ     ; Puffer endet vor dem Dateiende:
        je      .fill                   ; neu fuellen; sonst Dateiende
        mov     cx, bx
.serve: push    es                      ; CX Byte ab cbuf + AX in die DTA
        push    di
        lds     si, [cs:sda]
        les     di, [si + 0x0C]
        push    cs
        pop     ds
        mov     si, cbuf
        add     si, ax
        push    cx
        cld
        rep     movsb
        pop     cx
        pop     di
        pop     es
        add     [es:di + 0x15], cx      ; Lage weiter
        adc     word [es:di + 0x17], 0
        pop     ds
        pop     si
        pop     dx
        pop     bx
        clc
        sti
        retf    2
.fill2: cmp     word [cs:clen], CSZ     ; Dateiende schon im Puffer: 0
        je      .fill
        xor     cx, cx
        xor     ax, ax
        jmp     short .serve
.fill:  cmp     byte [cs:cfail], 0
        jne     .fail
        mov     ax, [es:di + 0x15]      ; Lage merken
        mov     [cs:cpos], ax
        mov     ax, [es:di + 0x17]
        mov     [cs:cpos + 2], ax
        lds     si, [cs:sda]            ; DTA kurz auf den Puffer
        mov     ax, [si + 0x0C]
        mov     [cs:cdta], ax
        mov     ax, [si + 0x0E]
        mov     [cs:cdta + 2], ax
        mov     word [si + 0x0C], cbuf
        mov     [si + 0x0E], cs
        mov     cx, CSZ
        mov     ax, 0x1008              ; RBOX: READ in den Puffer
        int     0xE0
        lds     si, [cs:sda]            ; DTA zurueck (Flags bleiben)
        mov     ax, [cs:cdta]
        mov     [si + 0x0C], ax
        mov     ax, [cs:cdta + 2]
        mov     [si + 0x0E], ax
        jnz     .fail                   ; nicht unser
        jc      .fail                   ; Fehler: normaler Weg meldet ihn
        mov     ax, [cs:cpos]           ; Lage wie vorher
        mov     [es:di + 0x15], ax
        mov     ax, [cs:cpos + 2]
        mov     [es:di + 0x17], ax
        mov     [cs:clen], cx
        mov     [cs:csft], di
        mov     [cs:csft + 2], es
        mov     ax, [es:di + 0x0B]
        mov     [cs:chnd], ax
        mov     byte [cs:cvalid], 1
        mov     byte [cs:cfail], 1      ; zweimal fuellen: nicht noch mal
        jmp     .again
.fail:  mov     byte [cs:cvalid], 0
        mov     byte [cs:cfail], 0
        mov     cx, [cs:cwant]
        pop     ds
        pop     si
        pop     dx
        pop     bx
        mov     ax, 0x1108
        jmp     int2f.pass

cvalid: db      0
cfail:  db      0
cwant:  dw      0
clen:   dw      0
cpos:   dd      0
csft:   dd      0
chnd:   dw      0
cdta:   dd      0
sda:    dd      0
cbuf:   times   CSZ db 0

ENVSZ     equ 1024
RDSZ      equ ENVSZ
SVSZ      equ 768
t_mdos    db "MDOS=X:\DOS\MDOS", 0
t_setver  db "X:\DOS\MDOS\SETVER.LST", 0
dmask     dd 0
mine      times 26 db 0         ; von BOXSHELL eingehaengte Laufwerke
old21     dd 0
dbuf      times 32 db 0
old2f     dd 0

t_path    db "PATH=X:\DOS\MDOS;X:\DOS\COMMAND", 0
T_PLEN    equ     $ - t_path - 6         ; ohne "PATH=" und die Null
t_nls     db "NLSPATH=X:\DOS\MDOS", 0
          db "LANG=DE", 0
          db "DIRCMD=/OGN", 0           ; DIR: Verzeichnisse zuerst (wie /O)
t_envend:
t_blaster db "BLASTER=A220 I5 D1 H5 P330 T6", 0  ; SB16; IRQ 5 oder 7 geht beides
has_bl    db 0
t_ini     db "X:\DOS\MDOS\DOSBOX.INI", 0
t_star    db "*", 0
t_cmdcom  db "COMMAND.COM", 0
k_xms     db "XMS_MEMORY_LIMIT", 0
k_ver     db "DOS_VERSION", 0
k_ems     db "EMS_MEMORY_LIMIT", 0
k_hk      db "POPF_PATCH", 0, 0       ; je 12 Byte, Bit 0/1/2
          db "SB_IRQ_IDLE", 0
          db "IF_WATCHDOG", 0
          db "PVI", 0, 0, 0, 0, 0, 0, 0, 0, 0
          db "ADLIB_COPY", 0, 0         ; Bit 4: Vorgabe aus (hk = 15)
          db "HW_TIMER", 0, 0, 0, 0     ; Bit 5: Vorgabe aus
          db "SHARE", 0, 0, 0, 0, 0, 0, 0   ; Bit 6: Vorgabe an
hk        db 79
idles     dw 0
k_idle    db "IDLE_SENSITIVITY", 0
k_dpmi    db "DPMI_MEMORY_LIMIT", 0
dpmimb    dw 0
xmskb     dw 2048
emskb     dw 2048
dosver    dw 0
ibuf      dw 0
pname     times 13 db 0
t_cspec   db "COMSPEC=", 0
t_comspec db "X:\DOS\MDOS\COMMAND.COM", 0
          times 12 db 0                 ; Platz fuer \Name (anderes DOS)
t_cmd     db " X:\DOS\MDOS\ /E:1024 /C ", 0
          times 12 db 0
t_bscom   db "\COMMAND.COM", 0
t_kauto   db "/K ", 0
t_autoexec db "X:\AUTOEXEC.BAT", 0
t_kbox    db "/K X:\DOS\MDOS\BOXAUTO.BAT ", 0   ; ruft die AUTOEXEC.BAT
t_bpath   db " X:\DOS\MDOS X:\DOS\COMMAND", 0    ; und stellt das vor PATH
t_hello   db "DOS-Box von AT-DOS ", ATDOS_VER, " (FreeDOS-Kern, FreeCOM) - EXIT beendet die Box.", 13, 10
          db "H", 84h, "ngt sie: Strg+Alt+Ende bricht sie ab.", 13, 10, "$"
t_hello2  db "DOS-Box von AT-DOS ", ATDOS_VER, " - EXIT beendet die Box.", 13, 10
          db "H", 84h, "ngt sie: Strg+Alt+Ende bricht sie ab.", 13, 10, "$"
t_hello3  db "DOS-Box von AT-DOS ", ATDOS_VER, " (eigener Kern ATDOSCM, FreeCOM) - EXIT beendet die Box.", 13, 10
          db "H", 84h, "ngt sie: Strg+Alt+Ende bricht sie ab.", 13, 10, "$"
t_acom    db "A:\COMMAND.COM", 0
t_acmd    db " A:\ /E:1024 /C ", 0
notfd     db 0
nok       db 0                          ; 1: COMMAND.COM ohne /K
nstart    db 0                          ; 1: Notstart (F5) - ohne INI/AUTOEXEC
mdos_miss db 0                          ; 1: PATH der AUTOEXEC.BAT ohne \DOS\MDOS
                                        ; oder \DOS\COMMAND
owncm     db 0                          ; 1: eigener Kern ATDOSCM.SYS
a4409     dw 08C2h                      ; 4409h: MS-DOS 08C2h, PC DOS 48C2h
t_prompt  db "PROMPT=$P$G", 0
t_path2   db "PATH="
          times 60 db 0
drvpos    dw t_mdos+5, t_setver, t_path+5, t_path+17, t_comspec, t_cmd+1
          dw t_autoexec, t_ini, t_nls+8, t_kbox+3, t_bpath+1, t_bpath+13, 0
pblock    dw 0                          ; Umgebung erben
pb_tail   dw tail, 0
pb_fcb1   dw fcb, 0
pb_fcb2   dw fcb2, 0
fcb       times 16 db 0
fcb2      times 16 db 0
tail      times 130 db 0
cmd       times 122 db 0
svtab     times SVSZ db 0               ; bleibt resident (LoL+37h)
          align 16
envbuf    times ENVSZ db 0
          times 256 db 0
stack_top:
rdbuf     equ envbuf                    ; Lesepuffer, vor dem Aufbau der Umgebung
; ---- nur beim Start (ab_merge), danach frei bis auf die Umgebung ---------
          align 16
menv:
; X:\DOS\MDOS;X:\DOS\COMMAND vor AB_VAL stellen: ein PATH aus der AUTOEXEC.BAT ersetzt
; den der Box ganz, dann fanden COMMAND, COMMAND4, MEM usw. nichts mehr
; (vom Nutzer gemeldet); vorn, weil in X:\DOS das MEM von AT-DOS liegt,
; das in der Box nicht laeuft (seit 6.10 in X:\DOS\COMMAND, dort auch die
; gebundenen Programme fuer beide Welten). Steht es schon drin, nimmt ab_dedup die zweite
; Nennung wieder heraus.
ab_mdos:                                ; X:\DOS\MDOS;X:\DOS\COMMAND; vor AB_VAL
        push    es
        push    ds
        pop     es
        mov     si, AB_VAL
.e:     cmp     byte [si], 0
        je      .f
        inc     si
        jmp     .e
.f:     cmp     si, AB_VAL + AB_VSZ - T_PLEN - 2
        jae     .r
        mov     cx, si
        sub     cx, AB_VAL
        inc     cx                      ; mit der Null
        lea     di, [si + T_PLEN + 1]
        std                             ; nach hinten schieben
        rep     movsb
        cld
        mov     di, AB_VAL
        mov     bx, t_path + 5          ; Laufwerke sind schon gesetzt
        mov     cx, T_PLEN
.c:     mov     al, [cs:bx]
        stosb
        inc     bx
        loop    .c
        mov     al, ';'
        stosb
.r:     pop     es
        ret

ab_dedup:                               ; doppelte Teile in AB_VAL weg
        mov     si, AB_VAL
        mov     bp, AB_OUT
.next:  mov     bx, si
.f:     mov     al, [bx]
        test    al, al
        jz      .fe
        cmp     al, ';'
        je      .fe
        inc     bx
        jmp     .f
.fe:    mov     cx, bx
        sub     cx, si
        jcxz    .adv
        mov     di, AB_OUT
.s:     cmp     di, bp
        jae     .add
        push    si
        push    di
        push    cx
        repe    cmpsb
        jne     .ne
        cmp     di, bp
        je      .dup
        cmp     byte [di], ';'
        je      .dup
.ne:    pop     cx
        pop     di
        pop     si
.sk:    cmp     di, bp
        jae     .add
        mov     al, [di]
        inc     di
        cmp     al, ';'
        jne     .sk
        jmp     .s
.dup:   pop     cx
        pop     di
        pop     si
        jmp     .adv
.add:   mov     di, bp
        cmp     di, AB_OUT
        je      .a1
        mov     al, ';'
        stosb
.a1:    rep     movsb
        mov     bp, di
.adv:   mov     si, bx
        cmp     byte [si], 0
        je      .done
        inc     si
        jmp     .next
.done:  mov     di, bp
        mov     byte [di], 0
        mov     si, AB_OUT
        mov     di, AB_VAL
.c:     lodsb
        stosb
        test    al, al
        jnz     .c
        ret

ab_getline:                             ; DS:SI -> Zeile nach AB_LINE
        mov     di, AB_LINE
        mov     cx, 127
.g:     lodsb
        test    al, al
        jz      .e0
        cmp     al, 0x1A
        je      .e0
        cmp     al, 13
        je      .eol
        cmp     al, 10
        je      .z
        jcxz    .g                      ; zu lang: Rest uebergehen
        stosb
        dec     cx
        jmp     .g
.eol:   cmp     byte [si], 10
        jne     .z
        inc     si
        jmp     .z
.e0:    dec     si
.z:     mov     byte [di], 0
        ret

ab_skipws:
        cmp     byte [si], ' '
        je      .s
        cmp     byte [si], 9
        jne     .r
.s:     inc     si
        jmp     ab_skipws
.r:     ret

; Neuer PATH an DS:SI (roh): ohne %PATH% bestimmt er allein, ob X:\DOS\MDOS
; und X:\DOS\COMMAND nach der AUTOEXEC.BAT noch im PATH stehen (mdos_miss); SI bleibt
ab_pchk:
        mov     dx, k_ppath
        call    ab_find
        jnc     .r                      ; %PATH% darin: erbt den Stand
        mov     byte [cs:mdos_miss], 1
        mov     dx, k_mdos
        call    ab_find
        jc      .r
        mov     dx, k_comd
        call    ab_find
        jc      .r
        mov     byte [cs:mdos_miss], 0
.r:     ret

ab_find:                                ; CS:DX (gross) in DS:SI? CF = 0: ja
        push    si
        push    di
        push    bx
.o:     mov     di, si
        mov     bx, dx
.i:     mov     ah, [cs:bx]
        test    ah, ah
        jz      .yes
        mov     al, [di]
        test    al, al
        jz      .no
        call    ab_up
        cmp     al, ah
        jne     .nx
        inc     di
        inc     bx
        jmp     .i
.nx:    cmp     byte [si], 0
        je      .no
        inc     si
        jmp     .o
.yes:   clc
        jmp     .e
.no:    stc
.e:     pop     bx
        pop     di
        pop     si
        ret

k_ppath db "%PATH%", 0
k_mdos  db "\DOS\MDOS", 0
k_comd  db "\DOS\COMMAND", 0

ab_up:  cmp     al, 'a'                 ; AL gross
        jb      .r
        cmp     al, 'z'
        ja      .r
        sub     al, 0x20
.r:     ret

ab_kw:                                  ; CS:BX Schluesselwort an DS:SI?
        push    si                      ; CF = 0: ja, SI dahinter
.m:     mov     al, [cs:bx]
        test    al, al
        jz      .ok
        mov     ah, al
        lodsb
        call    ab_up
        cmp     al, ah
        jne     .no
        inc     bx
        jmp     .m
.ok:    mov     al, [si]                ; dahinter Trenner
        cmp     al, ' '
        je      .y
        cmp     al, 9
        je      .y
        cmp     al, '='
        je      .y
        cmp     al, ';'
        je      .y
.no:    pop     si
        stc
        ret
.y:     add     sp, 2
        clc
        ret

ab_doline:
        mov     si, AB_LINE
        call    ab_skipws
        cmp     byte [si], '@'
        jne     .k
        inc     si
        call    ab_skipws
.k:     mov     bx, k_path
        call    ab_kw
        jnc     .path
        mov     bx, k_prompt
        call    ab_kw
        jnc     .prompt
        mov     bx, k_set
        call    ab_kw
        jnc     .set
        ret
.path:  mov     bx, k_path
        call    ab_eq
        cmp     byte [si], 0            ; PATH allein zeigt nur an
        je      .r
        call    ab_kname
        call    ab_pchk                 ; \DOS\MDOS noch im PATH?
        cmp     word [si], ';'          ; "PATH ;" loescht
        je      .del
        call    ab_expand
        mov     si, AB_VAL              ; Pfade gross wie COMMAND.COM
.pu:    lodsb
        call    ab_up
        mov     [si - 1], al
        test    al, al
        jnz     .pu
        call    ab_mdos                 ; X:\DOS\MDOS muss bleiben
        call    ab_dedup
        jmp     .add
.prompt: mov    bx, k_prompt
        call    ab_eq
        call    ab_kname
        cmp     byte [si], 0
        je      .del
        call    ab_expand
        jmp     .add
.set:   call    ab_skipws
        mov     di, AB_NAME
.sn:    lodsb
        test    al, al
        jz      .r
        cmp     al, '='
        je      .se
        call    ab_up
        stosb
        cmp     di, AB_NAME + 120
        jb      .sn
        ret
.se:    mov     byte [di], 0
        cmp     di, AB_NAME
        je      .r
        push    si
        mov     si, AB_NAME
        mov     bx, k_cspec
        call    ab_kw0
        pop     si
        jnc     .r                      ; COMSPEC gehoert der Box
        cmp     byte [si], 0
        je      .del
        call    ab_expand
.add:   call    env_add
.r:     ret
.del:   mov     si, AB_NAME
        jmp     env_del

ab_eq:  call    ab_skipws               ; Leerraum und ein "=" ueberspringen
        cmp     byte [si], '='
        jne     .r
        inc     si
        call    ab_skipws
.r:     ret

ab_kname:                               ; CS:BX -> AB_NAME, SI bleibt
        push    si
        mov     di, AB_NAME
.c:     mov     al, [cs:bx]
        stosb
        inc     bx
        test    al, al
        jnz     .c
        pop     si
        ret

ab_kw0:                                 ; DS:SI genau gleich CS:BX? CF = 0
.m:     mov     al, [cs:bx]
        cmp     al, [si]
        jne     .no
        test    al, al
        jz      .y
        inc     si
        inc     bx
        jmp     .m
.no:    stc
        ret
.y:     clc
        ret

ab_expand:                              ; DS:SI -> AB_VAL, %NAME% ersetzt
        mov     di, AB_VAL
.e:     lodsb
        test    al, al
        jz      .end
        cmp     al, '%'
        je      .pct
.put:   cmp     di, AB_VAL + AB_VSZ - 1
        jae     .e
        stosb
        jmp     .e
.pct:   cmp     byte [si], '%'          ; %% = %
        jne     .var
        inc     si
        jmp     .put
.var:   mov     bx, si
.f:     mov     al, [bx]
        test    al, al
        jz      .lit
        cmp     al, '%'
        je      .got
        inc     bx
        jmp     .f
.lit:   mov     al, '%'
        jmp     .put
.got:   push    di
        mov     di, AB_TNAM
.n:     cmp     si, bx
        je      .nd
        lodsb
        call    ab_up
        stosb
        jmp     .n
.nd:    mov     byte [di], 0
        pop     di
        inc     si
        push    si
        mov     si, AB_TNAM
        push    di
        call    env_find                ; aendert DI
        pop     di
        jc      .nv
        mov     si, bx
.cv:    lodsb
        test    al, al
        jz      .nv
        cmp     di, AB_VAL + AB_VSZ - 1
        jae     .nv
        stosb
        jmp     .cv
.nv:    pop     si
        jmp     .e
.end:   mov     byte [di], 0
        ret

env_find:                               ; DS:SI Name -> DI Eintrag, BX Wert
        xor     di, di                  ; CF = 1: fehlt
.l:     cmp     byte [di], 0
        je      .nf
        push    si
        push    di
.c:     mov     al, [si]
        test    al, al
        jz      .eq
        cmp     al, [di]
        jne     .ne
        inc     si
        inc     di
        jmp     .c
.eq:    cmp     byte [di], '='
        jne     .ne
        lea     bx, [di + 1]
        pop     di
        pop     si
        clc
        ret
.ne:    pop     di
        pop     si
.s:     cmp     byte [di], 0
        je      .s2
        inc     di
        jmp     .s
.s2:    inc     di
        jmp     .l
.nf:    stc
        ret

env_end:                                ; DI -> abschliessende Null
        xor     di, di
.l:     cmp     byte [di], 0
        je      .r
.s:     inc     di
        cmp     byte [di - 1], 0
        jne     .s
        jmp     .l
.r:     ret

env_del:                                ; Eintrag DS:SI entfernen
        call    env_find
        jc      .r
        mov     si, di
.s:     lodsb
        test    al, al
        jnz     .s
.m:     cmp     byte [si], 0
        je      .fin
.c:     lodsb
        stosb
        test    al, al
        jnz     .c
        jmp     .m
.fin:   mov     byte [di], 0
.r:     ret

env_add:                                ; AB_NAME=AB_VAL setzen
        mov     si, AB_NAME
        call    env_del
        call    env_end
        mov     ax, di
        mov     si, AB_NAME
        call    .len
        mov     si, AB_VAL
        call    .len
        add     ax, 2
        cmp     ax, AB_ENV - 1
        ja      .r                      ; kein Platz: auslassen
        mov     si, AB_NAME
.n:     lodsb
        test    al, al
        jz      .q
        stosb
        jmp     .n
.q:     mov     al, '='
        stosb
        mov     si, AB_VAL
.v:     lodsb
        stosb
        test    al, al
        jnz     .v
        mov     byte [di], 0
.r:     ret
.len:   cmp     byte [si], 0
        je      .lr
        inc     si
        inc     ax
        jmp     .len
.lr:    ret

k_path: db      "PATH", 0
k_prompt: db    "PROMPT", 0
k_set:  db      "SET", 0
k_cspec: db     "COMSPEC", 0
          times (ENVSZ - ($ - menv)) * ((ENVSZ - ($ - menv)) > 0) db 0
trans_end:
