; SPDX-License-Identifier: GPL-2.0-or-later
; FPT - Prueffolge fuer den x87-Emulator (EMU387.SYS, AT-DOS 6.6)
;
; Rechnet eine feste Folge von x87-Befehlen (alle Operandenformen, die
; ueblichen Adressierungsarten mit 16 und 32 Bit, Segmentpraefixe,
; Rundungsarten, maskierte Ausnahmen, Stapelfehler, Umgebung/Zustand)
; und legt Ergebnisse und Statusworte in einen Puffer. Die Ausgabe mit
; echtem Koprozessor und mit dem Emulator muss gleich sein (bis auf die
; letzten Stellen der transzendenten Funktionen, wo QEMU nur mit 53 Bit
; rechnet). docs/OPTIMIERUNG.md D3.
;
;   nasm -f bin -DCOM fpt.asm -o FPTV86.COM  DOS-Box (V86), Ausgabe hex
;   nasm -f obj fpt.asm                      fpt_run_ fuer FPT.EXE (FAPI)

cpu 386                                 ; (5.x: auch fuer FSIN & Co. des 387;
                                        ; ohne CPU386 keine 32-Bit-Adressen)
NOUT    equ     256                     ; Bytes Ergebnis

%ifdef COM
org 100h
        mov     di, buf
        call    fpt_run
        mov     si, buf                 ; hex ausgeben, 16 Byte je Zeile
        xor     bx, bx
.l:     mov     al, [si + bx]
        call    hex2
        inc     bx
        test    bl, 15
        jnz     .s
        mov     dx, crlf
        mov     ah, 9
        int     21h
        jmp     .n
.s:     mov     dl, ' '
        mov     ah, 2
        int     21h
.n:     cmp     bx, NOUT
        jb      .l
        mov     ax, 4C00h
        int     21h
hex2:   push    ax
        shr     al, 4
        call    hex1
        pop     ax
hex1:   and     al, 15
        add     al, '0'
        cmp     al, '9'
        jbe     .p
        add     al, 7
.p:     mov     dl, al
        mov     ah, 2
        int     21h
        ret
crlf:   db      13, 10, '$'
%define DSEG
%define CSEG
%else
segment _TEXT public class=CODE align=1 use16
segment _DATA public class=DATA align=2 use16
group DGROUP _DATA
%define DSEG segment _DATA
%define CSEG segment _TEXT
CSEG
global fpt_run_
fpt_run_:
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        push    es
        mov     di, ax
        call    fpt_run
        pop     es
        pop     bp
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        ret
%endif

; DI = Puffer (NOUT Byte Ergebnis, dahinter 128 Byte Arbeitsbereich)
fpt_run:
        push    ds
        pop     es
        mov     bp, sp
        sub     sp, 32                  ; Arbeitsplatz auf dem Stapel (SS)
        cld
        push    di
        mov     cx, NOUT + 128
        xor     al, al
        rep     stosb
        pop     di
        fninit
        ; 0: m64 * m64 (1,5 * 2,25), FMULP
        fld     qword [c15]
        fmul    qword [c225]
        fstp    qword [di + 0]
        ; 8: 1/pi als m80
        fld1
        fldpi
        fdivp   st1, st0
        fstp    tword [di + 8]
        ; 18: sqrt(i32 2) -> m64
        fild    dword [i2]
        fsqrt
        fstp    qword [di + 18]
        ; 26: sin(pi/6), cos(pi/3) als m80
        fldpi
        fidiv   word [i6]
        fsin
        fstp    tword [di + 26]
        fldpi
        fidiv   word [i3]
        fcos
        fstp    tword [di + 36]
        ; 46: tan(0,7): FPTAN legt 1 und tan ab
        fld     dword [c07]
        fptan
        fstp    dword [di + 46]         ; 1
        fstp    tword [di + 50]
        ; 60: atan2(1, 2), 2^0,5 - 1, log2(10), log2(1+0,25)
        fld1
        fild    word [i2w]
        fpatan
        fstp    tword [di + 60]
        fld     qword [c05]
        f2xm1
        fstp    tword [di + 70]
        fld1
        fild    word [i10]
        fyl2x
        fstp    tword [di + 80]
        fld1
        fld     dword [c025]
        fyl2xp1
        fstp    tword [di + 90]
        ; 100: FSCALE, FXTRACT, FPREM, FPREM1, FRNDINT je Rundungsart
        fild    word [i3]
        fld     qword [c15]
        fscale
        fstp    qword [di + 100]
        fstp    st0
        fld     qword [c225]
        fxtract
        fstp    qword [di + 108]        ; Mantisse
        fistp   word [di + 116]         ; Exponent
        fild    word [i3]
        fld     qword [c10]             ; 10 rem 3
        fprem
        fnstsw  [di + 118]
        fstp    dword [di + 120]
        fld     qword [c10]             ; 10 rem1 3
        fprem1
        fstp    dword [di + 124]
        fstp    st0
        ; 128: FRNDINT/FIST mit vier Rundungsarten von -2,5
        mov     bx, 0
.rc:    mov     ax, [rcw + bx]
        mov     [bp - 2], ax            ; SS:[BP-2]
        fldcw   [bp - 2]
        fld     qword [cm25]
        fld     st0
        frndint
        fistp   word [di + 128 + bx]
        lea     si, [di + 136]
        add     si, bx
        fistp   dword [bx + si]         ; DI + 136 + 2 * BX
        add     bx, 2
        cmp     bx, 8
        jb      .rc
        fldcw   [cw0]
        ; 152: BCD: 64-Bit-Ganzzahl -> FBSTP, FBLD zurueck -> FISTP m64
        fild    qword [i64]
        fbstp   tword [di + 152]
        fbld    tword [di + 152]
        fchs
        fistp   qword [di + 162]
        ; 170: Vergleiche: FCOM/FSTSW AX, FUCOMPP, FTST, FXAM
        fld1
        fldz
        fcom    st1
        fnstsw  ax
        mov     [di + 170], ax
        fucompp
        fnstsw  ax
        mov     [di + 172], ax
        fldpi
        fchs
        ftst
        fnstsw  [di + 174]
        fxam
        fnstsw  [di + 176]
        fstp    st0
        ; 178: maskierte Ausnahmen: 1/0, sqrt(-1), Ueberlauf, Unterlauf
        fnclex
        fld1
        fldz
        fdivp   st1, st0
        fstp    dword [di + 178]
        fnstsw  [di + 182]
        fnclex
        fld1
        fchs
        fsqrt
        fstp    dword [di + 184]
        fnstsw  [di + 188]
        fnclex
        fld     qword [cbig]
        fmul    st0, st0
        fstp    qword [di + 190]
        fnstsw  [di + 198]
        fnclex
        fld     qword [ctiny]
        fmul    st0, st0
        fstp    qword [di + 200]
        fnstsw  [di + 208]
        ; 210: Stapelueberlauf: 9 x FLD1
        fninit
        mov     cx, 9
.ov:    fld1
        loop    .ov
        fnstsw  [di + 210]
        ; 212: Adressierung: [BP+SI+d8] (SS), [BX+DI+d16], ES:, 32 Bit
        fninit
        mov     si, 4
        fld     qword [c15]
        fstp    qword [bp + si - 20]    ; SS:[BP-16]
        fld     qword [bp + si - 20]
        mov     bx, c225 - 1000
        push    di
        mov     di, 1000
        fadd    qword [bx + di]         ; 1,5 + 2,25
        pop     di
        fstp    qword [es:di + 212]
%ifdef CPU386
        movzx   ebx, di
        mov     esi, 5
        fld     qword [c10]
        fstp    qword [ebx + esi * 4 + 220 - 20]    ; [DI+220]
%else                                   ; 286: gleiches Ziel mit 16 Bit
        mov     bx, di
        fld     qword [c10]
        fstp    qword [bx + 220]
%endif
        ; 228: FSTENV (nur CW/SW/TW vergleichbar), FSAVE/FRSTOR
        fldpi
        fld1
        fnstenv [di + NOUT]
        mov     ax, [di + NOUT]
        mov     [di + 228], ax
        mov     ax, [di + NOUT + 2]
        mov     [di + 230], ax
        mov     ax, [di + NOUT + 4]
        mov     [di + 232], ax
        fnsave  [di + NOUT + 14]        ; leert
        fld1                            ; anderes Zeug
        frstor  [di + NOUT + 14]
        faddp   st1, st0
        fstp    tword [di + 234]        ; pi + 1
        fnstsw  [di + 244]
        ; 246: FSTCW, FILD m16/m32 negativ, FISTP m32
        fnstcw  [di + 246]
        fild    word [im7]
        fimul   dword [i2]
        fistp   dword [di + 248]
        ; 252: Kennung
        mov     word [di + 252], 0F87h
        mov     word [di + 254], 0A5A5h
        mov     sp, bp
        ret

DSEG
c15:    dq      1.5
c225:   dq      2.25
c05:    dq      0.5
c10:    dq      10.0
cm25:   dq      -2.5
cbig:   dq      1.0e300
ctiny:  dq      1.0e-300
c07:    dd      0.7
c025:   dd      0.25
i2:     dd      2
i2w:    dw      2
i3:     dw      3
i6:     dw      6
i10:    dw      10
im7:    dw      -7
i64:    dq      123456789012345678
rcw:    dw      037Fh, 077Fh, 0B7Fh, 0F7Fh  ; nah, ab, auf, Null
cw0:    dw      037Fh
%ifdef COM
buf:
%endif
