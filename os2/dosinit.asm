; SPDX-License-Identifier: GPL-2.0-or-later
; Start-Routine der DOSCALLS.DLL, je Prozess vor dem Programm (INITINSTANCE):
; Umgebung wie OS/2 1.x anlegen (os2_mkenv in doscalls.c) und ueber SS:SI an
; das Programm geben (AX = Selektor, BX = Offset der Befehlszeile,
; kernel/neload.c ne_stubc). SI = 0: zur Laufzeit geladen.
cpu 286
segment _TEXT class=CODE public align=1 use16
segment _DATA class=DATA public align=2 use16
extern _env_cmd
xv_sp   dw 0                            ; Stapel des Programms (xv_entry)
xv_ss   dw 0
group DGROUP _DATA
extern os2_mkenv_
FAPI_SEGCTL equ 0x66
SEG_XCPTHND equ 12          ; include/fapi_abi.h
segment _TEXT
..start:
        push    si
        call    os2_mkenv_
        pop     si
        test    si, si
        jz      .ok
        mov     [ss:si], ax
        mov     bx, [_env_cmd]
        mov     [ss:si+2], bx
.ok:    mov     ax, 1                   ; ohne Platz startet es ohne
        retf

; DosSetVec (dosmisc.c): der Kernel springt bei einer Ausnahme hierher, SS =
; DGROUP dieser DLL, SS:SP -> struct fapi_xcpt_info, alle anderen Register
; wie im Programm. Handler suchen, neu anmelden, dann auf dem Stapel des
; Programms weiter: FLAGS, CS, IP wie nach einem Interrupt und RETF zum
; Handler; ohne Handler IRET auf denselben Befehl (nicht mehr angemeldet ->
; der Kernel beendet das Programm).
extern _xv_fn
extern _xv_reg
global xv_entry
XI_VEC  equ 20                          ; info hinter PUSHA, DS, ES
XI_IP   equ XI_VEC + 4
XI_CS   equ XI_VEC + 6
XI_FL   equ XI_VEC + 8
XI_SP   equ XI_VEC + 10
XI_SS   equ XI_VEC + 12
xv_entry:
        pusha
        push    ds
        push    es
        mov     bp, sp
        push    ss
        pop     ds
        mov     si, [bp+XI_VEC]
        xor     ax, ax
        xor     dx, dx
        cmp     si, 13                  ; INTO im Ring 3: #GP mit Vektor 4
        jne     .v                      ; (22h = IDT-Eintrag 4)
        cmp     word [bp+XI_VEC+2], 22h
        jne     .v
        mov     cx, [_xv_fn+4*4]
        or      cx, [_xv_fn+4*4+2]
        jz      .none
        inc     word [bp+XI_IP]         ; Falle: IP hinter dem Befehl
        mov     si, 4
.v:     cmp     si, 16
        ja      .none
        shl     si, 2
        mov     ax, [_xv_fn+si]
        mov     dx, [_xv_fn+si+2]
.none:  les     di, [bp+XI_SP]          ; Stapel des Programms
        mov     cx, [bp+XI_FL]
        mov     [es:di-2], cx
        mov     cx, [bp+XI_CS]
        mov     [es:di-4], cx
        mov     cx, [bp+XI_IP]
        mov     [es:di-6], cx
        mov     bx, [bp+8]              ; BP des Programms (PUSHA)
        mov     cx, ax
        or      cx, dx
        jz      .iret
        mov     [es:di-8], dx
        mov     [es:di-10], ax
        mov     [es:di-12], bx
        lea     ax, [di-12]
        mov     [xv_sp], ax
        mov     [xv_ss], es
        mov     ax, FAPI_SEGCTL
        mov     bx, SEG_XCPTHND
        mov     cx, 1
        mov     dx, _xv_reg
        call    0x23:0
        pop     es
        pop     ds
        popa
        mov     bp, [ss:xv_sp]
        mov     ss, [ss:xv_ss]
        mov     sp, bp
        pop     bp
        retf
.iret:  mov     [es:di-8], bx
        lea     ax, [di-8]
        mov     [xv_sp], ax
        mov     [xv_ss], es
        pop     es
        pop     ds
        popa
        mov     bp, [ss:xv_sp]
        mov     ss, [ss:xv_ss]
        mov     sp, bp
        pop     bp
        iret

; DosFreeSeg(sel): zeigen DS oder ES des Rufers auf das Segment, kommen sie
; wie bei OS/2 mit 0 zurueck (die Laufzeit von BASIC PDS 7.1 gibt das
; Segment frei, auf das DS zeigt; POP DS waere danach ein #GP)
FAPI_FREESEG equ 7                      ; include/fapi_abi.h
global DOSFREESEG ; API
DOSFREESEG:
        push    bp
        mov     bp, sp
        push    bx
        push    cx
        push    dx
        push    ds
        push    es
        mov     bx, [bp+6]              ; Selektor
        xor     cx, cx
        xor     dx, dx
        mov     ax, FAPI_FREESEG
        call    0x23:0
        test    ax, ax
        jz      .ok
        mov     ax, 5                   ; ERROR_ACCESS_DENIED
.ok:    pop     bx
        call    .set
        mov     es, bx
        pop     bx
        call    .set
        mov     ds, bx
        pop     dx
        pop     cx
        pop     bx
        pop     bp
        retf    2
.set:   verr    bx                      ; noch gueltig?
        jz      .set1
        xor     bx, bx
.set1:  ret

; DosCreateThread(fn, ptid, stack): Register des Aufrufers in der
; Reihenfolge von NREG (dosproc.c) auf den Stapel, als viertes Argument
; weiter an thr_create.
extern THR_CREATE
global DOSCREATETHREAD ; API
DOSCREATETHREAD:
        push    ds
        push    es
        push    bx
        push    cx
        push    dx
        push    bp
        push    si
        push    di
        mov     bp, sp                  ; [bp] Register, [bp+16] Ruecksprung
        push    word [bp+30]            ; fn
        push    word [bp+28]
        push    word [bp+26]            ; ptid
        push    word [bp+24]
        push    word [bp+22]            ; stack
        push    word [bp+20]
        push    ss                      ; regs
        push    bp
        call    far THR_CREATE
        pop     di
        pop     si
        pop     bp
        pop     dx
        pop     cx
        pop     bx
        pop     es
        pop     ds
        retf    12

; Beginn des neuen Threads: Register abholen, RETF zur Funktion; danach
; liegt der Ruecksprung nach thr_end auf dem Stapel
global _thr_go
_thr_go:
        pop     di
        pop     si
        pop     bp
        pop     dx
        pop     cx
        pop     bx
        pop     es
        pop     ds
        retf
