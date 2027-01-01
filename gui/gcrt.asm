; SPDX-License-Identifier: GPL-2.0-or-later
; GUI.EXE - Startcode und Hilfen in Assembler (NE, Watcom `format os2`,
; Speichermodell medium: Code fern, Daten nah in DGROUP).
;
; - Gate-Zeiger bei DS:0002 wie apps/crt0.asm (fapi.h ruft `call far [2]`)
; - tsw: kooperativer Wechsel zwischen den Win16-Tasks (je eigener Stapel)
; - tstart: erster Einsprung eines Win16-Programms (Register wie Windows)
; - int_entry: INT n aus einem Win16-Programm (FAPI_SEGCTL SEG_INTHND)
; - call16: Rueckruf in ein Win16-Programm (Fensterprozedur) mit dessen DS
; - fapi_sel: FAPI-Aufruf mit DS = beliebigem Selektor (Lesen/Schreiben
;   direkt in Segmente der Programme)

cpu 286

segment BEGDATA public class=BEGDATA align=16 use16
segment _DATA  public class=DATA align=2 use16
segment _BSS   public class=BSS  align=2 use16
segment STACK  stack  class=STACK align=16 use16
group DGROUP BEGDATA _DATA _BSS STACK
segment GCRT_TEXT public class=CODE align=1 use16

extern gui_main_, dos_int_, np_load_, gui_xcpt_, TASK_LIBS

segment BEGDATA
        dw      0
global _fapi_gate
_fapi_gate:
        dw      0x0000, 0x0023

segment _DATA
c16s_fn: dw 0, 0                        ; Ziel fuer call16s
global _nb_pfn, _nb_pes, _nb_pbx, _nb_pal, _nb_pds
_nb_pfn: dw 0, 0                        ; POST (netbios.c)
_nb_pes: dw 0
_nb_pbx: dw 0
_nb_pal: dw 0
_nb_pds: dw 0
nb_ssp:  dw 0
global _rg_ss, _rg_sp
_rg_ss: dw 0
_rg_sp: dw 0
global _ts_ax, _ts_bx, _ts_cx, _ts_dx, _ts_si, _ts_di, _ts_es, _ts_ds, _ts_ip, _ts_cs
_ts_ax: dw 0
_ts_bx: dw 0
_ts_cx: dw 0
_ts_dx: dw 0
_ts_si: dw 0
_ts_di: dw 0
_ts_es: dw 0
_ts_ds: dw 0
_ts_ip: dw 0
_ts_cs: dw 0

NIRCB   equ     4                       ; wie thelp.c
global _ir_cb
_ir_cb: times NIRCB dw 0, 0             ; InterruptRegister: Rueckrufe

segment GCRT_TEXT
..start:
global _start
_start:
        call    far gui_main_
        xor     bx, bx
        mov     ax, 3                   ; FAPI_EXIT
        call    far [0x0002]
.hang:  jmp     .hang

; void tsw(unsigned __far *save, unsigned ss, unsigned sp)  (cdecl, fern)
; sichert SS:SP des Laufenden nach save[0..1], laedt den neuen Stapel
global tsw_
global _tsw
_tsw:
tsw_:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        les     bx, [bp+6]              ; save
        mov     ax, [bp+10]             ; neues SS
        mov     dx, [bp+12]             ; neues SP
        mov     [es:bx], ss
        mov     [es:bx+2], sp
        mov     ss, ax                  ; sperrt Interrupts fuer den
        mov     sp, dx                  ; naechsten Befehl (kein CLI im Ring 3)
global _tsw_zur
_tsw_zur:                               ; auch "alte Stelle" fuer TaskGetCSIP
        pop     ds                      ; (thelp.c)
        pop     di
        pop     si
        pop     bp
        retf

; void xw_go(unsigned __far *save)  (cdecl, fern) - Win16-Programme in
; eigenem Prozess (split.c): wie tsw den Stapel der Hauptschleife merken,
; dann auf das Programm warten, das drueben rechnet. INT CDh faengt der
; Kernel (w16proc.c) ab und setzt die Register des Aufrufs ein, mit dem es
; sich meldet - nach der Frist die von tsw_zur
global _xw_go
_xw_go:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        les     bx, [bp+6]
        mov     [es:bx], ss
        mov     [es:bx+2], sp
        int     0CDh
        jmp     _tsw_zur

; Stapelrahmen fuer den ersten Wechsel in einen neuen Task:
; tsw nimmt ds, di, si, bp und kehrt per RETF nach tstart zurueck.
global _tstart
_tstart:
        call    far TASK_LIBS           ; DLLs des Programms (krnl.c)
        push    word [_ts_cs]
        push    word [_ts_ip]
        mov     bx, [_ts_bx]
        mov     cx, [_ts_cx]
        mov     dx, [_ts_dx]
        mov     si, [_ts_si]
        mov     di, [_ts_di]
        mov     es, [_ts_es]
        push    word [_ts_ds]
        mov     ax, [_ts_ax]
        xor     bp, bp
        pop     ds
        retf

; INT n aus einem Win16-Programm. Stapel: n, IP, CS, FLAGS (Kernel).
; Rahmen fuer C (struct iregs, von unten): di si dx cx bx ax es ds bp n ip cs fl
; np_entry: #NP auf ein noch nicht geladenes Segment (FAPI_SEGCTL
; SEG_NPHND): Stapel Selektor, IP, CS, FLAGS - IP zeigt auf den Befehl,
; IRET wiederholt ihn, nachdem np_load das Segment geladen hat
global _np_entry
_np_entry:
        push    bp
        push    ds
        push    es
        push    ax
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        mov     bp, sp
        mov     ax, DGROUP
        mov     ds, ax
        mov     ax, [bp+18]             ; Selektor
        mov     dx, [bp+20]             ; IP, CS des Zugriffs (GUI.LOG)
        mov     bx, [bp+22]
        call    far np_load_
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        pop     ax
        pop     es
        pop     ds
        pop     bp
        add     sp, 2
        iret

; ptr_entry: der Takt unterbrach ein Win16-Programm, eine Mausbewegung
; wartet (FAPI_SEGCTL SEG_PTRHND). Stapel 0, IP, CS, FLAGS. Steht CS in der
; GUI selbst, nichts tun (sie zeichnet vielleicht) - der naechste Takt
; versucht es wieder. Gezeichnet wird auf eigenem Stapel (krnl.c PT_STK).
extern gdi_ptrpoll_, _gui_ncs, _ptr_sss, _ptr_busy
global _ptr_entry
_ptr_entry:
        push    bp
        mov     bp, sp
        push    ds
        push    ax
        mov     ax, DGROUP
        mov     ds, ax
        mov     ax, [bp+6]              ; CS
        shr     ax, 3
        cmp     ax, [_gui_ncs]
        jbe     .out
        cmp     byte [_ptr_busy], 0
        jne     .out
        mov     byte [_ptr_busy], 1
        cpu 386
        pushad
        cpu 286
        push    es
        mov     ax, ds
        mov     es, ax
        cld
        mov     bx, sp
        mov     dx, ss
        mov     ss, [_ptr_sss]
        mov     sp, 2048
        push    dx
        push    bx
        call    far gdi_ptrpoll_
        pop     bx
        pop     dx
        mov     ss, dx
        mov     sp, bx
        mov     byte [_ptr_busy], 0
        pop     es
        cpu 386
        popad
        cpu 286
.out:   pop     ax
        pop     ds
        pop     bp
        add     sp, 2
        iret

; xcpt_entry: Ausnahme in der GUI oder einem Win16-Programm (FAPI_SEGCTL
; SEG_XCPTHND): eigener Stapel, SS:SP -> struct fapi_xcpt_info. gui_xcpt
; kehrt nicht zurueck (Task beendet -> Hauptschleife, sonst Ende der GUI)
global _xcpt_entry
_xcpt_entry:
        mov     ax, DGROUP
        mov     ds, ax
        mov     es, ax
        mov     ax, sp
        mov     dx, ss
        call    far gui_xcpt_           ; (struct fapi_xcpt_info __far *)
.h:     jmp     .h

global _int_entry
_int_entry:
        push    bp
        mov     bp, sp
        cmp     word [bp+2], 3          ; Haltepunkt, Einzelschritt: an die
        je      .dbg                    ; Debugger (InterruptRegister)
        cmp     word [bp+2], 1
        je      .dbg
        push    ds
        push    es
        push    ax
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        mov     bp, sp
        mov     ax, DGROUP
        mov     ds, ax
        mov     ax, bp
        mov     dx, ss
        call    far dos_int_            ; (struct iregs __far *) in DX:AX
        mov     bp, sp
        cmp     word [bp+18], 25h       ; INT 25h/26h: Flags bleiben wie
        je      .absrw                  ; bei DOS auf dem Stapel
        cmp     word [bp+18], 26h
        je      .absrw
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        pop     ax
        pop     es
        pop     ds
        pop     bp
        add     sp, 2                   ; n
        iret
; Stapel wie bei TOOLHELP: Ruecksprung, AX, Nummer, Griff, IP, CS, FLAGS;
; alle Register wie im Programm. RETF = weiter zum naechsten, sonst nimmt
; der Rueckruf 10 Byte weg und endet mit IRET. "Griff" ist hier die Stelle
; in ir_cb (je 4 Byte), damit mehrere Tasks zugleich darin stehen koennen.
.dbg:   pop     bp                      ; Nummer, IP, CS, FLAGS
        push    ax
        push    ax
        push    bp
        mov     bp, sp
        mov     ax, [bp+6]
        mov     [bp+4], ax              ; Nummer
        mov     word [bp+6], 0          ; Griff
        mov     ax, [bp+2]
        pop     bp
.next:  push    cs                      ; AX, Nummer, Griff, IP, CS, FLAGS
        push    word .next
        push    ax                      ; Platz fuer die Adresse
        push    ax
        push    ds
        push    bx
        push    bp
        mov     bp, sp
        mov     ax, DGROUP
        mov     ds, ax
.such:  mov     bx, [bp+18]
        cmp     bx, NIRCB * 4
        jae     .keiner
        add     word [bp+18], 4
        mov     ax, [bx+_ir_cb+2]
        test    ax, ax
        jz      .such
        mov     [bp+8], ax
        mov     ax, [bx+_ir_cb]
        mov     [bp+6], ax
        mov     ax, [bp+14]
        pop     bp
        pop     bx
        pop     ds
        retf                            ; -> Rueckruf
.keiner:                                ; niemand: einfach weiter
        and     word [bp+24], ~100h     ; ohne Einzelschritt
        mov     ax, [bp+14]
        pop     bp
        pop     bx
        pop     ds
        add     sp, 14                  ; Adresse, Ruecksprung, AX, Nummer,
        iret                            ; Griff
.absrw:
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        pop     ax
        pop     es
        pop     ds
        pop     bp
        add     sp, 2                   ; n
        push    bp
        mov     bp, sp
        push    word [bp+6]             ; Ergebnis-Flags (CF) setzen
        popf
        pop     bp                      ; aendert keine Flags
        retf                            ; FLAGS bleiben auf dem Stapel

; long call16a(void __far *fn, unsigned ds, unsigned nw, unsigned *w)  cdecl
; legt nw Worte aus w (nah, in DGROUP) der Reihe nach auf den Stapel
; (Pascal: erstes Argument zuerst), DS = ds, ruft fn; -> DX:AX
global _call16a
_call16a:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        push    es
        mov     cx, [bp+12]             ; nw
        mov     si, [bp+14]             ; w
.push:  jcxz    .go
        push    word [si]
        add     si, 2
        dec     cx
        jmp     .push
.go:    mov     ax, [bp+10]             ; DS des Programms
        push    cs                      ; Ruecksprung, darueber die
        push    word .ret               ; Argumente (Pascal)
        push    word [bp+8]
        push    word [bp+6]
        mov     es, ax
        mov     ds, ax
        retf                            ; -> fn
.ret:   pop     es
        pop     ds
        pop     di
        pop     si
        pop     bp
        retf

; long call16c(void __far *fn, unsigned ds, unsigned nw, unsigned __far *w)  cdecl
; wie call16a, aber fuer Ziele mit cdecl (Methoden der OLE-2-Schnittstellen,
; ole2.c): w[0] ist das erste Argument und liegt zuoberst, die Argumente
; raeumt hier SP aus BP weg (der Aufgerufene laesst sie liegen)
global _call16c
_call16c:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        push    es
        mov     cx, [bp+12]             ; nw
        les     si, [bp+14]             ; w (fern)
        add     si, cx
        add     si, cx                  ; hinter das letzte Wort
.push:  jcxz    .go
        sub     si, 2
        push    word [es:si]
        dec     cx
        jmp     .push
.go:    mov     ax, [bp+10]             ; DS des Programms
        push    cs
        push    word .ret
        push    word [bp+8]
        push    word [bp+6]
        mov     es, ax
        mov     ds, ax
        retf                            ; -> fn
.ret:   lea     sp, [bp-8]              ; Argumente weg (cdecl)
        pop     es
        pop     ds
        pop     di
        pop     si
        pop     bp
        retf

; long call16s(void __far *fn, unsigned ds, unsigned nw, unsigned *w,
;               unsigned ss, unsigned sp)  cdecl
; wie call16a, aber auf eigenem Stapel ss:sp (Lader selbstladender Module:
; Wine ruft BootApp/LoadAppSeg auf einem eigenen 0xFF00-Segment). Der alte
; SS:SP liegt oben auf dem neuen Stapel (verschachtelte Aufrufe gehen).
global _call16s
_call16s:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        push    es
        mov     cx, [bp+12]             ; nw
        mov     si, [bp+14]             ; w (nah, DGROUP)
        mov     di, [bp+10]             ; DS des Programms
        mov     ax, [bp+6]
        mov     [c16s_fn], ax
        mov     ax, [bp+8]
        mov     [c16s_fn+2], ax
        mov     ax, [bp+16]
        mov     dx, [bp+18]
        mov     bx, ss
        mov     bp, sp
        mov     ss, ax                  ; sperrt Unterbrechungen fuer den
        mov     sp, dx                  ; naechsten Befehl
        push    bx                      ; alter SS
        push    bp                      ; alter SP
.push:  jcxz    .go
        push    word [si]
        add     si, 2
        dec     cx
        jmp     .push
.go:    push    cs
        push    word .ret
        push    word [c16s_fn+2]
        push    word [c16s_fn]
        mov     es, di
        mov     ds, di
        retf                            ; -> fn (Pascal: raeumt die Argumente)
.ret:   pop     bp
        pop     bx
        mov     ss, bx
        mov     sp, bp
        pop     es
        pop     ds
        pop     di
        pop     si
        pop     bp
        retf

; unsigned call_lib(void __far *fn, unsigned ds, unsigned heap)  cdecl
; LibEntry einer Win16-DLL wie Windows: DS = DI = hInstance, CX = Halde,
; ES:SI = Befehlszeile (hier 0) -> AX (0 = gescheitert)
global _call_lib
_call_lib:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        push    es
        mov     ax, [bp+10]
        mov     cx, [bp+12]
        mov     di, ax
        xor     si, si
        mov     es, si
        push    cs
        push    word .ret
        push    word [bp+8]
        push    word [bp+6]
        mov     ds, ax
        retf
.ret:   pop     es
        pop     ds
        pop     di
        pop     si
        pop     bp
        retf

; unsigned fapi_sel(fn, sel, a1, a2, a3)  cdecl: FAPI mit DS = sel
global _fapi_sel
_fapi_sel:
        push    bp
        mov     bp, sp
        push    ds
        push    bx
        push    cx
        push    dx
        mov     ax, [bp+6]
        mov     bx, [bp+10]
        mov     cx, [bp+12]
        mov     dx, [bp+14]
        mov     ds, [bp+8]
        call    0x0023:0x0000
        pop     dx
        pop     cx
        pop     bx
        pop     ds
        pop     bp
        retf

; Fehlende Win16-Funktion: Programm anhalten (gui/w16ldr.c merkt sich
; Modul/Ordinalzahl vor dem Sprung hierher nicht - nur Abbruch)
extern w16_missing_
global _w16_stub
_w16_stub:
        mov     ax, DGROUP
        mov     ds, ax
        call    far w16_missing_
.h:     jmp     .h

; InitTask (KERNEL.91): Register-Schnittstelle wie Windows
extern init_task_c_
global _InitTask
_InitTask:
        push    ds
        mov     ax, DGROUP
        mov     ds, ax
        call    far init_task_c_
        mov     bx, [_ts_bx]
        mov     cx, [_ts_cx]
        mov     dx, [_ts_dx]
        mov     si, [_ts_si]
        mov     di, [_ts_di]
        mov     es, [_ts_es]
        mov     ax, [_ts_ax]
        pop     ds
        retf

; EntryAddrProc (KERNEL.667, Selbstlader): C-Teil in k16x.c, danach
; CX = AX | DX wie Windows 3.1 (Blinker prueft JCXZ, WfW 3.11 gemessen)
extern ENTRYADDRPROCC
global _EntryAddrProc
_EntryAddrProc:
        push    bp
        mov     bp, sp
        push    word [bp+8]             ; hmod
        push    word [bp+6]             ; ord
        call    far ENTRYADDRPROCC
        mov     cx, ax
        or      cx, dx
        pop     bp
        retf    4

; DOS3Call (KERNEL.102): wie INT 21h
global _Dos3Call
_Dos3Call:
        int     0x21
        retf

; Register-Schnittstellen nach Wine (docs/GUI-WIN16.md "Registeraufrufe"):
; alle Register bleiben erhalten; der C-Teil liest den Rahmen bei
; rg_ss:rg_sp (DS ES DI SI BP SP BX DX CX AX).
%macro REGCALL 2
extern %2
global %1
%1:
        pusha
        push    es
        push    ds
        mov     ax, DGROUP
        mov     ds, ax
        mov     [_rg_ss], ss
        mov     [_rg_sp], sp
        call    far %2
        pop     ds
        pop     es
        popa
        retf
%endmacro
REGCALL _keybd_event, rg_keybd_         ; USER.289
REGCALL _mouse_event, rg_mouse_         ; USER.299
REGCALL _K327, rg_paramerr_             ; KERNEL.327 HandleParamError
REGCALL _DebugBreak, rg_debug_          ; KERNEL.203

; NetBIOSCall (KERNEL.103): wie INT 5Ch, NCB bei ES:BX, Ergebnis in AL
; (gui/netbios.c, ueber den Dienst NETBIOS.EXE; ohne ihn FBh)
REGCALL _NetBIOSCall, rg_netbios_

; POST eines fertigen NCB (gui/netbios.c nb_fin): ES:BX = NCB, AL =
; Ergebnis, DS = nb_pds (IF bleibt an: CLI waere in Ring 3 ohne IOPL ein
; #GP). Auf dem Stapel FLAGS unter dem
; Ruecksprung - POST darf mit IRET (wie unter DOS) oder RETF enden, SP
; kommt aus nb_ssp zurueck.
global nb_postcall_
nb_postcall_:
        pusha
        push    ds
        push    es
        mov     [nb_ssp], sp
        mov     ax, [_nb_pal]
        mov     bx, [_nb_pbx]
        mov     es, [_nb_pes]
        pushf
        push    cs
        push    word .back
        push    word [_nb_pfn+2]
        push    word [_nb_pfn]
        mov     ds, [_nb_pds]
        retf                            ; -> POST
.back:  mov     ax, DGROUP
        mov     ds, ax
        mov     sp, [nb_ssp]
        pop     es
        pop     ds
        popa
        retf

; SwitchStackTo (KERNEL.108), Pascal (seg, ptr, top): die laufende Funktion
; arbeitet ab hier auf dem Stapel seg:ptr. Kopiert werden ihr Rahmen (von
; SP bis BP + 6: Lokale, gesichertes BP, Ruecksprung); ihre Argumente nicht
; (wie Windows). In seg wie INSTANCEDATA: +2 alter Stapel (Zeiger auf das
; dort abgelegte BP), +0Ah top, +0Ch/+0Eh ptr.
global _SwitchStackTo
_SwitchStackTo:
        push    si
        push    di
        push    ds
        mov     bx, sp                  ; [bx]=ds [2]=di [4]=si [6]=IP [8]=CS
        mov     es, [ss:bx+14]          ; [10]=top [12]=ptr [14]=seg
        lea     si, [bx+16]             ; SP der Funktion vor dem Aufruf
        mov     [ss:si-2], bp           ; BP auf den alten Stapel
        lea     ax, [si-2]
        mov     [es:2], ax
        mov     [es:4], ss
        mov     ax, [ss:bx+10]
        mov     [es:0x0A], ax
        mov     di, [ss:bx+12]
        mov     [es:0x0C], di
        mov     [es:0x0E], di
        mov     cx, bp                  ; Laenge = BP + 6 - SP
        add     cx, 6
        sub     cx, si
        jb      .nf
        cmp     cx, 0x1000
        jbe     .cp
.nf:    xor     cx, cx
.cp:    sub     di, cx                  ; neuer SP
        mov     ax, bp
        sub     ax, si
        add     ax, di
        mov     bp, ax                  ; neuer BP
        mov     dx, di
        mov     ax, [ss:bx]             ; DS, DI, SI, IP, CS unter den neuen SP
        mov     [es:di-10], ax
        mov     ax, [ss:bx+2]
        mov     [es:di-8], ax
        mov     ax, [ss:bx+4]
        mov     [es:di-6], ax
        mov     ax, [ss:bx+6]
        mov     [es:di-4], ax
        mov     ax, [ss:bx+8]
        mov     [es:di-2], ax
        push    ss
        pop     ds
        cld
        rep     movsb
        sub     dx, 10
        mov     ax, es
        mov     ss, ax
        mov     sp, dx
        pop     ds
        pop     di
        pop     si
        retf

; SwitchStackBack (KERNEL.109), Register: zurueck auf den Stapel aus
; SwitchStackTo (Zeiger bei SS:2, dort das alte BP); alle Register ausser
; BP bleiben, BP = das alte.
global _SwitchStackBack
_SwitchStackBack:
        push    bp
        mov     bp, sp                  ; [bp+2]=IP [bp+4]=CS
        push    ds
        push    es
        push    bx
        push    ax
        push    cx
        mov     ax, ss
        mov     ds, ax
        mov     cx, [4]
        jcxz    .none
        les     bx, [2]
        mov     word [2], 0
        mov     word [4], 0
        mov     ax, [es:bx]             ; altes BP
        mov     [es:bx-14], ax
        mov     ax, [bp+4]
        mov     [es:bx], ax             ; CS
        mov     ax, [bp+2]
        mov     [es:bx-2], ax           ; IP
        mov     ax, [bp-2]
        mov     [es:bx-4], ax           ; DS
        mov     ax, [bp-4]
        mov     [es:bx-6], ax           ; ES
        mov     ax, [bp-6]
        mov     [es:bx-8], ax           ; BX
        mov     ax, [bp-8]
        mov     [es:bx-10], ax          ; AX
        mov     ax, [bp-10]
        mov     [es:bx-12], ax          ; CX
        lea     bx, [bx-14]
        mov     ax, es
        mov     ss, ax
        mov     sp, bx
        pop     bp
        pop     cx
        pop     ax
        pop     bx
        pop     es
        pop     ds
        retf
.none:  pop     cx
        pop     ax
        pop     bx
        pop     es
        pop     ds
        pop     bp
        retf

; __fpMath (WIN87EM.1): Register-Schnittstelle der Microsoft-C-Laufzeit,
; BX = Funktion. Es gibt immer einen Koprozessor - nur die Verwaltung:
; 0/1/2 einrichten/zuruecksetzen/abmelden (Steuerwort 1332h, AX = 0),
; 4 Steuerwort setzen (AX & FF3Ch, zurueck in AX), 5 Steuerwort lesen,
; 6 ST runden nach AX & 0C00h, 7 ST als Ganzzahl nach DX:AX nehmen,
; 8 Status (AX & 3Fh), 9 Ausnahmen loeschen, 10 Stapeltiefe 0,
; 11 vorhanden (DX:AX = 1). Vorlage: Wine win87em.c (wine-20020228).
; Catch (KERNEL.55) / Throw (KERNEL.56), Pascal, fern: CATCHBUF = 9 Worte
; wie Windows (nachgelesen in Wine thunk.c): IP, CS, SP, BP, SI, DI, DS, 0,
; SS - SP ist der Stand nach dem Ruecksprung minus 4 Worte (Windows legt
; vorher 4 Worte ab). Programme lesen den Puffer selbst (Access Basic).
; Catch liefert 0, Throw kehrt mit seinem Wert aus dem passenden Catch zurueck.
global _Catch
_Catch:
        push    bp
        mov     bp, sp
        push    es
        push    bx
        les     bx, [bp+6]              ; CATCHBUF
        mov     ax, [bp+2]
        mov     [es:bx], ax             ; IP
        mov     ax, [bp+4]
        mov     [es:bx+2], ax           ; CS
        lea     ax, [bp+2]
        mov     [es:bx+4], ax           ; SP nach RETF 4, minus 8
        mov     ax, [bp]
        mov     [es:bx+6], ax           ; BP des Aufrufers
        mov     [es:bx+8], si
        mov     [es:bx+10], di
        mov     [es:bx+12], ds
        mov     word [es:bx+14], 0
        mov     [es:bx+16], ss
        pop     bx
        pop     es
        pop     bp
        xor     ax, ax
        retf    4

extern _tr_dseg, _cur_task
global _Throw
_Throw:
        ; Spur: Aufrufe, die Throw verlaesst, vom Schattenstapel nehmen -
        ; sonst kehrte der naechste tr_post an eine alte Stelle zurueck
        ; (CorelDRAW 5 mit GUITRACE: Sprung mitten in GetWindowPlacement)
        mov     bx, sp
        les     bx, [ss:bx+6]           ; CATCHBUF
        mov     cx, [es:bx+4]
        add     cx, 8                   ; SP nach dem Ruecksprung aus Catch
        mov     dx, [es:bx+16]          ; SS
        push    ds
        mov     ax, DGROUP
        mov     ds, ax
        mov     ax, [_tr_dseg]
        or      ax, ax
        jz      .nt
        mov     es, ax
        mov     si, [_cur_task]
        inc     si
        shl     si, 1
.lp:    mov     bx, [es:TR_SP+si]
        or      bx, bx
        jz      .nt
        dec     bx
        mov     di, si
        shl     bx, 4
        shl     di, 8
        add     bx, di
        cmp     [es:TR_SHAD+bx+10], dx  ; anderer Stapel: bleibt
        jne     .nt
        cmp     [es:TR_SHAD+bx+8], cx   ; unter dem Catch: verlassen
        jae     .nt
        dec     word [es:TR_SP+si]
        jmp     .lp
.nt:    pop     ds
        mov     bx, sp
        mov     ax, [ss:bx+4]           ; Wert
        les     bx, [ss:bx+6]           ; CATCHBUF
        mov     si, [es:bx+8]
        mov     di, [es:bx+10]
        mov     ds, [es:bx+12]
        mov     bp, [es:bx+6]
        mov     ss, [es:bx+16]
        mov     sp, [es:bx+4]
        add     sp, 8
        push    word [es:bx+2]          ; CS
        push    word [es:bx]            ; IP
        retf

global _FpMath
_FpMath:
        push    bp
        mov     bp, sp
        sub     sp, 6
        cmp     bx, 2
        ja      .f3
        fninit
        mov     word [ss:bp-2], 1330h
        fldcw   [ss:bp-2]
        fclex
        xor     ax, ax
        jmp     .done
.f3:    cmp     bx, 4
        jne     .f5
        and     ax, 0FF3Ch
        mov     [ss:bp-2], ax
        fldcw   [ss:bp-2]
        jmp     .done
.f5:    cmp     bx, 5
        jne     .f6
        fstcw   [ss:bp-2]
        fwait
        mov     ax, [ss:bp-2]
        jmp     .done
.f6:    cmp     bx, 6
        jne     .f7
        fstcw   [ss:bp-2]
        fwait
        mov     dx, [ss:bp-2]
        and     ax, 0C00h
        and     dx, 0F3FFh
        or      dx, ax
        mov     [ss:bp-4], dx
        fldcw   [ss:bp-4]
        frndint
        fldcw   [ss:bp-2]
        mov     ax, [ss:bp-2]
        jmp     .done
.f7:    cmp     bx, 7
        jne     .f8
        fstcw   [ss:bp-2]
        fwait
        mov     dx, [ss:bp-2]
        and     ax, 0C00h
        and     dx, 0F3FFh
        or      dx, ax
        mov     [ss:bp-4], dx
        fldcw   [ss:bp-4]
        fistp   dword [ss:bp-6]         ; belegt -6..-3
        fwait
        fldcw   [ss:bp-2]
        mov     ax, [ss:bp-6]
        mov     dx, [ss:bp-4]
        jmp     .done
.f8:    cmp     bx, 8
        jne     .f9
        fstsw   ax
        and     ax, 3Fh
        jmp     .done
.f9:    cmp     bx, 9
        jne     .f10
        fclex
        xor     ax, ax
        jmp     .done
.f10:   cmp     bx, 10
        jne     .f11
        xor     ax, ax
        jmp     .done
.f11:   cmp     bx, 11
        jne     .done
        xor     dx, dx
        mov     ax, 1
.done:  mov     sp, bp
        pop     bp
        retf

; 32-Bit-Multiplikation und -Division fuer den Compiler (Watcom ruft sie
; im Modell medium fern): DX:AX * CX:BX -> DX:AX; DX:AX / CX:BX ->
; DX:AX Quotient, CX:BX Rest. Eigene Fassung statt der Watcom-Bibliothek.
global __U4M, __I4M, __U4D, __I4D
%ifdef CPU386
; Auf main (6.6, CPU386) mit 386-Befehlen: die 286-Fassung brauchte drei
; MUL bzw. 32 Runden Schieben; im TrueType-Interpreter war das ein
; Grossteil der Rechenzeit (PROFILE, PowerPoint auf dem 386DX/40). Obere
; Haelften von EBX/ECX/ESI/EDI bleiben erhalten (Win16-Code ruft die
; Exporte), EAX/EDX gelten als verbraucht.
cpu 386
__U4M:
__I4M:
        push    ebx
        push    ecx
        shl     ecx, 16
        mov     cx, bx                  ; ecx = b
        shl     edx, 16
        mov     dx, ax
        mov     eax, edx                ; eax = a
        imul    eax, ecx                ; untere 32 Bit, mit/ohne Vorzeichen
        mov     edx, eax
        shr     edx, 16
        pop     ecx
        pop     ebx
        retf

udiv32:                                 ; DX:AX / CX:BX (nah)
        push    esi
        push    edi
        mov     di, cx
        shl     edi, 16
        mov     di, bx                  ; edi = Teiler
        test    edi, edi
        jz      .z
        mov     si, dx
        shl     esi, 16
        mov     si, ax
        mov     eax, esi
        xor     edx, edx
        div     edi                     ; eax Quotient, edx Rest
        mov     bx, dx
        shr     edx, 16
        mov     cx, dx                  ; CX:BX Rest
        mov     edx, eax
        shr     edx, 16                 ; DX:AX Quotient
        pop     edi
        pop     esi
        ret
.z:     mov     bx, ax                  ; wie die 286-Fassung: Quotient
        mov     cx, dx                  ; FFFFFFFFh, Rest = Dividend
        mov     ax, 0FFFFh
        mov     dx, ax
        pop     edi
        pop     esi
        ret

; a * b / c vorzeichenlos mit 64-Bit-Zwischenwert, gerundet (ttint.c
; muldiv): DX:AX = a, CX:BX = b, DI:SI = c (nicht 0) -> DX:AX; Ueberlauf
; ergibt 7FFFFFFFh wie die C-Fassung
global umd386_
umd386_:
        push    ebx
        push    ecx
        push    esi
        push    edi
        shl     edx, 16
        mov     dx, ax
        mov     eax, edx                ; eax = a
        shl     ecx, 16
        mov     cx, bx                  ; ecx = b
        mul     ecx                     ; edx:eax = a * b
        shl     edi, 16
        mov     di, si                  ; edi = c
        mov     ecx, edi
        shr     ecx, 1
        add     eax, ecx                ; + c / 2
        adc     edx, 0
        cmp     edx, edi
        jae     .ov
        div     edi
        jmp     short .r
.ov:    mov     eax, 7FFFFFFFh
.r:     mov     edx, eax
        shr     edx, 16
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        retf
cpu 286
%else
__U4M:
__I4M:
        push    si
        push    di
        mov     si, ax                  ; a_lo
        mov     di, dx                  ; a_hi
        mul     cx                      ; a_lo * b_hi
        xchg    ax, di                  ; di = Teil, ax = a_hi
        mul     bx                      ; a_hi * b_lo
        add     di, ax
        mov     ax, si
        mul     bx                      ; a_lo * b_lo
        add     dx, di
        pop     di
        pop     si
        retf

; vorzeichenlos. Bis 22.12.2026 Schieben und Abziehen in 32 Runden; der
; 286 hat aber DIV 32/16: Teiler bis FFFFh in ein bzw. zwei Schritten,
; groessere (Quotient passt dann in 16 Bit) mit beidseits gekuerztem
; Naeherungswert, der hoechstens um 1 zu gross ist
udiv32:                                 ; DX:AX / CX:BX (nah)
        or      cx, cx
        jnz     .gr
        cmp     dx, bx
        jae     .zwei
        div     bx                      ; Quotient passt in 16 Bit
        mov     bx, dx
        xor     dx, dx
        ret
.zwei:  or      bx, bx
        jz      .null
        push    ax
        mov     ax, dx
        xor     dx, dx
        div     bx
        mov     cx, ax                  ; Quotient oben
        pop     ax
        div     bx
        mov     bx, dx
        mov     dx, cx
        xor     cx, cx
        ret
.null:  mov     bx, ax                  ; Teiler 0 wie bisher: FFFFFFFFh,
        mov     cx, dx                  ; Rest = Dividend
        mov     ax, 0FFFFh
        mov     dx, ax
        ret
.gr:    push    si
        push    di
        push    bp
        push    dx
        push    ax
        mov     si, bx                  ; Teiler DI:SI
        mov     di, cx
.k:     shr     dx, 1                   ; kuerzen, bis er in BX passt
        rcr     ax, 1
        shr     cx, 1
        rcr     bx, 1
        or      cx, cx
        jnz     .k
        div     bx
        mov     bp, ax                  ; Naeherung q oder q + 1
        mul     di
        mov     cx, ax
        mov     bx, dx                  ; ungleich 0: Produkt zu gross
        mov     ax, bp
        mul     si
        add     dx, cx
        adc     bx, 0
        mov     cx, ax                  ; Produkt DX:CX
        or      bx, bx                  ; POP laesst die Flags stehen
        pop     ax
        pop     bx                      ; BX:AX = Dividend
        jnz     .zu
        cmp     dx, bx
        jb      .ok
        ja      .zu
        cmp     cx, ax
        jbe     .ok
.zu:    dec     bp
        sub     cx, si
        sbb     dx, di
.ok:    sub     ax, cx                  ; Rest
        sbb     bx, dx
        mov     cx, bx
        mov     bx, ax
        mov     ax, bp
        xor     dx, dx
        pop     bp
        pop     di
        pop     si
        ret

; a * b / c gerundet mit 64-Bit-Zwischenwert (ttint.c muldiv), alle ohne
; Vorzeichen: DX:AX = a, CX:BX = b, DI:SI = c (nicht 0) -> DX:AX,
; Ueberlauf 7FFFFFFFh. In C (32 Runden) kostete das die Haelfte der Zeit
; beim Rastern einer TrueType-Schrift (286/25, 22.12.2026)
global umd286_
umd286_:
        push    bp
        mov     bp, sp
        push    bx                      ; -2  b unten
        push    cx                      ; -4  b oben
        push    si                      ; -6  c unten
        push    di                      ; -8  c oben
        push    ax                      ; -10 a unten
        push    dx                      ; -12 a oben
        mul     bx
        push    ax                      ; -14 Produkt: CX:DI:SI:[-14]
        mov     si, dx
        xor     di, di
        xor     cx, cx
        mov     ax, [bp-12]
        or      ax, ax
        jz      .a0
        mul     bx
        add     si, ax
        adc     di, dx
.a0:    mov     ax, [bp-4]
        or      ax, ax
        jz      .b0
        mul     word [bp-10]
        add     si, ax
        adc     di, dx
        adc     cx, 0
        mov     ax, [bp-4]
        mul     word [bp-12]
        add     di, ax
        adc     cx, dx
.b0:    mov     dx, [bp-8]              ; + c / 2
        mov     ax, [bp-6]
        shr     dx, 1
        rcr     ax, 1
        add     [bp-14], ax
        adc     si, dx
        adc     di, 0
        adc     cx, 0
        cmp     cx, [bp-8]              ; obere Haelfte >= c: Ueberlauf
        ja      .ov
        jb      .c
        cmp     di, [bp-6]
        jae     .ov
.c:     mov     bx, [bp-6]
        cmp     word [bp-8], 1
        jae     .gr
        mov     dx, di                  ; c bis FFFFh: zwei DIV
        mov     ax, si
        div     bx
        mov     cx, ax
        mov     ax, [bp-14]
        div     bx
        mov     dx, cx
.e:     lea     sp, [bp-8]
        pop     di
        pop     si
        pop     cx
        pop     bx
        pop     bp
        retf
.ov:    mov     ax, 0FFFFh
        mov     dx, 7FFFh
        jmp     .e
.gr:    ja      .bit
        or      bx, bx
        jnz     .bit
        mov     dx, di                  ; c = 10000h (16.16): Worte nehmen
        mov     ax, si
        jmp     .e
.bit:   mov     ax, [bp-14]             ; selten: 32 Runden
        mov     bx, 32
.l:     shl     ax, 1
        rcl     si, 1
        rcl     di, 1
        rcl     cx, 1
        jc      .s
        cmp     cx, [bp-8]
        jb      .n
        ja      .s
        cmp     di, [bp-6]
        jb      .n
.s:     sub     di, [bp-6]
        sbb     cx, [bp-8]
        inc     ax
.n:     dec     bx
        jnz     .l
        mov     dx, si
        jmp     .e
%endif

__U4D:
        call    udiv32
        retf

__I4D:
        push    si
        xor     si, si                  ; Bit 0: Quotient negativ,
        or      dx, dx                  ; Bit 1: Rest negativ
        jns     .a
        neg     dx
        neg     ax
        sbb     dx, 0
        xor     si, 3
.a:     or      cx, cx
        jns     .b
        neg     cx
        neg     bx
        sbb     cx, 0
        xor     si, 1
.b:     call    udiv32
        test    si, 1
        jz      .c
        neg     dx
        neg     ax
        sbb     dx, 0
.c:     test    si, 2
        jz      .d
        neg     cx
        neg     bx
        sbb     cx, 0
.d:     pop     si
        retf

; Aufrufspur (SET GUITRACE=1): jeder Import geht ueber einen Vorschaltcode
; (w16ldr.c tr_thunk), der mit DS = GUI und AX = Kennung hierher ruft;
; die Kennung (Modul << 12 | Nummer) kommt in einen Ring von 128 Worten.
extern _tr_ring, _tr_pos, _tr_dseg, _cur_task, _w16_trace, tr_logall_, tr_logret_
extern lb_resolve_

; Stummel der spaeten Bindung (w16ldr.c lb_entry): DS = GUI, AX = Stelle
; des Stummels; lb_resolve traegt das Ziel in dessen jmp far ein
global _lb_common
segment GCRT_TEXT
_lb_common:
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    es
        push    bp
        call    far lb_resolve_
        pop     bp
        pop     es
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        retf

segment GCRT_TEXT
; Stapel beim Eintritt: [sp] Ruecksprung in den Stummel, +4 ax, +6 ds
; des Stummels, +8/+10 Ruecksprung ins Programm. Ohne Bit 15 in der
; Kennung wird der Ruecksprung ins Programm auf tr_post umgebogen
; (Schattenstapel), das die Rueckgabe DX:AX vermerkt.
; Segment _tr_dseg: Rueckgaben AX bei 0, DX bei 256, gueltig bei 512
; (je 128 Worte), Tiefe je Task bei 768 (Platz s = cur_task + 1, 13
; Worte), Schattenstapel je Task bei 800 + s * 512 (32 x 16 Byte: IP, CS,
; Ringstelle, Kennung, Platz des Ruecksprungs SP/SS fuer Throw). Je Task,
; weil ein Aufruf in einen anderen Task wechseln kann (ShellExecute ->
; neues Programm, GetMessage) - ein gemeinsamer Stapel gab dann den
; Ruecksprung des falschen Tasks zurueck.
TR_RDX  equ 256
TR_ROK  equ 512
TR_SP   equ 768
TR_SHAD equ 800
global _tr_common
_tr_common:
        push    bx
        push    bp
        mov     bp, sp
        push    es
        push    si
        cmp     byte [_w16_trace], 2            ; GUITRACE=2: jeden Aufruf
        jne     .nolog                          ; gleich ins GUI.LOG
        push    ax
        push    cx
        push    dx
        push    di
        call    far tr_logall_
        pop     di
        pop     dx
        pop     cx
        pop     ax
.nolog:
        mov     bx, [_tr_pos]
        and     bx, 127
        shl     bx, 1
        mov     [_tr_ring+bx], ax
        mov     es, [_tr_dseg]
        mov     word [es:TR_ROK+bx], 0
        test    ax, 0x8000
        jnz     .nosh
        mov     si, [_cur_task]
        inc     si
        shl     si, 1                           ; 2s
        mov     bx, [es:TR_SP+si]
        cmp     bx, 32
        jae     .nosh
        inc     word [es:TR_SP+si]
        shl     bx, 4
        shl     si, 8                           ; 512 s
        add     bx, si
        mov     [es:TR_SHAD+bx+6], ax           ; Kennung (F12: offene Aufrufe)
        lea     ax, [bp+12]                     ; Platz des Ruecksprungs
        mov     [es:TR_SHAD+bx+8], ax           ; (Throw baut damit ab)
        mov     [es:TR_SHAD+bx+10], ss
        mov     ax, [bp+12]
        mov     [es:TR_SHAD+bx], ax
        mov     ax, [bp+14]
        mov     [es:TR_SHAD+bx+2], ax
        mov     ax, [_tr_pos]
        mov     [es:TR_SHAD+bx+4], ax
        mov     word [bp+12], tr_post
        mov     [bp+14], cs
.nosh:  inc     word [_tr_pos]
        pop     si
        pop     es
        pop     bp
        pop     bx
        retf

tr_post:                                ; Flags des Aufgerufenen bleiben
        push    ax                      ; (CF von DOS3Call!): Platz fuer
        push    ax                      ; den Ruecksprung ohne SUB
        push    bp
        mov     bp, sp
        pushf
        push    ds
        push    es
        push    bx
        push    cx
        push    si
        mov     bx, DGROUP
        mov     ds, bx
        mov     es, [_tr_dseg]
        mov     si, [_cur_task]
        inc     si
        shl     si, 1
        mov     bx, [es:TR_SP+si]
        dec     bx
        mov     [es:TR_SP+si], bx
        shl     bx, 4
        shl     si, 8
        add     bx, si
        mov     cx, [es:TR_SHAD+bx]
        mov     [bp+2], cx
        mov     cx, [es:TR_SHAD+bx+2]
        mov     [bp+4], cx
        mov     bx, [es:TR_SHAD+bx+4]
        and     bx, 127
        shl     bx, 1
        mov     [es:bx], ax
        mov     [es:TR_RDX+bx], dx
        mov     word [es:TR_ROK+bx], 1
        cmp     byte [_w16_trace], 2            ; GUITRACE=2: Rueckgabe
        jne     .norl                           ; auch ins GUI.LOG
        push    ax
        push    dx
        push    di
        call    far tr_logret_
        pop     di
        pop     dx
        pop     ax
.norl:  pop     si
        pop     cx
        pop     bx
        pop     es
        pop     ds
        popf
        pop     bp
        retf

segment GCRT_TEXT
; void g8_rows(const WORD *tab, const BYTE *g, BYTE FAR *d, WORD n, WORD rest)
; n Zeilen eines Zeichens mit 256 Farben: je Byte der Schrift (DS:AX...)
; acht Punkte aus der Vierertabelle nach ES:DI. BX = Tabelle, SI = Schrift
; (beide in DS), CX = Zeilen, DX = Zeilenlaenge - 8
global g8_rows_
g8_rows_:
        push    bp
        mov     bp, si
        cld
.l:     mov     al, [ds:bp]
        inc     bp
        mov     si, ax
        and     si, 0F0h
        shr     si, 1
        shr     si, 1
        add     si, bx
        movsw
        movsw
        mov     si, ax
        and     si, 0Fh
        shl     si, 1
        shl     si, 1
        add     si, bx
        movsw
        movsw
        add     di, dx
        loop    .l
        pop     bp
        retf

; void bd_col(src, dst, pitch, rows, sh8, mask): eine Bytespalte einer
; 1-Bit-Bitmap im Schreibmodus 3 auf die Karte (Zeilenlaenge 80), je Byte
; zwei Zielbytes; XCHG laedt die Latches und schreibt. DS:SI (DX = DS)
; Quelle, ES:DI Ziel, BX = Quellzeile, AX = Zeilen, CL = 8 - Versatz,
; CH = Maske
global bd_col_
bd_col_:
        push    ds
        mov     ds, dx
        mov     dx, ax
.l:     mov     al, [si]
        add     si, bx
        and     al, ch
        jz      .n
        xor     ah, ah
        shl     ax, cl
        or      ah, ah
        jz      .a
        xchg    [es:di], ah
.a:     or      al, al
        jz      .n
        xchg    [es:di+1], al
.n:     add     di, 80
        dec     dx
        jnz     .l
        pop     ds
        retf

; void g8_bits(src, d, n, cc): 1-Bit-Glyphe durchsichtig auf 256 Farben,
; n Zeilen. Bit fuer Bit, fertig, sobald der Rest leer ist - Zeichen sind
; duenn. _g8b: Bytes je Zeile | Maske des letzten << 8, Sprung am Ende
extern _g8b
global g8_bits_
g8_bits_:
        push    bp
        push    ds
        mov     bx, [_g8b]
        mov     bp, [_g8b+2]
        mov     ds, dx
        cld
.r:     mov     dl, bl
.b:     lodsb
        dec     dl
        jnz     .v
        and     al, bh
.v:     or      al, al
        jz      .x
%assign gi 0
%rep 8
        add     al, al
        jnc     $+6                     ; der Befehl hat 4 Bytes
        mov     [byte es:di+gi], ah
        jz      .x
%assign gi gi+1
%endrep
.x:     add     di, 8
        or      dl, dl
        jz      .z
        jmp     .b
.z:     add     di, bp
        dec     cx
        jz      .e
        jmp     .r
.e:     pop     ds
        pop     bp
        retf

; void blk_rows(d, s, n, dadd): _g8b+2 Zeilen zu AX Byte von DX:SI nach
; ES:DI, danach DI += BX, SI += _g8b. Schattenbild -> Karte (gdi.c blit8):
; der Vorspann je Zeile in C kostete bei schmalen Streifen mehr als das
; Kopieren. Ziel gerade (286) bzw. auf Doppelworte (386) ausgerichtet
global blk_rows_
blk_rows_:
        push    bp
        push    ds
        mov     bp, [_g8b+2]
        mov     cx, [_g8b]
        mov     ds, dx
        mov     dx, cx
        cld
.r:
%ifdef CPU386
        push    ax
        cmp     ax, 16
        jbe     .k
        mov     cx, di
        neg     cx
        and     cx, 3
        sub     ax, cx
        rep     movsb
.k:     mov     cx, ax
        shr     cx, 2
        db      0F3h, 66h, 0A5h         ; REP MOVSD (cpu 286)
        mov     cx, ax
        and     cx, 3
        rep     movsb
        pop     ax
%else
        mov     cx, ax
        test    di, 1
        jz      .g
        movsb
        dec     cx
.g:     shr     cx, 1
        rep     movsw
        adc     cx, cx
        rep     movsb
%endif
        add     di, bx
        add     si, dx
        dec     bp
        jnz     .r
        pop     ds
        pop     bp
        retf

; void rd_rows(d, s, n, dadd): wie blk_rows, aber Karte -> Speicher: die Quelle
; ausgerichtet, damit jeder Buszugriff ein ganzes Doppelwort (Wort) holt
global rd_rows_
rd_rows_:
        push    bp
        push    ds
        mov     bp, [_g8b+2]
        mov     cx, [_g8b]
        mov     ds, dx
        mov     dx, cx
        cld
.r:
%ifdef CPU386
        push    ax
        cmp     ax, 16
        jbe     .k
        mov     cx, si
        neg     cx
        and     cx, 3
        sub     ax, cx
        rep     movsb
.k:     mov     cx, ax
        shr     cx, 2
        db      0F3h, 66h, 0A5h         ; REP MOVSD (cpu 286)
        mov     cx, ax
        and     cx, 3
        rep     movsb
        pop     ax
%else
        mov     cx, ax
        test    si, 1
        jz      .g
        movsb
        dec     cx
.g:     shr     cx, 1
        rep     movsw
        adc     cx, cx
        rep     movsb
%endif
        add     di, bx
        add     si, dx
        dec     bp
        jnz     .r
        pop     ds
        pop     bp
        retf

; Zeichen 8x16 in den Zeilenpuffer (84 Bytes je Zeile), DX:SI Bild, ES:DI
; Ziel, CX Schieben nach links (1-7) als Wort bzw. ohne
global tx_or16_
tx_or16_:
        push    ds
        mov     ds, dx
        cld
%assign gi 0
%rep 16
        lodsb
        xor     ah, ah
        shl     ax, cl
        xchg    al, ah
        or      [word es:di+gi*84], ax
%assign gi gi+1
%endrep
        pop     ds
        retf
global tx_or8_
tx_or8_:
        push    ds
        mov     ds, dx
        cld
%assign gi 0
%rep 16
        lodsb
        or      [es:di+gi*84], al
%assign gi gi+1
%endrep
        pop     ds
        retf
global tx_set8_
tx_set8_:
        push    ds
        mov     ds, dx
        cld
%assign gi 0
%rep 8
        lodsw
        mov     [es:di+gi*168], al
        mov     [es:di+gi*168+84], ah
%assign gi gi+1
%endrep
        pop     ds
        retf

; void fl_vga(p, n, e, maske): schraege Linie im Schreibmodus 3 (gdi.c
; fline). ES:DI Byte, CX Punkte, BX Abweichung, DL Maske, DH sammelt.
; _fl_a: Hauptrichtung y, nach links, Zeilenschritt, ai, ad
extern _fl_a
%macro FL_X 2                           ; Drehbefehl, Uebertrag zum Byte
%%l:    or      dh, dl
        add     bx, si
        jg      %%y
        %1      dl, 1
        jc      %%b
        loop    %%l
        jmp     fl_end
%%b:    xchg    [es:di], dh
        xor     dh, dh
        %2      di, 1
        loop    %%l
        jmp     fl_end
%%y:    xchg    [es:di], dh
        xor     dh, dh
        add     di, ax
        sub     bx, bp
        %1      dl, 1
        %2      di, 0
        loop    %%l
        jmp     fl_end
%endmacro
%macro FL_Y 2
%%l:    mov     dh, dl
        xchg    [es:di], dh
        add     di, ax
        add     bx, si
        jg      %%x
        loop    %%l
        jmp     fl_ret
%%x:    sub     bx, bp
        %1      dl, 1
        %2      di, 0
        loop    %%l
        jmp     fl_ret
%endmacro
global fl_vga_
fl_vga_:
        push    si
        push    bp
        xor     dh, dh
        mov     ax, [_fl_a+4]
        mov     si, [_fl_a+6]
        mov     bp, [_fl_a+8]
        cmp     word [_fl_a], 0
        jne     .y
        cmp     word [_fl_a+2], 0
        jne     .xl
        FL_X    ror, adc
.xl:    FL_X    rol, sbb
.y:     cmp     word [_fl_a+2], 0
        jne     .yl
        FL_Y    ror, adc
.yl:    FL_Y    rol, sbb
fl_end: or      dh, dh
        jz      fl_ret
        xchg    [es:di], dh
fl_ret: pop     bp
        pop     si
        retf

; void shlrow(src, dst, n, 8 - sh): n Bytes um sh (1-7) Bits nach links,
; liest n + 1 Bytes. Wortweise: CL = 8 - sh, CH = 0FFh << sh, DH = Rest
; des letzten Bytes, schon an seinem Platz
global shlrow_
shlrow_:
        push    ds
        mov     ds, dx
        cld
        mov     ch, cl
        neg     ch
        add     ch, 8                   ; sh
        xchg    cl, ch
        mov     dh, [si]
        inc     si
        shl     dh, cl
        mov     ah, 0FFh
        shl     ah, cl
        xchg    cl, ch
        mov     ch, ah
        shr     bx, 1
        pushf
        jz      .r
.l:     lodsw
        xchg    al, ah
        ror     ax, cl
        mov     dl, ah
        and     dl, ch                  ; Rest fuer das naechste Wort
        xor     ah, dl
        or      ah, dh
        mov     dh, dl
        xchg    al, ah
        stosw
        dec     bx
        jnz     .l
.r:     popf
        jnc     .e
        mov     al, [si]
        shr     al, cl
        or      al, dh
        stosb
.e:     pop     ds
        retf

; ---- Bilder ohne Umweg (gdi.c vid_out, docs/MULTIMEDIA.md) -------------
; void vr_map(src, dst, n, px): n Nummern ueber die Tabelle bei ES:0 (px =
; Byte je Eintrag, 1/2/4) in Punktwerte. DS:SI (DX = DS) Quelle, ES:DI
; Ziel, CX = n > 0, AX = px
global vr_map_
vr_map_:
        push    ds
        mov     ds, dx
        cld
        xor     bx, bx
        cmp     al, 2
        ja      .d
        je      .w
.b:     mov     bl, [si]
        inc     si
        mov     al, [es:bx]
        stosb
        dec     cx
        jnz     .b
        pop     ds
        retf
.w:     mov     bl, [si]
        inc     si
        shl     bx, 1
        mov     ax, [es:bx]
        stosw
        xor     bh, bh
        dec     cx
        jnz     .w
        pop     ds
        retf
.d:     mov     bl, [si]
        inc     si
        shl     bx, 2
        mov     ax, [es:bx]
        stosw
        mov     ax, [es:bx+2]
        stosw
        xor     bh, bh
        dec     cx
        jnz     .d
        pop     ds
        retf

; void vr_24(src, dst, n, fmt): n Punkte B-G-R nach 5-6-5 (fmt 2), 5-5-5
; (12h) oder x-R-G-B (4). Register wie vr_map
global vr_24_
vr_24_:
        push    ds
        mov     ds, dx
        cld
        mov     bx, cx
        cmp     al, 4
        je      .d
        mov     cl, 5
        mov     ch, 0FCh
        cmp     al, 2
        je      .w
        mov     cl, 6                   ; 5-5-5
        mov     ch, 0F8h
.w:     lodsw                           ; b, g
        mov     dx, ax
        shr     dl, 3
        lodsb                           ; r
        and     ax, 00F8h
        xchg    al, ah
        cmp     cl, 6
        jne     .h
        shr     ax, 1
.h:     or      al, dl
        and     dh, ch
        xor     dl, dl
        shr     dx, cl
        or      ax, dx
        stosw
        dec     bx
        jnz     .w
        pop     ds
        retf
.d:     movsw
        lodsb
        xor     ah, ah
        stosw
        dec     bx
        jnz     .d
        pop     ds
        retf

; void vr_sc(struct vr_s FAR *p): Zeile strecken oder stauchen (naechster
; Punkt; Schrittweite 16.16). DX:BX -> Quelle, Ziel (je Offset, Segment),
; Punkte n > 0, Schritt ganz/Bruch, Anfangsbruch, Byte je Punkt
global vr_sc_
vr_sc_:
        push    ds
        push    es
        push    bp
        push    si
        push    di
        mov     ds, dx
        cld
        les     di, [bx+4]
        mov     cx, [bx+8]
        mov     bp, [bx+10]
        mov     dx, [bx+12]
        mov     al, [bx+16]
        push    word [bx+14]
        lds     si, [bx]
        pop     bx                      ; Bruch
        cmp     al, 2
        ja      .d
        je      .w
        or      bp, bp                  ; genau doppelt?
        jnz     .b
        cmp     dx, 8000h
        jne     .b
        or      bx, bx
        jnz     .b
        shr     cx, 1
        jz      .br
.b2:    lodsb
        mov     ah, al
        stosw
        dec     cx
        jnz     .b2
.br:    jnc     .e                      ; CF noch von SHR (DEC, LODS und
        movsb                           ; STOS lassen es stehen)
        jmp     .e
.b:     mov     ah, cl
        shr     cx, 2
        jz      .bq
.b4:
%rep 4
        mov     al, [si]
        stosb
        add     bx, dx
        adc     si, bp
%endrep
        dec     cx
        jnz     .b4
.bq:    mov     cl, ah
        and     cx, 3
        jz      .e
.b1:    mov     al, [si]
        stosb
        add     bx, dx
        adc     si, bp
        dec     cx
        jnz     .b1
        jmp     .e
.w:     shl     bp, 1
.w1:    mov     ax, [si]
        stosw
        add     bx, dx
        sbb     ax, ax
        shl     ax, 1
        sub     si, ax
        add     si, bp
        dec     cx
        jnz     .w1
        jmp     .e
.d:     shl     bp, 2
.d1:
%ifdef CPU386
cpu 386
        mov     eax, [si]
        stosd
cpu 286
%else
        mov     ax, [si]
        stosw
        mov     ax, [si+2]
        stosw
%endif
        add     bx, dx
        sbb     ax, ax
        shl     ax, 2
        sub     si, ax
        add     si, bp
        dec     cx
        jnz     .d1
.e:     pop     di
        pop     si
        pop     bp
        pop     es
        pop     ds
        retf

; void vr_pl(seg, src, dst, nb): 8 * nb Farbnummern (0-15) in vier Ebenen,
; je Ebene VR_PB Byte weiter. Alles in einem Segment (DX), ab VR_TAB dort
; die Tabellen: fuer das Punktpaar k (0-3) eines Bytes je 256 Worte fuer
; die Ebenen 0/1 (niedriges/hohes Byte) und 256 fuer 2/3, Nummer = erster
; Punkt * 16 + zweiter. SI Quelle, DI Ziel, CX = nb > 0
VR_PB   equ     84
VR_TAB  equ     2048
global vr_pl_
vr_pl_:
        push    ds
        push    bp
        mov     ds, dx
        cld
.l:
%assign k 0
%rep 4
        lodsw
        shl     al, 4
        or      al, ah
        xor     bh, bh
        mov     bl, al
        add     bx, bx
%if k = 0
        mov     dx, [bx+VR_TAB]
        mov     bp, [bx+VR_TAB+512]
%else
        or      dx, [bx+VR_TAB+k*1024]
        or      bp, [bx+VR_TAB+k*1024+512]
%endif
%assign k k+1
%endrep
        mov     [di], dl
        mov     [di+VR_PB], dh
        mov     ax, bp
        mov     [di+2*VR_PB], al
        mov     [di+3*VR_PB], ah
        inc     di
        dec     cx
        jnz     .l
        pop     bp
        pop     ds
        retf
