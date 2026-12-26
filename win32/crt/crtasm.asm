; SPDX-License-Identifier: GPL-2.0-or-later
; CRTDLL.DLL (Win32s, docs/WIN32S.md): Gleitkomma (Ergebnis in ST0),
; setjmp/longjmp, Rahmen der Ausnahmebehandlung. "; CRT Name": Export
cpu 386
segment _TEXT public class=CODE align=16 use32

%define A1 qword [esp+4]
%define A2 qword [esp+12]
group FLAT
extern _crt_err                         ; crtstd.c
EDOM    equ     33
ERANGE  equ     34

%macro ERRNO 1                          ; errno des Threads, laesst alles stehen
        pushad
        pushfd
        push    dword %1
        call    _crt_err
        add     esp, 4
        popfd
        popad
%endmacro
%macro EIN 2                            ; Name, Kern: ein Argument
global _%1
_%1:    fld     A1
        jmp     %2
%endmacro
%macro ZWEI 2
global _%1
_%1:    fld     A1
        fld     A2
        jmp     %2
%endmacro
%macro CI 2                             ; Argumente schon in ST0 (ST1)
global __CI%1
__CI%1: jmp     %2
%endmacro

; CRT sin
; CRT cos
; CRT tan
; CRT asin
; CRT acos
; CRT atan
; CRT atan2
; CRT exp
; CRT log
; CRT log10
; CRT pow
; CRT sqrt
; CRT fmod
; CRT sinh
; CRT cosh
; CRT tanh
; CRT fabs
; CRT floor
; CRT ceil
; CRT ldexp
; CRT frexp
; CRT modf
; CRT _hypot
; CRT _cabs
; CRT _CIsin
; CRT _CIcos
; CRT _CItan
; CRT _CIasin
; CRT _CIacos
; CRT _CIatan
; CRT _CIatan2
; CRT _CIexp
; CRT _CIlog
; CRT _CIlog10
; CRT _CIpow
; CRT _CIsqrt
; CRT _CIfmod
; CRT _CIsinh
; CRT _CIcosh
; CRT _CItanh
; CRT _ftol
; CRT _copysign
; CRT _chgsign
; CRT _scalb
; CRT _logb
; CRT _isnan
; CRT _finite
; CRT _control87
; CRT _controlfp
; CRT _clearfp
; CRT _statusfp
; CRT _fpreset
; CRT difftime
; CRT atof
; CRT strtod
; CRT div
; CRT ldiv
; CRT _setjmp
; CRT longjmp
; CRT _global_unwind2
; CRT _local_unwind2
; CRT _abnormal_termination
; CRT _except_handler2
        EIN     sin, k_sin
        EIN     cos, k_cos
        EIN     tan, k_tan
        EIN     asin, k_asin
        EIN     acos, k_acos
        EIN     atan, k_atan
        ZWEI    atan2, k_atan2
        EIN     exp, k_exp
        EIN     log, k_log
        EIN     log10, k_log10
        ZWEI    pow, k_pow
        EIN     sqrt, k_sqrt
        ZWEI    fmod, k_fmod
        EIN     sinh, k_sinh
        EIN     cosh, k_cosh
        EIN     tanh, k_tanh
        CI      sin, k_sin
        CI      cos, k_cos
        CI      tan, k_tan
        CI      asin, k_asin
        CI      acos, k_acos
        CI      atan, k_atan
        CI      atan2, k_atan2
        CI      exp, k_exp
        CI      log, k_log
        CI      log10, k_log10
        CI      pow, k_pow
        CI      sqrt, k_sqrt
        CI      fmod, k_fmod
        CI      sinh, k_sinh
        CI      cosh, k_cosh
        CI      tanh, k_tanh

; Winkel ueber 2^63 nimmt der 387 nicht: vorher durch 2 pi teilen
%macro TRIG 1
%%n:    %1
        fnstsw  ax
        test    ah, 4
        jz      %%ok
        fldpi
        fadd    st0
        fxch
%%r:    fprem1
        fnstsw  ax
        test    ah, 4
        jnz     %%r
        fstp    st1
        jmp     %%n
%%ok:
%endmacro
k_sin:  TRIG    fsin
        ret
k_cos:  TRIG    fcos
        ret
k_tan:  TRIG    fptan
        fstp    st0                     ; die 1 von FPTAN
        ret
k_atan: fld1
        fpatan
        ret
k_atan2:fpatan                          ; ST1 / ST0
        ret
; asin x = atan2(x, sqrt((1-x)(1+x)))
unit:   fld1
        fsub    st0, st1
        fld1
        fadd    st0, st2
        fmulp   st1, st0
        ftst                            ; |x| > 1: Definitionsbereich
        fnstsw  ax
        sahf
        jae     .ok
        ERRNO   EDOM
.ok:    fsqrt
        ret
k_asin: call    unit
        fpatan
        ret
k_acos: call    unit
        fxch
        fpatan
        ret
k_sqrt: ftst
        fnstsw  ax
        sahf
        jae     .ok
        ERRNO   EDOM
.ok:    fsqrt
        ret
logchk: ftst
        fnstsw  ax
        sahf
        ja      .ok
        ERRNO   ERANGE
        je      .ok
        ERRNO   EDOM
.ok:    ret
k_log:  call    logchk
        fldln2
        fxch
        fyl2x
        ret
k_log10:call    logchk
        fldlg2
        fxch
        fyl2x
        ret
; 2^ST0. Unendlich bleibt: 2^+oo = +oo, 2^-oo = 0
two_x:  fxam
        fnstsw  ax
        mov     cl, ah
        and     ah, 45h
        cmp     ah, 5
        je      .inf
        fld     st0
        frndint
        fsub    st1, st0
        fxch
        f2xm1
        fld1
        faddp   st1, st0
        fscale
        fstp    st1
        ret
.inf:   test    cl, 2
        jz      .r
        fstp    st0
        fldz
.r:     ret
; Ergebnis als double: Ueber- oder Unterlauf meldet ERANGE
range:  sub     esp, 8
        fst     qword [esp]
        mov     eax, [esp+4]
        and     eax, 7FF00000h
        cmp     eax, 7FF00000h
        jne     .ok
        ERRNO   ERANGE
.ok:    fstp    st0
        fld     qword [esp]
        add     esp, 8
        ret
; e^x: x / ln 2 in zwei Teilen, damit der Bruchteil genau bleibt
k_exp:  fxam
        fnstsw  ax
        mov     cl, ah
        and     ah, 45h
        cmp     ah, 5
        je      two_x.inf
        sub     esp, 8                  ; ueber 8192: Ergebnis steht fest
        fst     qword [esp]
        mov     eax, [esp+4]
        add     esp, 8
        mov     ecx, eax
        and     eax, 7FFFFFFFh
        cmp     eax, 40C00000h
        jb      .geht
        cmp     eax, 7FF00000h
        jae     .geht                   ; NaN
        fstp    st0
        push    ecx
        fild    dword [esp]             ; +-gross
        pop     ecx
        call    two_x
        jmp     range
.geht:  fldl2e
        fmul    st0, st1
        frndint                         ; n
        fld     st0
        fmul    qword [ln2hi]
        fsubp   st2, st0                ; x - n * ln2hi
        fld     st0
        fmul    qword [ln2lo]
        fsubp   st2, st0
        fxch
        fldl2e
        fmulp   st1, st0
        f2xm1
        fld1
        faddp   st1, st0
        fscale
        fstp    st1
        jmp     range
align 8
ln2hi:  dd      0FEE00000h, 3FE62E42h
ln2lo:  dd      035793C76h, 3DEA39EFh
half:   dd      0, 3FE00000h
; (e^x -+ e^-x) / 2
k_sinh: sub     esp, 8                  ; klein: e^x - 1 wahrt die Stellen
        fst     qword [esp]
        mov     eax, [esp+4]
        add     esp, 8
        and     eax, 7FFFFFFFh
        cmp     eax, 3FD00000h          ; |x| < 1/4
        jb      .klein
        call    k_exp
        fld1
        fdiv    st0, st1
        fsubp   st1, st0
        fmul    qword [half]
        jmp     range
.klein: fldl2e                          ; y = e^x - 1, (y + y/(y+1)) / 2
        fmulp   st1, st0
        f2xm1
        fld     st0
        fld1
        faddp   st1, st0
        fdivr   st0, st1
        faddp   st1, st0
        fmul    qword [half]
        ret
k_cosh: call    k_exp
        fld1
        fdiv    st0, st1
        faddp   st1, st0
        fmul    qword [half]
        jmp     range
k_tanh: sub     esp, 8
        fst     qword [esp]
        mov     eax, [esp+4]
        add     esp, 8
        mov     ecx, eax
        and     eax, 7FFFFFFFh
        cmp     eax, 40360000h          ; |x| >= 22: +-1
        jae     .eins
        cmp     eax, 3FC00000h          ; |x| < 1/8: y / (y + 2)
        jb      .klein
        fadd    st0
        call    k_exp
        fld1
        fld     st1
        fadd    st0, st1                ; e, 1, e + 1
        fxch    st2
        fsubrp  st1, st0                ; e - 1
        fdivrp  st1, st0
        ret
.klein: fldl2e
        fmulp   st1, st0
        fadd    st0
        f2xm1
        fld     st0
        fld1
        fadd    st0
        faddp   st1, st0
        fdivp   st1, st0
        ret
.eins:  cmp     eax, 7FF00000h
        ja      .nan
        fstp    st0
        fld1
        test    ecx, ecx
        jns     .nan
        fchs
.nan:   ret
k_fmod: fxch
.l:     fprem
        fnstsw  ax
        test    ah, 4
        jnz     .l
        fstp    st1
        ret

; ST1 ^ ST0
k_pow:  sub     esp, 16
        fst     qword [esp+8]           ; y
        fxch
        fst     qword [esp]             ; x
        mov     eax, [esp+12]
        and     eax, 7FFFFFFFh
        or      eax, [esp+8]
        jz      .eins                   ; x^0 = 1
        mov     eax, [esp+4]
        mov     ecx, eax
        and     eax, 7FFFFFFFh
        mov     edx, eax
        or      edx, [esp]
        jz      .null
        test    ecx, ecx
        js      .neg
.pos:   ; ST0 = x > 0, ST1 = y: 2^(y log2 x)
        fyl2x
        call    two_x
        add     esp, 16
        jmp     range
.eins:  fstp    st0
        fstp    st0
        fld1
        add     esp, 16
        ret
.null:  mov     eax, [esp+12]
        test    eax, eax
        js      .nn
        call    odd                     ; 0^y: 0, bei ungeradem y mit
        cmp     eax, 2                  ; dem Vorzeichen von x
        je      .vz
        fabs
.vz:    fstp    st1
        add     esp, 16
        ret
.nn:    ERRNO   ERANGE
        call    odd
        cmp     eax, 2
        je      .n1
        fabs
.n1:    fld1
        fdivrp  st1, st0
        fstp    st1
        add     esp, 16
        ret
.neg:   call    odd
        test    eax, eax
        jz      .dom
        fchs
        push    eax
        fyl2x
        call    two_x
        pop     eax
        cmp     eax, 2
        jne     .p
        fchs
.p:     add     esp, 16
        jmp     range
.dom:   ERRNO   EDOM
        fstp    st0
        fstp    st0
        fldz
        fdiv    st0, st0
        add     esp, 16
        ret
; y bei [esp+12] (nach dem Aufruf): 0 keine ganze Zahl, 1 gerade, 2 ungerade
odd:    fld     qword [esp+12]
        fld     st0
        frndint
        fcomp   st1
        fnstsw  ax
        sahf
        jne     .no
        fmul    qword [half]
        fld     st0
        frndint
        fcompp
        fnstsw  ax
        sahf
        mov     eax, 1
        je      .r
        inc     eax
.r:     ret
.no:    fstp    st0
        xor     eax, eax
        ret

global _fabs, _floor, _ceil, _ldexp, _frexp, _modf, __hypot, __cabs, __ftol
global __copysign, __chgsign, __scalb, __logb, __isnan, __finite
_fabs:  fld     A1
        fabs
        ret
_floor: mov     eax, 0400h
        jmp     rnd
_ceil:  mov     eax, 0800h
rnd:    fld     A1
rnd2:   push    ecx
        fnstcw  [esp]
        mov     ecx, [esp]
        and     ecx, 0F3FFh
        or      ecx, eax
        push    ecx
        fldcw   [esp]
        frndint
        fldcw   [esp+4]
        pop     ecx
        pop     ecx
        ret
__scalb:
_ldexp: fild    dword [esp+12]
        fld     A1
        fscale
        fstp    st1
        jmp     range
_frexp: mov     edx, [esp+12]
        fld     A1
        ftst
        fnstsw  ax
        sahf
        jz      .null
        fxtract                         ; ST1 Exponent, ST0 1..2
        fmul    qword [half]
        fxch
        fistp   dword [edx]
        inc     dword [edx]
        ret
.null:  mov     dword [edx], 0
        ret
_modf:  mov     edx, [esp+12]
        fld     A1
        fld     st0
        mov     eax, 0C00h
        call    rnd2
        fst     qword [edx]
        fsubp   st1, st0
        test    byte [esp+11], 80h      ; Vorzeichen auch bei 0
        jz      .r
        fabs
        fchs
.r:     ret
__cabs:
__hypot:fld     A1
        fmul    st0
        fld     A2
        fmul    st0
        faddp   st1, st0
        fsqrt
        jmp     range
; ST0 -> EDX:EAX, abgeschnitten
__ftol: sub     esp, 12
        fnstcw  [esp+8]
        mov     ax, [esp+8]
        or      ah, 0Ch
        mov     [esp+10], ax
        fldcw   [esp+10]
        fistp   qword [esp]
        fldcw   [esp+8]
        pop     eax
        pop     edx
        add     esp, 4
        ret
__copysign:
        mov     eax, [esp+8]
        and     eax, 7FFFFFFFh
        mov     ecx, [esp+16]
        and     ecx, 80000000h
        or      eax, ecx
        mov     [esp+8], eax
        fld     A1
        ret
__chgsign:
        fld     A1
        fchs
        ret
__logb: fld     A1
        fxtract
        fstp    st0
        ret
__isnan:mov     eax, [esp+8]
        and     eax, 7FFFFFFFh
        cmp     dword [esp+4], 1        ; unten etwas gesetzt: +1
        sbb     eax, -1
        cmp     eax, 7FF00001h
        sbb     eax, eax
        inc     eax
        ret
__finite:
        mov     eax, [esp+8]
        and     eax, 7FF00000h
        cmp     eax, 7FF00000h
        sbb     eax, eax
        neg     eax
        ret

%macro BIT 3                            ; Register, Bit, dafuer in AL
        test    %1, %2
        jz      %%n
        or      al, %3
%%n:
%endmacro
; Steuerwort des 387 <-> Bits von _control87: Masken in umgekehrter Folge,
; dazu DENORMAL (80000h); Genauigkeit und Rundung verschoben
cw2:    ; AX -> EAX
        mov     ecx, eax
        xor     eax, eax
        BIT     cl, 1, 10h                 ; ungueltig
        BIT     cl, 4, 8                   ; Division durch 0
        BIT     cl, 8, 4
        BIT     cl, 10h, 2
        BIT     cl, 20h, 1
        test    cl, 2
        jz      .p
        or      eax, 80000h
.p:     mov     edx, ecx
        and     edx, 0C00h              ; Rundung: gleiche Folge, 8/9
        shr     edx, 2
        or      eax, edx
        and     ecx, 300h               ; 3 = 64 Bit -> 0, 2 = 53 -> 1
        cmp     ecx, 300h
        je      .r
        cmp     ecx, 200h
        je      .p53
        or      eax, 20000h
        ret
.p53:   or      eax, 10000h
.r:     ret
w2c:    ; EDX -> AX
        mov     eax, 1000h
        BIT     dl, 10h, 1
        BIT     dl, 8, 4
        BIT     dl, 4, 8
        BIT     dl, 2, 10h
        BIT     dl, 1, 20h
        test    edx, 80000h
        jz      .p
        or      al, 2
.p:     mov     ecx, edx
        and     ecx, 300h
        shl     ecx, 2
        or      eax, ecx
        and     edx, 30000h
        jnz     .n
        or      ah, 3
        ret
.n:     cmp     edx, 10000h
        jne     .r
        or      ah, 2
.r:     ret
global __control87, __controlfp, __clearfp, __statusfp, __fpreset
__controlfp:                            ; laesst DENORMAL in Ruhe
        and     dword [esp+8], 0FFF7FFFFh
__control87:
        push    eax
        fnstcw  [esp]
        pop     eax
        call    cw2
        mov     ecx, [esp+8]
        mov     edx, [esp+4]
        and     edx, ecx
        not     ecx
        and     eax, ecx
        or      eax, edx
        push    eax
        mov     edx, eax
        call    w2c
        push    eax
        fldcw   [esp]
        pop     eax
        pop     eax
        ret
sw2:    ; Status -> Bits wie oben
        fnstsw  ax
        and     eax, 3Fh
        call    cw2
        and     eax, 8001Fh
        ret
__statusfp:
        jmp     sw2
__clearfp:
        call    sw2
        fnclex
        ret
__fpreset:
        fninit
        push    027Fh                   ; 53 Bit wie die Bibliothek
        fldcw   [esp]
        pop     eax
        ret

global _difftime
_difftime:
        fild    dword [esp+4]
        fisub   dword [esp+8]
        ret
; double strtod(const char *, char **), atof: Zahl lesen in C (crtstd.c)
extern _crt_strtod
global _strtod, _atof
_atof:  push    0
        push    dword [esp+8]
        call    _strtod
        add     esp, 8
        ret
_strtod:sub     esp, 8
        mov     eax, esp
        push    eax
        push    dword [esp+20]
        push    dword [esp+20]
        call    _crt_strtod
        add     esp, 12
        fld     qword [esp]
        add     esp, 8
        ret

; void scale10to(lo, hi, e, double *d): (hi:lo) * 10^e, gerechnet mit 64 Bit
global _scale10to
_scale10to:
        sub     esp, 8
        fnstcw  [esp+4]
        mov     word [esp], 037Fh
        fldcw   [esp]
        fild    qword [esp+12]
        test    byte [esp+19], 80h
        jz      .p
        fadd    dword [zw64]
.p:     mov     ecx, [esp+20]
        mov     edx, ecx
        test    ecx, ecx
        jns     .q
        neg     ecx
.q:     fld1                            ; 10^|e|
        fld     dword [zehn]
.l:     test    ecx, ecx
        jz      .f
        shr     ecx, 1
        jnc     .s
        fmul    st1, st0
.s:     fmul    st0
        jmp     .l
.f:     fstp    st0
        test    edx, edx
        js      .d
        fmulp   st1, st0
        jmp     .e
.d:     fdivp   st1, st0
.e:     mov     eax, [esp+24]
        fstp    qword [eax]
        fnclex
        fldcw   [esp+4]
        add     esp, 8
        ret
align 4
zehn:   dd      10.0
zw64:   dd      5F800000h               ; 2^64

; div_t div(int, int), ldiv: Ergebnis in EDX:EAX
global _div, _ldiv
_div:
_ldiv:  mov     eax, [esp+4]
        cdq
        idiv    dword [esp+8]
        ret

; ---- setjmp, Ausnahmen ------------------------------------------------------
; jmp_buf: EBP, EBX, EDI, ESI, ESP, EIP, Rahmen (FS:0), Stufe
global __setjmp
__setjmp:
        mov     edx, [esp+4]
        mov     [edx], ebp
        mov     [edx+4], ebx
        mov     [edx+8], edi
        mov     [edx+12], esi
        mov     [edx+16], esp
        mov     eax, [esp]
        mov     [edx+20], eax
        mov     eax, [fs:0]
        mov     [edx+24], eax
        cmp     eax, -1
        jne     .r
        mov     dword [edx+28], -1
        xor     eax, eax
        ret
.r:     mov     eax, [eax+12]
        mov     [edx+28], eax
        xor     eax, eax
        ret
global _longjmp
_longjmp:
        mov     ebx, [esp+4]
        mov     ebp, [ebx]
        mov     esi, [ebx+24]
        cmp     esi, [fs:0]
        je      .g
        push    esi
        call    __global_unwind2
        add     esp, 4
.g:     cmp     esi, -1                 ; nur Rahmen dieser Bibliothek
        je      .h                      ; haben eine Stufe
        push    dword [ebx+28]
        push    esi
        call    __local_unwind2
        add     esp, 8
.h:     mov     eax, [esp+8]
        cmp     eax, 1
        adc     eax, 0
        mov     edx, ebx
        mov     ebp, [edx]
        mov     ebx, [edx+4]
        mov     edi, [edx+8]
        mov     esi, [edx+12]
        mov     ecx, [edx+20]
        mov     esp, [edx+16]
        add     esp, 4
        jmp     ecx

extern _RtlUnwind@16
; void _global_unwind2(void *rahmen)
global __global_unwind2
__global_unwind2:
        push    ebp
        mov     ebp, esp
        push    ebx
        push    esi
        push    edi
        push    0
        push    0
        push    .r
        push    dword [ebp+8]
        call    _RtlUnwind@16
.r:     pop     edi
        pop     esi
        pop     ebx
        pop     ebp
        ret

; Rahmen: +0 naechster, +4 Handler, +8 Tabelle, +12 Stufe, +16 EBP der
; Funktion. Tabelle je Stufe: aeussere Stufe, Filter (0 = __finally), Block
; void _local_unwind2(rahmen, stufe): __finally bis zu dieser Stufe
global __local_unwind2
__local_unwind2:
        push    ebx
        push    esi
        push    edi
        mov     eax, [esp+16]
        push    eax                     ; eigener Rahmen: Ausnahme darin
        push    -2
        push    lu_handler
        push    dword [fs:0]
        mov     [fs:0], esp
.l:     mov     eax, [esp+32]
        mov     ebx, [eax+8]
        mov     esi, [eax+12]
        cmp     esi, -1
        je      .e
        cmp     esi, [esp+36]
        je      .e
        lea     esi, [esi+esi*2]
        mov     ecx, [ebx+esi*4]
        mov     [eax+12], ecx
        cmp     dword [ebx+esi*4+4], 0
        jne     .l
        push    ebp
        lea     ebp, [eax+16]
        call    [ebx+esi*4+8]
        pop     ebp
        jmp     .l
.e:     pop     dword [fs:0]
        add     esp, 12
        pop     edi
        pop     esi
        pop     ebx
        ret
; Ausnahme waehrend eines __finally: der Rahmen der Funktion kommt danach
; selbst an die Reihe, seine Stufe steht schon weiter aussen
lu_handler:
        mov     eax, 1
        ret
; laeuft gerade ein __finally wegen einer Ausnahme?
global __abnormal_termination
__abnormal_termination:
        xor     eax, eax
        mov     ecx, [fs:0]
        cmp     dword [ecx+4], lu_handler
        jne     .r
        mov     edx, [ecx+12]
        lea     ecx, [ebp-16]
        cmp     edx, ecx
        jne     .r
        inc     eax
.r:     ret

; int _except_handler2(rec, rahmen, ctx, disp)
global __except_handler2
__except_handler2:
        push    ebp
        mov     ebp, esp
        sub     esp, 8
        push    ebx
        push    esi
        push    edi
        cld
        mov     ebx, [ebp+12]
        mov     eax, [ebp+8]
        test    dword [eax+4], 6
        jnz     .uw
        mov     [ebp-8], eax
        mov     eax, [ebp+16]
        mov     [ebp-4], eax
        lea     eax, [ebp-8]
        mov     [ebx-4], eax            ; GetExceptionInformation
        mov     esi, [ebx+12]
        mov     edi, [ebx+8]
.l:     cmp     esi, -1
        je      .such
        lea     ecx, [esi+esi*2]
        cmp     dword [edi+ecx*4+4], 0
        je      .next
        push    esi
        push    ebp
        push    ebx
        push    edi
        lea     ebp, [ebx+16]
        call    [edi+ecx*4+4]           ; Filter
        pop     edi
        pop     ebx
        pop     ebp
        pop     esi
        test    eax, eax
        jz      .next
        js      .weiter
        push    ebx
        call    __global_unwind2
        add     esp, 4
        push    esi
        push    ebx
        call    __local_unwind2
        add     esp, 8
        lea     ecx, [esi+esi*2]
        mov     eax, [edi+ecx*4]
        mov     [ebx+12], eax
        lea     ebp, [ebx+16]
        jmp     [edi+ecx*4+8]           ; __except, setzt ESP selbst
.next:  mov     edi, [ebx+8]
        lea     ecx, [esi+esi*2]
        mov     esi, [edi+ecx*4]
        jmp     .l
.weiter:xor     eax, eax
        jmp     .r
.uw:    push    -1
        push    ebx
        call    __local_unwind2
        add     esp, 8
.such:  mov     eax, 1
.r:     pop     edi
        pop     esi
        pop     ebx
        mov     esp, ebp
        pop     ebp
        ret
