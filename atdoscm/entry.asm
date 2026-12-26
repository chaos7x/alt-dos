; SPDX-License-Identifier: GPL-2.0-or-later
; ATDOSCM.SYS - eigener DOS-Kern fuer die DOS-Boxen von AT-DOS 6.3
; (docs/DOSKERN.md): Einsprung, Interrupt-Eingaenge, Stapel.
;
; Aufbau wie der AT-DOS-Kernel: Code (CGROUP) und Daten (DGROUP) getrennt,
; als DOS-EXE gelinkt, build.sh nimmt den Kopf ab. Der AT-DOS-Kernel legt
; die Datei an 0070:0000 der Box und startet sie dort (kernel.c load_cm);
; die ersten 16 Byte des Codes springen nach boot.
;
; DOS=HIGH wie MS-DOS 5: gibt der XMS-Treiber der Box die HMA her, kommt
; der Code nach FFFF:0010 (Code-Offsets beginnen deshalb bei 10h) und die
; Daten ruecken nach 0070:0000 - unten bleiben nur Daten und die kleinen
; Eingaenge (Segment LTEXT in DGROUP: alle Interruptvektoren, Geraete-
; koepfe, Laendertabelle zeigen dorthin). Sonst bleibt alles, wie es
; geladen wurde (Code ab 0070:0000, Daten dahinter).
;
; A20: beim Start eines Programms schaltet der Kern A20 aus (EXEPACK-
; Entpacker rechnen mit dem Umlauf an 1 MB, wie FreeDOS), der Eingang von
; INT 21h schaltet es wieder ein, wenn FFFF:0090 auf 0000:0080 umlaeuft.
;
; INT 21h: Register auf den Stapel des Aufrufers (Rahmen wie struct frame
; in cm.h), Wechsel auf den Kernstapel, int21_c(Rahmen) liefert den Rahmen,
; ueber den zurueckgekehrt wird - normal derselbe, bei EXEC ein neuer auf
; dem Stapel des Kindes, beim Programmende der des Elternprogramms.
; InDOS zaehlt die Tiefe; ein Aufruf aus dem Kern heraus (INT 24h, TSR in
; INT 28h) nimmt den zweiten Stapel.

cpu 8086

segment _TEXT    public class=CODE align=16 use16
segment _TEXTEND public class=CODE align=16 use16
segment DOSHDR   public class=DATA align=16 use16
segment LTEXT    public class=DATA align=16 use16
segment CONST    public class=DATA align=2 use16
segment CONST2   public class=DATA align=2 use16
segment _DATA    public class=DATA align=2 use16
segment _BSS     public class=BSS  align=2 use16
segment ZZEND    public class=BSS  align=16 use16
group CGROUP _TEXT _TEXTEND
group DGROUP DOSHDR LTEXT CONST CONST2 _DATA _BSS ZZEND

extern cm_main_
extern int21_c_
extern int2f12_c_
extern int25_c_
extern int26_c_
extern _old2f
extern _setver_dx
extern _xms_ent

segment _TEXT
..start:
global _start
_start:                                 ; Offset 0: wird nur unten ausgefuehrt
        jmp     near boot
        times   16 - ($ - $$) nop       ; ab 10h: in der HMA FFFF:0010

boot:   cli
        cld
        mov     bp, cs                  ; Ladesegment (0070h)
        mov     ax, text_end            ; Daten: Absatz hinter dem Code
        mov     cl, 4
        shr     ax, cl
        add     ax, bp
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     sp, kstack_top
        mov     di, bss_start           ; BSS nullen (steht nicht in der Datei)
        mov     cx, kend
        sub     cx, di
        xor     al, al
        rep     stosb
        mov     [hent + 2], cs
        mov     [hent12 + 2], cs
        mov     [hent25 + 2], cs
        mov     [hent26 + 2], cs
        sti
        mov     ax, 4300h               ; XMS da?
        int     2Fh
        cmp     al, 80h
        jne     .low
        mov     ax, 4310h
        int     2Fh
        mov     [_xms_ent], bx
        mov     [_xms_ent + 2], es
        mov     ah, 01h                 ; HMA anfordern
        mov     dx, 0FFFFh
        call    far [_xms_ent]
        cmp     ax, 1
        jne     .low
        mov     ah, 05h                 ; A20 ein (lokal)
        call    far [_xms_ent]
        cmp     ax, 1
        jne     .nohma
        push    ds                      ; Code nach FFFF:0010
        mov     ds, bp
        mov     ax, 0FFFFh
        mov     es, ax
        mov     si, 16
        mov     di, si
        mov     cx, text_end
        sub     cx, si
        rep     movsb
        pop     ds
        mov     byte [_in_hma], 1
        mov     word [hent + 2], 0FFFFh
        mov     word [hent12 + 2], 0FFFFh
        mov     word [hent25 + 2], 0FFFFh
        mov     word [hent26 + 2], 0FFFFh
        mov     ax, 0FFFFh
        push    ax
        mov     ax, .hi
        push    ax
        retf
.hi:    cli                             ; jetzt in der HMA: Daten nach unten
        mov     es, bp
        xor     si, si
        xor     di, di
        mov     cx, kend
        rep     movsb
        mov     ds, bp
        mov     es, bp
        mov     ss, bp
        mov     sp, kstack_top
        sti
        jmp     short .low
        times   0D0h - ($ - $$) nop     ; FFFF:00D0: hier steht mit HMA der
        times   5 nop                   ; Sprung zu call5_entry (kern.c)
.nohma: mov     ah, 02h                 ; HMA zurueck
        call    far [_xms_ent]
.low:   push    ds
        pop     es
        call    cm_main_
.hang:  hlt
        jmp     .hang

; Einspruenge aus den Eingaengen von INT 21h und INT 2Fh 12xxh (fern)
h21:    call    int21_c_
        retf
h12:    call    int2f12_c_
        retf
h25:    call    int25_c_
        retf
h26:    call    int26_c_
        retf

; ---- Kopf des Datensegments wie MS-DOS: Liste der Listen bei DS:0026h ----
; (Programme wie MEM holen DS ueber INT 2Fh 1203h und lesen dort direkt)
segment DOSHDR
        times   24h db 0
global _lol_area
_lol_area: times 82h db 0               ; LoL-2 (erster MCB) .. LoL+7Fh
; Bootsektor-Puffer (dpb_of), dann die SDA bei DS:0320h wie MS-DOS 5/6:
; IFSHLP.SYS (MS Client) liest WFP_START, THISCDS usw. an diesen festen
; Stellen ueber das DOS-Datensegment (INT 21h 34h, DS beim Aufruf des
; Redirectors) und laesst den Client sonst nicht starten bzw. reicht keine
; Dateiaufrufe an ihn weiter. Die FASTOPEN-Tabelle steht wie bei MS-DOS
; 6.22 bei DS:0D30h: DEFRAG liest sie dort und bricht sonst mit "FASTOPEN
; entdeckt" ab. Die SFT liegt im BSS.
; Vor bsec der Kopf eines leeren Plattenpuffers wie MS-DOS 5/6 (Ring aus
; einem Eintrag, Laufwerk FFh = frei): LoL+12h -> LoL+47h -> hier. Die
; echten Puffer hat der Kernel.
global _bsec, _sda, _fast_table, _bufhdr
_bufhdr: dw     _bufhdr wrt DGROUP, _bufhdr wrt DGROUP
        db      0FFh                    ; 04 Laufwerk: frei
        times   15 db 0                 ; 05 Flags, Sektor, FAT-Kopien, DPB
_bsec:  times 512 db 0
        times 320h - ($ - $$) db 0
_sda:   times 78Ch db 0                 ; SDA_SIZE (cm.h)
        times 0AB0h - ($ - $$) db 0
; Dateitabelle fuer FCB (LoL+1Ah, FCBS= bei MS-DOS): eigene Tabelle mit
; FCBS=4, an einer Paragraphengrenze, der Zeiger darauf hat wie bei MS-DOS
; Offset 0. MSD erkennt daran (ohne Netz) MS-DOS. Immer leer: der Kern
; fuehrt FCB-Dateien in der normalen SFT (fcb.c).
global _fcb_sft
_fcb_sft: dw    0FFFFh, 0FFFFh, 4       ; keine weitere Tabelle, 4 Eintraege
        times 4 * 3Bh db 0
        times 0D30h - ($ - $$) db 0     ; frei
_fast_table:
        dw      2                       ; zwei Eintraege (FASTOPEN, FASTSEEK)
        dw      fast_ret wrt DGROUP, 0  ; Segment setzt file_init (= DS)
        dw      fast_ret wrt DGROUP, 0
        db      0, 0                    ; FastOpenFlg, FastSeekFlg

; ---- Eingaenge im ersten MB (LTEXT, Teil von DGROUP: CS = DS) -----------
segment LTEXT
hent:   dw      h21, 0                  ; Code: CGROUP-Offset, Segment
hent12: dw      h12, 0
hent25: dw      h25, 0
hent26: dw      h26, 0
global _in_hma
_in_hma: db     0                       ; Code liegt in der HMA
global _a20_drop
_a20_drop: db   0                       ; nach dem Aufruf A20 aus (EXEC)
        align   2

; ---- INT 21h ---------------------------------------------------------------
; Rahmen wie SAVE_WORLD von MS-DOS (AX zuunterst, dann BX CX DX SI DI BP
; DS ES, darueber IP CS FLAGS) - INT 2Fh 1218h gibt ihn so heraus.
global int21_entry, int21_entry_, _int21_entry
_int21_entry:
int21_entry:
int21_entry_:                           ; ohne STI (Falle ohne VME); wer
                                        ; wartet, schaltet IF selbst ein
i21go:  push    es
        push    ds
        push    bp
        push    di
        push    si
        push    dx
        push    cx
        push    bx
        push    ax
        mov     di, hent                ; Ziel im Code: int21_c
dosgo:  mov     ax, sp                  ; DX:AX = Rahmen
        mov     dx, ss
        mov     bx, cs
        mov     ds, bx
        mov     cx, kstack_top          ; ohne CLI/STI: in der Box ist jedes
        inc     byte [_sda + 1]         ; davon eine Falle (386 ohne VME);
        cmp     dx, bx                  ; schon auf einem Kernstapel (INIT
        jne     .fr                     ; eines Treibers ruft 4402h, der
        mov     cx, ax                  ; Treiber dahinter wieder INT 21h):
        jmp     short .one              ; darunter weiter statt von oben
.fr:    cmp     word [kout_sp], 0       ; Kern ist mit bint draussen (der
        je      .f1                     ; Redirector ruft zurueck, auch
        mov     cx, [kout_sp]           ; mehrfach verschachtelt): unter
        jmp     short .one              ; dessen Stapelstand weiter
.f1:    cmp     byte [_sda + 1], 1      ; nach MOV SS sperrt die CPU selbst
        je      .one                    ; Interrupts bis nach dem MOV SP
        mov     cx, kstack2_top
.one:   mov     ss, bx
        mov     sp, cx
        cld
        mov     es, bx
        cmp     byte [_in_hma], 0
        je      .call
        call    a20chk
.call:  call    far [di]                ; -> DX:AX Rahmen zurueck
        cmp     byte [_a20_drop], 0
        je      .ret
        mov     byte [_a20_drop], 0
        push    ax
        push    dx
        mov     ah, 06h                 ; A20 aus (lokal): Programmstart
        call    far [_xms_ent]
        pop     dx
        pop     ax
.ret:   mov     ss, dx                  ; erst zurueck auf den Stapel des
        mov     sp, ax                  ; Aufrufers (MOV SS sperrt bis nach
        dec     byte [_sda + 1]         ; MOV SP), dann InDOS (ein INT 21h
                                        ; dazwischen nimmt den 2. Stapel)
        pop     ax
        pop     bx
        pop     cx
        pop     dx
        pop     si
        pop     di
        pop     bp
        pop     ds
        pop     es
        iret

; INT 2Fh 12xxh (DOS-intern, fuer Redirectoren und TSRs): gleicher Weg
i2f12:  push    es
        push    ds
        push    bp
        push    di
        push    si
        push    dx
        push    cx
        push    bx
        push    ax
        mov     di, hent12
        jmp     dosgo

; A20 an? FFFF:0090 (Code) gegen 0000:0080 (Vektor 20h) - gleich heisst
; Umlauf, dann ueber XMS lokal einschalten. Veraendert nur Flags.
a20chk: push    ax
        push    bx
        push    si
        push    es
        xor     si, si
        mov     es, si
        mov     ax, [es:80h]
        mov     bx, [es:82h]
        dec     si
        mov     es, si
        cmp     ax, [es:90h]
        jne     .ok
        cmp     bx, [es:92h]
        jne     .ok
        mov     ah, 05h
        call    far [_xms_ent]
.ok:    pop     es
        pop     si
        pop     bx
        pop     ax
        ret

; INT 20h = AH 00h, INT 27h = 31h mit DX Bytes -> Absaetze
global int20_entry, int20_entry_, _int20_entry
_int20_entry:
int20_entry:
int20_entry_:
        mov     ah, 0
        jmp     int21_entry
global int27_entry, int27_entry_, _int27_entry
_int27_entry:
int27_entry:
int27_entry_:
        add     dx, 15
        rcr     dx, 1                   ; Uebertrag mitnehmen
        shr     dx, 1
        shr     dx, 1
        shr     dx, 1
        mov     ax, 3100h
        jmp     int21_entry

; INT 22h (Vorgabe): Ende des ersten Prozesses - die Box ist fertig
global int22_entry, int22_entry_, _int22_entry
_int22_entry:
int22_entry:
int22_entry_:
        mov     ah, 4Dh
        int     21h
        mov     ah, 01h
        int     0E0h
.h:     hlt
        jmp     .h

; INT 23h (Vorgabe): Programm abbrechen
; CP/M-Einsprung (CALL 5 -> PSP:05h -> 0000:00C0 bzw. FFFF:00D0): CL =
; Funktion bis 24h, sonst AL = 0. Stapel: 000Ah, PSP, IP des Aufrufers ->
; Rahmen fuer IRET.
global _call5_entry
_call5_entry:
        push    bp
        mov     bp, sp
        push    ax
        mov     ax, [bp + 6]            ; IP des Aufrufers
        mov     [bp + 2], ax
        pushf
        pop     ax
        mov     [bp + 6], ax
        pop     ax
        pop     bp
        cmp     cl, 24h
        ja      .no
        mov     ah, cl
        jmp     int21_entry
.no:    mov     al, 0
        iret

global int23_entry, int23_entry_, _int23_entry
_int23_entry:
int23_entry:
int23_entry_:
        mov     ax, 4C03h
        jmp     int21_entry

; INT 24h (Vorgabe): Fehlschlag melden
global int24_entry, int24_entry_, _int24_entry
_int24_entry:
int24_entry:
int24_entry_:
        mov     al, 3
        iret

; INT 25h/26h (absolut lesen/schreiben): wie INT 21h, aber Ruecksprung mit
; RETF - die Flags des Aufrufers bleiben auf dem Stapel. Dafuer den
; IRET-Rahmen um ein Wort nach unten kopieren (IP CS FL FL).
global int25_entry, int25_entry_, _int25_entry
_int25_entry:
int25_entry:
int25_entry_:
        call    abs_frame
        push    es
        push    ds
        push    bp
        push    di
        push    si
        push    dx
        push    cx
        push    bx
        push    ax
        mov     di, hent25
        jmp     dosgo
global int26_entry, int26_entry_, _int26_entry
_int26_entry:
int26_entry:
int26_entry_:
        call    abs_frame
        push    es
        push    ds
        push    bp
        push    di
        push    si
        push    dx
        push    cx
        push    bx
        push    ax
        mov     di, hent26
        jmp     dosgo

; Stapel beim Aufruf: [Rueck] IP CS FL -> [Rueck] IP CS FL FL
abs_frame:
        sti
        push    ax                      ; Platz
        push    bp
        mov     bp, sp                  ; [bp+2] Platz [bp+4] Rueck
        push    ax                      ; [bp+6] IP [bp+8] CS [bp+10] FL
        mov     ax, [bp + 4]
        mov     [bp + 2], ax            ; Ruecksprung nach unten
        mov     ax, [bp + 6]
        mov     [bp + 4], ax            ; IP
        mov     ax, [bp + 8]
        mov     [bp + 6], ax            ; CS
        mov     ax, [bp + 10]
        mov     [bp + 8], ax            ; FL (fuer IRET), [bp+10] bleibt
        pop     ax
        pop     bp
        ret

;
; Blockgeraet der Box (Kopf devs[DV_BLK], DPB+13h): Programme wie DEFRAG
; (Norton) rufen den Treiber direkt auf. Lesen/Schreiben gehen ueber INT
; 25h/26h der Box (Paketform), also Schreiben nur mit Laufwerkssperre
; (LOCK, 440Dh 084Ah). Einheit = Laufwerk (DPB+1).
global blk_strat, blk_strat_, _blk_strat, blk_intr, blk_intr_, _blk_intr
_blk_strat:
blk_strat:
blk_strat_:
        mov     [cs:blk_req], bx
        mov     [cs:blk_req + 2], es
        retf
_blk_intr:
blk_intr:
blk_intr_:
        pushf
        push    ax
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        push    ds
        push    es
        lds     bx, [cs:blk_req]
        mov     al, [bx + 2]
        cmp     al, 4
        je      .rw
        cmp     al, 8
        je      .rw
        cmp     al, 9
        je      .rw
        cmp     al, 1                   ; Medium gewechselt? nein
        jne     .unk
        mov     byte [bx + 0Eh], 1
        mov     word [bx + 3], 0100h
        jmp     .out
.unk:   mov     word [bx + 3], 8103h    ; unbekannter Befehl
        jmp     .out
.rw:    mov     [cs:blk_cmd], al
        mov     ax, [bx + 14h]
        xor     dx, dx
        cmp     ax, 0FFFFh              ; 32-Bit-Sektor bei 1Ah
        jne     .s16
        mov     ax, [bx + 1Ah]
        mov     dx, [bx + 1Ch]
.s16:   mov     [cs:blk_pk], ax
        mov     [cs:blk_pk + 2], dx
        mov     ax, [bx + 12h]
        mov     [cs:blk_pk + 4], ax
        mov     ax, [bx + 0Eh]
        mov     [cs:blk_pk + 6], ax
        mov     ax, [bx + 10h]
        mov     [cs:blk_pk + 8], ax
        mov     al, [bx + 1]
        push    ds
        push    bx
        push    cs
        pop     ds
        mov     bx, blk_pk
        mov     cx, 0FFFFh
        cmp     byte [cs:blk_cmd], 4
        je      .rd
        int     26h
        jmp     .done
.rd:    int     25h
.done:  pop     si                      ; Flags, die INT 25h/26h liegen
        pop     bx                      ; lassen (CF bleibt)
        pop     ds
        jc      .err
        mov     word [bx + 3], 0100h
        jmp     .out
.err:   mov     ah, 81h                 ; Fehler + fertig, AL = Code
        mov     [bx + 3], ax
        mov     word [bx + 12h], 0
.out:   pop     es
        pop     ds
        pop     bp
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        pop     ax
        popf
        retf
blk_req dd      0
blk_pk  dw      0, 0, 0, 0, 0
blk_cmd db      0

; FASTOPEN/FASTSEEK nicht geladen (wie FastRet von MS-DOS)
fast_ret:
        mov     ax, 0FFFFh
        stc
        retf

; Fernaufruf der Laendertabelle (Zeichen umsetzen): nichts
global retf_entry, retf_entry_, _retf_entry
_retf_entry:
retf_entry:
retf_entry_:
        retf

; INT 28h (Leerlauf) und INT 2Ah (Netz): nichts
global iret_entry, iret_entry_, _iret_entry
_iret_entry:
iret_entry:
iret_entry_:
        iret

; INT 2Ah AH=00h: Netz installiert? (MSD, Installationsprogramme) - mit
; Netz AH = FFh wie ein geladener Redirector (dosint.c net_st)
extern _net_st
global int2a_entry, int2a_entry_, _int2a_entry
_int2a_entry:
int2a_entry:
int2a_entry_:
        or      ah, ah
        jnz     .r
        cmp     byte [cs:_net_st], 0
        je      .r
        mov     ah, 0FFh
.r:     iret

; INT 29h: Zeichen AL schnell ausgeben
global int29_entry, int29_entry_, _int29_entry
_int29_entry:
int29_entry:
int29_entry_:
        push    ax
        push    bx
        mov     ah, 0Eh
        mov     bx, 7
        int     10h
        pop     bx
        pop     ax
        iret

; INT 2Fh: SHARE da (1000h), Version fuer das naechste Programm (122Fh),
; sonst weiter an den alten Vektor (Stummel des Monitors: XMS, DPMI ...)
global int2f_entry, int2f_entry_, _int2f_entry
_int2f_entry:
int2f_entry:
int2f_entry_:
        cmp     ax, 1000h
        je      .share
        cmp     ah, 12h                 ; DOS-intern (122Fh: Version)
        jne     .n12
        cmp     al, 2Fh
        jne     i2f12
.n12:
        cmp     ax, 122Fh
        je      .ver
        cmp     ax, 4A01h               ; freie HMA (DOS=HIGH wie MS-DOS 5)
        je      .hma
        cmp     ax, 4A02h               ; HMA belegen (PROTMAN.DOS des MS
        je      .hmal                   ; Client legt sich dorthin)
        cmp     ax, 1100h               ; Netz: Redirector, LAN-Software
        je      i2f12                   ; (dosint.c net2f)
        cmp     ax, 0B800h
        je      i2f12
        cmp     ax, 0B809h
        je      i2f12
        cmp     ah, 11h                 ; 11xxh ohne Redirector davor:
        je      .nored                  ; Fehler 1 wie MS-DOS ohne Netz
        cmp     ah, 15h                 ; MSCDEX: Kernel (INT E0h 20h,
        je      .cd                     ; AL = Unterfunktion), wie BOXSHELL
        jmp     far [cs:_old2f]
.cd:    push    ax
        mov     ah, 20h
        int     0E0h                    ; ZF=1 erledigt, CF Fehler
        jnz     .cdn
        inc     sp                      ; AX ist das Ergebnis; INC laesst
        inc     sp                      ; CF stehen
        pushf
        cmp     ah, 20h                 ; AX nicht gesetzt: wie vorher
        jne     .cdr
        mov     ah, 15h
.cdr:   popf
        sti
        retf    2
.cdn:   pop     ax
        jmp     far [cs:_old2f]
.nored: mov     ax, 1
        stc
        sti
        retf    2
.hma:   xor     bx, bx
        cmp     byte [cs:_in_hma], 0
        je      .h0
        mov     bx, 0FFFFh
        mov     es, bx
        mov     di, [cs:.hnext]       ; hinter dem Code und dem Belegten
        mov     bx, 0FFF0h              ; bis zum Ende (FFFF:FFFFh), in
        sub     bx, di                  ; Absaetzen wie MS-DOS
        jnc     .hr
        xor     bx, bx
.hr:    iret
.h0:    mov     di, 0FFFFh              ; keine HMA: ES:DI = FFFF:FFFF
        mov     es, di
        iret
; 4A02h: BX Bytes -> ES:DI (FFFF:FFFF = nichts frei), BX = belegt (auf
; Absaetze gerundet); wie MS-DOS 5 ohne Freigabe (4A04h kam erst mit 7)
.hmal:  cmp     byte [cs:_in_hma], 0
        je      .h0
        add     bx, 15
        jc      .h0
        and     bl, 0F0h
        mov     di, 0FFF0h
        sub     di, [cs:.hnext]
        jc      .h0
        cmp     bx, di
        ja      .h0
        mov     di, 0FFFFh
        mov     es, di
        mov     di, [cs:.hnext]
        add     [cs:.hnext], bx
        iret
.hnext: dw      text_end
.share: mov     al, 0FFh
        iret
.ver:   mov     [cs:_setver_dx], dx
        iret

;
; Strg+C (exec.c cc_frame): Register wie beim INT-21h-Aufruf, darunter der
; IRET-Rahmen des Aufrufers. INT 23h; IRET oder RETF mit CF = 0 -> Aufruf
; wiederholen (Ergebnis-Flags behalten: RETF 2), CF = 1 -> Programm beenden.
global ctrlc_stub, ctrlc_stub_, _ctrlc_stub
_ctrlc_stub:
ctrlc_stub:
ctrlc_stub_:
        mov     [cs:cc_sp], sp
        clc
        int     23h
        jc      .abort
        cmp     sp, [cs:cc_sp]
        je      .again
        add     sp, 2
.again: int     21h
        retf    2
.abort: cmp     sp, [cs:cc_sp]
        je      .a2
        add     sp, 2
.a2:    mov     ax, 4C00h
        int     21h
cc_sp:  dw      0

; ---- Hilfen fuer C (im Code; DS = SS = Daten) ------------------------------
segment _TEXT

; void bint(unsigned n, struct rregs *r) - AX = n, DX = r
; struct rregs: ax bx cx dx si di bp ds es fl
global bint_
bint_:                                  ; wiedereintrittsfest: Waehrend des
        push    bx                      ; INT kann der Redirector selbst
        push    cx                      ; wieder INT 21h/2Fh 12xxh rufen,
        push    si                      ; und deren C-Teil wieder bint -
        push    di                      ; der Zeiger r liegt daher auf dem
        push    bp                      ; Stapel, nicht in einer festen
        push    ds                      ; Variablen (sonst Ergebnis in die
        push    es                      ; falsche Struktur)
        push    dx                      ; r
        push    word [kout_sp]          ; Stapelstand fuer Rueckrufe
        mov     [kout_sp], sp           ; (dosgo) waehrend des INT: unter
        sub     word [kout_sp], 16      ; Wort und IRET-Rahmen
        push    word [_bint_pw]         ; Wort vor dem INT (INT 2Fh 111Eh:
        mov     [cs:.n + 1], al         ; AX des Aufrufers wie MS-DOS
        jmp     short .go               ; $AssignOper; sonst stoert es nicht)
.go:    mov     bx, dx
        mov     ax, [bx + 0]
        mov     cx, [bx + 4]
        mov     dx, [bx + 6]
        mov     si, [bx + 8]
        mov     di, [bx + 10]
        mov     bp, [bx + 12]
        push    word [bx + 14]          ; DS
        mov     es, [bx + 16]
        mov     bx, [bx + 2]
        pop     ds
.n:     int     0                       ; (Nummer wird eingetragen)
        push    bp                      ; Flags ueber LAHF statt PUSHF -
        push    ds                      ; PUSHF ist in der Box ohne VME
        push    bx                      ; eine Falle; gebraucht werden
        push    ax                      ; nur CF und ZF (Bits 0-7)
        lahf
        mov     bp, sp                  ; [bp] ax bx ds bp, Wort, kout, r
        mov     bx, ss
        mov     ds, bx
        mov     bx, [bp + 10]
        mov     [kout_sp], bx
        mov     bx, [bp + 12]
        mov     [bx + 18], ah
        mov     byte [bx + 19], 0
        mov     [bx + 4], cx
        mov     [bx + 6], dx
        mov     [bx + 8], si
        mov     [bx + 10], di
        mov     [bx + 16], es
        pop     word [bx + 0]
        pop     word [bx + 2]
        pop     word [bx + 14]
        pop     word [bx + 12]
        add     sp, 6                   ; Wort, kout, r
        pop     es
        pop     ds
        pop     bp
        pop     di
        pop     si
        pop     cx
        pop     bx
        ret

; void start_frame(u16 ss, u16 sp) - AX = SS, DX = SP: in einen Rahmen
; springen (erstes Programm), kehrt nicht zurueck
global start_frame_
start_frame_:
        cli
        mov     ss, ax
        mov     sp, dx
        pop     ax
        pop     bx
        pop     cx
        pop     dx
        pop     si
        pop     di
        pop     bp
        pop     ds
        pop     es
        iret

; u16 xmscall(u16 ax, u16 dx, u16 *bx, u16 *dxo) - XMS-Treiber (_xms_ent)
global xmscall_
extern _xms_ent
xmscall_:
        push    bx
        push    cx
        push    si
        push    di
        push    bp
        push    es
        mov     si, bx
        mov     di, cx
        call    far [_xms_ent]
        mov     [si], bx
        mov     [di], dx
        pop     es
        pop     bp
        pop     di
        pop     si
        pop     cx
        pop     bx
        ret

; void devcall(u16 seg, u16 strat, u16 intr, u16 rq) - AX, DX, BX, CX:
; Treiber aufrufen wie DOS (ES:BX = Anforderung im Datensegment)
global devcall_
devcall_:
        push    ax
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        push    ds
        push    es
        mov     [cs:dv_seg], ax
        mov     [cs:dv_seg2], ax
        mov     [cs:dv_st], dx
        mov     [cs:dv_in], bx
        push    ds
        pop     es
        mov     bx, cx
        mov     ds, ax                  ; DS = Segment des Geraetekopfs wie
        xor     si, si                  ; MS-DOS (DEVIOCALL2: DS:SI); der
        push    es                      ; Stummel von PROTMAN.DOS liest
        push    bx                      ; ueber DS
        call    far [cs:dv_st]
        pop     bx
        pop     es
        mov     ds, [cs:dv_seg]
        xor     si, si
        call    far [cs:dv_in]
        pop     es
        pop     ds
        pop     bp
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        pop     ax
        ret
dv_st:  dw      0
dv_seg: dw      0
dv_in:  dw      0
dv_seg2: dw     0

; unsigned crit24(ax, di, bp, si) - AX, DX, BX, CX: INT 24h auf dem
; Stapel des Programms (SS:SP = _user_frame, Rahmen wie SAVE_WORLD) -> AX
extern _user_frame
global crit24_
crit24_:
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        push    ds
        push    es
        mov     [cs:c_ss], ss
        mov     [cs:c_sp], sp
        mov     di, dx
        mov     si, cx
        mov     bp, bx
        les     bx, [_user_frame]
        cli
        mov     dx, es
        mov     ss, dx
        mov     sp, bx
        sti
        int     24h
        cli
        mov     ss, [cs:c_ss]
        mov     sp, [cs:c_sp]
        sti
        pop     es
        pop     ds
        pop     bp
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        xor     ah, ah
        ret
c_ss:   dw      0
c_sp:   dw      0

; unsigned getds(void) - Segment der Daten (und der Eingaenge)
global getds_
getds_: mov     ax, ds
        ret

segment _TEXTEND                        ; Ende des Codes (auf 16 gerundet)
text_end:

segment _BSS
bss_start:
global _bint_pw, _sft_area
_sft_area: resb 6 + 40 * 3Bh            ; SFT (file.c, NSFT 40)
_bint_pw: resw  1
kout_sp: resw   1                       ; SP des Kerns, solange bint draussen
        resb    3072
kstack_top:
        resb    2048
kstack2_top:

segment ZZEND
kend:
global _cm_end
_cm_end:
