; SPDX-License-Identifier: GPL-2.0-or-later
; WIN32S.DLL - Uebergaenge zwischen 32-Bit-Programmen und der Oberflaeche
; (docs/WIN32S.md, gui/w32.c). Nur main (386).
;
; Ein Win32-Programm laeuft mit flachen Selektoren in seinem Fenster
; (SEG_W32WIN). Der letzte 64-KB-Platz des Fensters ist der "Umschlag":
; dasselbe Stueck Speicher mit einem festen 16-Bit-Selektor. Darin liegen
; der 16-Bit-Stapel der Task und der Kopf unten; SS zeigt im 16-Bit-Teil
; immer darauf, die Uebergaenge brauchen daher keine Tabelle und keinen
; Kernelaufruf. FAPI (16-Bit-Gate) nur vom 16-Bit-Stapel aus rufen.
;
; Die Klasse W32CODE wird nie verworfen (gx_discard nimmt nur GUI.EXE) -
; ein #NP mit flachem Stapel koennte der Lader nicht bedienen.
cpu 386

; struct w32env (gui/w32.h)
W_SP    equ     10h                     ; 16-Bit-SP fuer den naechsten Aufruf
W_DSEL  equ     12h                     ; flach Daten
W_CSEL  equ     14h                     ; flach Code
W_FSEL  equ     16h                     ; TEB
W_ESP   equ     18h                     ; flacher ESP beim letzten Aufruf
W_GDS   equ     1Ch                     ; DGROUP der GUI
W_ERET  equ     20h                     ; Ruecksprungstelle im Fenster
W_CB    equ     24h                     ; ESP, ab dem der letzte w32_call lief
W_FN    equ     28h                     ; Ziel von w32_entry
W_XL    equ     2Ch                     ; laufende Nachrichten (w32msg.c), je
                                        ; ein Wort xl und xf
TEB_ENV equ     100h                    ; TEB: Umschlag dieses Threads
W_XL0   equ     30h                     ; dasselbe beim Eintritt in w32_entry

segment W32THK_TEXT public class=W32CODE align=1 use16

; w32_call legt W_ESP, W_CB und W_SP auf den 16-Bit-Stapel. Springt eine
; Ausnahme (__except, longjmp) ueber den gerufenen 32-Bit-Teil hinweg, kommt
; dieser Aufruf nie zurueck: sein Eintrag ist daran zu erkennen, dass ESP
; (EDX) wieder bei oder ueber W_CB liegt, und faellt beim naechsten Uebergang
; weg. In w32_ret ist EDX = W_CB der eigene, gueltige Eintrag. Die Kette der
; laufenden Nachrichten gilt dann wieder wie beim Eintritt in den
; w32_entry, aus dem der weggefallene w32_call kam (dort gesichert).
%macro CLEANUP 1                        ; %1 = Sprung bei gueltigem Eintrag
        mov     sp, [ss:W_SP]
%%l:    cmp     edx, [ss:W_CB]
        %1      %%ok
        pop     word [ss:W_SP]
        pop     dword [ss:W_CB]
        pop     dword [ss:W_ESP]
        pop     dword [ss:W_XL0]
        push    dword [ss:W_XL0]
        pop     dword [ss:W_XL]
        mov     sp, [ss:W_SP]
        jmp     %%l
%%ok:
%endmacro

; Stummel im Fenster (32 Bit, include/w32sys.h): mov eax, Anzahl; mov ecx,
; Fernzeiger; call far w32_entry; ret Anzahl * 4. Die Argumente (je 32 Bit) kommen auf den 16-Bit-Stapel, die Funktion ist
; cdecl und gibt DX:AX zurueck. Bit 15 der Anzahl: ECX zeigt auf einen
; Eintrag der Tabelle in w32tab.c, gerufen wird w32_sig(Eintrag, Argumente).
; Bit 14: vorher w32_trace(Argumente) rufen (GUITRACE=2).
; Bit 13: ECX zeigt gleich auf die Win16-Funktion, nur Worte und Doppelworte
; als Argumente (w32_fast in w32tab.c): oben in EAX je Argument zwei Bits
; (0 Wort, 1 Doppelwort, 2 Koordinate, 3 zwei Nullworte), Bits 8/9 das
; Ergebnis (0 DX:AX, 1 Wort, 2 mit Vorzeichen, 3 immer 1). Bit 10: das
; letzte Argument zeigt auf ein POINT, mit Bit 11 auf ein RECT, das die
; Funktion fuellt; es entsteht auf dem 16-Bit-Stapel. Spart den Umweg
; ueber w32_sig, auf dem 386DX/40 rund 20 us je Aufruf.
extern _w32_sig
extern _w32_trace
global _w32_entry
_w32_entry:
        mov     edx, esp
        mov     ss, [fs:TEB_ENV]        ; sperrt fuer den naechsten Befehl
        CLEANUP jb
        push    ebx
        push    esi
        push    edi
        push    ebp
        push    edx
        mov     [ss:W_ESP], edx
        mov     [ss:W_FN], ecx
        mov     ecx, [ss:W_XL]
        mov     [ss:W_XL0], ecx
        mov     bp, ax                  ; Anzahl
        test    ah, 20h
        jnz     .fast
        movzx   ecx, al
        jcxz    .go
        mov     es, [ss:W_DSEL]
        lea     ebx, [edx+12+ecx*4]     ; hinter dem letzten Argument
.arg:   sub     ebx, 4
        push    dword [es:ebx]
        dec     cx
        jnz     .arg
.go:    test    bp, 4000h
        jz      .kurz
        mov     ds, [ss:W_GDS]
        cld
        call    far _w32_trace
.kurz:  or      bp, bp
        jns     .dir
        push    dword [ss:W_FN]
        mov     word [ss:W_FN], _w32_sig
        mov     word [ss:W_FN+2], seg _w32_sig
        and     bp, 0FFh
        inc     bp
.dir:   and     bp, 0FFh
        shl     bp, 2
        mov     ds, [ss:W_GDS]
        cld
        call    far [ss:W_FN]
        add     sp, bp
        shl     edx, 16
        mov     dx, ax
        mov     eax, edx
.ret:   pop     edx
        pop     ebp
        pop     edi
        pop     esi
        pop     ebx
        mov     fs, [ss:W_FSEL]
        mov     cx, [ss:W_DSEL]
        mov     ds, cx
        mov     es, cx
        mov     ss, cx
        mov     esp, edx
        o32 retf

.fast:  movzx   ecx, al
        jcxz    .fgo
        shr     eax, 16
        mov     es, [ss:W_DSEL]
        lea     ebx, [edx+12]
        test    bp, 0400h
        jz      .fa
        dec     cx                      ; Ergebnis: Zeiger und Platz
        push    dword [es:ebx+ecx*4]
        push    dword 0
        push    dword 0
        mov     si, sp
        jcxz    .fp
.fa:    test    al, 3
        jnz     .fl
        push    word [es:ebx]
.fn:    add     ebx, 4
        shr     ax, 2
        dec     cx
        jnz     .fa
        test    bp, 0400h
        jz      .fgo
.fp:    cmp     dword [ss:si+8], 0
        je      .fp0
        push    ss
        push    si
        jmp     .fgo
.fp0:   push    dword 0
.fgo:   mov     ds, [ss:W_GDS]
        cld
        call    far [ss:W_FN]           ; Pascal: raeumt selbst auf
        test    bp, 0400h
        jnz     .fout
.fr:
        test    bp, 0300h
        jz      .f0
        cwde                            ; 2: mit Vorzeichen
        test    bp, 0100h
        jz      .ret
        movzx   eax, ax                 ; 1: Wort
        test    bp, 0200h
        jz      .ret
        mov     eax, 1                  ; 3
        jmp     .ret
.f0:    shl     edx, 16
        mov     dx, ax
        mov     eax, edx
        jmp     .ret
.fout:  mov     si, sp                  ; short -> long ins Fenster
        mov     edi, [ss:si+8]
        or      edi, edi
        jz      .fo2
        mov     es, [ss:W_DSEL]
        mov     cx, 2
        test    bp, 0800h
        jz      .fo1
        mov     cx, 4
.fo1:   movsx   ebx, word [ss:si]
        mov     [es:edi], ebx
        add     si, 2
        add     edi, 4
        dec     cx
        jnz     .fo1
.fo2:   add     sp, 12
        jmp     .fr
.fl:    test    al, 1
        jz      .fc
        test    al, 2
        jnz     .fz
        push    dword [es:ebx]          ; oberes Wort zuerst
        jmp     .fn
.fz:    push    dword 0
        jmp     .fn
.fc:    mov     edi, [es:ebx]           ; wie w32_co (w32msg.c)
        cmp     edi, 32767
        jle     .fc1
        mov     di, 7FFFh
        jmp     .fc3
.fc1:   cmp     edi, 80000000h
        je      .fc2                    ; CW_USEDEFAULT
        cmp     edi, -32767
        jge     .fc3
        mov     di, 8001h
        jmp     .fc3
.fc2:   mov     di, 8000h
.fc3:   push    di
        jmp     .fn

; long w32_call(DWORD proc, WORD n, const DWORD far *arg)  cdecl, fern:
; ruft 32-Bit-Code (stdcall) aus der GUI; laeuft auf dem Umschlag der Task
global _w32_call
_w32_call:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        push    es
        push    dword [ss:W_XL0]
        mov     edi, [ss:W_ESP]
        push    edi
        push    dword [ss:W_CB]
        push    word [ss:W_SP]
        mov     [ss:W_SP], sp
        mov     [ss:W_CB], edi
        mov     es, [ss:W_DSEL]
        mov     cx, [bp+10]
        lds     si, [bp+12]
        mov     ax, cx
        shl     ax, 2
        add     si, ax
        jcxz    .go
.arg:   sub     si, 4
        sub     edi, 4
        mov     eax, [si]
        mov     [es:edi], eax
        dec     cx
        jnz     .arg
.go:    sub     edi, 4
        mov     eax, [ss:W_ERET]
        mov     [es:edi], eax
        mov     eax, [bp+6]             ; proc
        movzx   edx, word [ss:W_CSEL]
        mov     fs, [ss:W_FSEL]
        mov     cx, es
        mov     ds, cx
        cld
        mov     ss, cx
        mov     esp, edi
        push    edx
        push    eax
        o32 retf

; Ruecksprungstelle: jmp far w32_ret
global _w32_ret
_w32_ret:
        mov     edx, esp
        mov     ss, [fs:TEB_ENV]
        CLEANUP jbe
        pop     word [ss:W_SP]
        pop     dword [ss:W_CB]
        pop     dword [ss:W_ESP]
        pop     dword [ss:W_XL0]
        ; ES und DS des Rufers koennen auf ein Segment zeigen, das waehrend
        ; des Rufs verschwand (OLE: letzter Release eines Stellvertreters)
        pop     cx
        verr    cx
        jz      .es
        xor     cx, cx
.es:    mov     es, cx
        pop     cx
        verr    cx
        jz      .ds
        xor     cx, cx
.ds:    mov     ds, cx
        pop     di
        pop     si
        pop     bp
        mov     edx, eax
        shr     edx, 16
        retf

; void w32_go(const void far *regs)  cdecl, kehrt nicht zurueck: alle
; Register laden und weiter. regs: PUSHAD-Bild, GS, FS, ES, DS, ESP (32
; Bit), SS; EIP, CS und EFLAGS (je 32 Bit) liegen schon bei SS:ESP
global _w32_go
_w32_go:
        mov     bp, sp
        movzx   eax, word [bp+4]        ; obere Haelfte 0 fuer [esp] unten
        mov     ss, [bp+6]
        mov     esp, eax
        o32 popa
        pop     gs
        pop     fs
        pop     es
        pop     ds
        o32 lss esp, [esp]
        o32 iret

; Prozeduren des Programms, gerufen ueber ihre Stummel (w32msg.c mkproc:
; push dword proc32; jmp far ...) wie jede Win16-Prozedur: proc32 unter die
; Ruecksprungadresse, dann die Pascal-Funktion mit proc32 als letztem Argument
%macro PROC 2
extern %2
global %1
%1:
        pop     ecx
        pop     edx
        push    ecx
        push    edx
        jmp     far %2
%endmacro
        PROC _w32_wproc, W32_WP         ; Fenster und Dialoge
        PROC _w32_tproc, W32_TP         ; Zeitgeber
        PROC _w32_eproc, W32_EP         ; EnumWindows ...
        PROC _w32_dproc, W32_DP         ; LineDDA
        PROC _w32_fproc, W32_FP         ; EnumFonts
        PROC _w32_aproc, W32_AP         ; SetAbortProc
        PROC _w32_mproc, W32_MP         ; Multimedia
        PROC _w32_hproc, W32_HP         ; Haken
        PROC _w32_uproc, W32_UP         ; Universal Thunk
        PROC _w32_xproc, W32_XP         ; DDEML

; long w32_pcall(void far *fn, const WORD far *w, WORD n)  cdecl: Pascal-
; Funktion fn mit n Worten rufen, w[0] zuerst auf den Stapel
global _w32_pcall
_w32_pcall:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        push    es
        mov     cx, [bp+14]
        jcxz    .go
        push    ds
        lds     si, [bp+10]
        pop     es
.l:     push    word [si]
        add     si, 2
        dec     cx
        jnz     .l
        push    es
        pop     ds
.go:    cld
        call    far [bp+6]
        lea     sp, [bp-8]
        pop     es
        pop     ds
        pop     di
        pop     si
        pop     bp
        retf

; void w32_cpy(WORD sel, DWORD off, void far *p, WORD n, WORD out)  cdecl
; n Byte zwischen sel:off (flach) und p; out = 1: p -> sel:off
global _w32_cpy
_w32_cpy:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        push    es
        push    esi
        push    edi
        movzx   ecx, word [bp+16]
        cld
        cmp     word [bp+18], 0
        jne     .out
        mov     ds, [bp+6]
        mov     esi, [bp+8]
        mov     es, [bp+14]
        movzx   edi, word [bp+12]
        jmp     .go
.out:   mov     es, [bp+6]
        mov     edi, [bp+8]
        mov     ds, [bp+14]
        movzx   esi, word [bp+12]
.go:    mov     eax, ecx
        shr     ecx, 2
        a32 rep movsd
        mov     ecx, eax
        and     ecx, 3
        a32 rep movsb
        pop     edi
        pop     esi
        pop     es
        pop     ds
        pop     di
        pop     si
        pop     bp
        retf

; WORD w32_str(WORD sel, DWORD off, void far *p, WORD max)  cdecl: Text aus
; dem Fenster, immer mit 0 beendet -> Laenge
global _w32_str
_w32_str:
        push    bp
        mov     bp, sp
        push    di
        push    ds
        push    es
        mov     ds, [bp+6]
        mov     edx, [bp+8]
        les     di, [bp+12]
        mov     cx, [bp+16]
        xor     bx, bx
        dec     cx
.l:     jcxz    .e
        mov     al, [edx]
        or      al, al
        jz      .e
        mov     [es:di+bx], al
        inc     edx
        inc     bx
        dec     cx
        jmp     .l
.e:     mov     byte [es:di+bx], 0
        mov     ax, bx
        pop     es
        pop     ds
        pop     di
        pop     bp
        retf
