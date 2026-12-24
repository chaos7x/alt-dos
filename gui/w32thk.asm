; SPDX-License-Identifier: GPL-2.0-or-later
; GUI.EXE - Uebergaenge zwischen 32-Bit-Programmen und der GUI (Win32s,
; Probe W0, gui/w32.c). Nur main (386).
;
; Ein Win32-Programm laeuft mit flachen Selektoren in seinem Fenster
; (SEG_W32WIN). Der letzte 64-KB-Platz des Fensters ist der "Umschlag":
; dasselbe Stueck Speicher mit einem festen 16-Bit-Selektor. Darin liegen
; der 16-Bit-Stapel der Task und der Kopf unten; SS zeigt im 16-Bit-Teil
; immer darauf, die Uebergaenge brauchen daher keine Tabelle und keinen
; Kernelaufruf. FAPI (16-Bit-Gate) nur vom 16-Bit-Stapel aus rufen.
;
; Alles hier liegt in GCRT_TEXT: das Segment wird nie verworfen - ein #NP
; mit flachem Stapel koennte der Lader nicht bedienen.
cpu 386

W_SP    equ     10h                     ; 16-Bit-SP fuer den naechsten Aufruf
W_DSEL  equ     12h                     ; flach Daten
W_CSEL  equ     14h                     ; flach Code
W_FSEL  equ     16h                     ; TEB
W_ESP   equ     18h                     ; flacher ESP beim letzten Aufruf
W_GDS   equ     1Ch                     ; DGROUP der GUI
W_ERET  equ     20h                     ; Ruecksprungstelle im Fenster
W_TAB   equ     100h                    ; Fernzeiger der API-Funktionen

segment GCRT_TEXT public class=CODE align=1 use16

; Stummel im Fenster (32 Bit): mov eax, Umschlag << 16 | Anzahl << 10 | Nr;
; call far w32_entry; ret Anzahl * 4. Die Argumente (je 32 Bit) kommen auf
; den 16-Bit-Stapel, die Funktion ist cdecl und gibt DX:AX zurueck.
global _w32_entry
_w32_entry:
        mov     edx, esp
        mov     ecx, eax
        shr     ecx, 16
        mov     ds, cx
        mov     ss, cx                  ; sperrt fuer den naechsten Befehl
        mov     sp, [W_SP]
        push    ebx
        push    esi
        push    edi
        push    ebp
        push    edx
        mov     [W_ESP], edx
        mov     bp, ax
        shr     bp, 10                  ; Anzahl
        mov     cx, bp
        jcxz    .go
        mov     es, [W_DSEL]
        movzx   ecx, cx
        lea     ebx, [edx+12+ecx*4]     ; hinter dem letzten Argument
.arg:   sub     ebx, 4
        push    dword [es:ebx]
        dec     cx
        jnz     .arg
.go:    shl     bp, 2
        and     ax, 3FFh
        mov     si, ax
        shl     si, 2
        mov     ds, [W_GDS]
        cld
        call    far [ss:si+W_TAB]
        add     sp, bp
        shl     edx, 16
        mov     dx, ax
        mov     eax, edx
        pop     edx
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
        push    dword [ss:W_ESP]
        push    word [ss:W_SP]
        mov     [ss:W_SP], sp
        mov     es, [ss:W_DSEL]
        mov     edi, [ss:W_ESP]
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

; Ruecksprungstelle: mov ecx, Umschlag; jmp far w32_ret
global _w32_ret
_w32_ret:
        mov     ss, cx
        mov     sp, [ss:W_SP]
        pop     word [ss:W_SP]
        pop     dword [ss:W_ESP]
        pop     es
        pop     ds
        pop     di
        pop     si
        pop     bp
        mov     edx, eax
        shr     edx, 16
        retf

; Fensterprozedur einer Win32-Klasse, gerufen ueber den Stummel der Klasse
; (push dword proc32; jmp far w32_wproc) wie jede Win16-Prozedur: proc32
; unter die Ruecksprungadresse, dann W32_WP(h, m, wp, lp, proc32) (Pascal)
extern W32_WP
global _w32_wproc
_w32_wproc:
        pop     ecx
        pop     edx
        push    ecx
        push    edx
        jmp     far W32_WP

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
