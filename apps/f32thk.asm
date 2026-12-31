; SPDX-License-Identifier: GPL-2.0-or-later
; f32thk.asm - Uebergaenge von FAPI32S.EXE (apps/task_fapi32s.c,
; docs/FAPI32S.md): vom 32-Bit-Programm in den Wirt und zurueck.
;
; Das Programm ruft die native API mit INT C0h. Den Vektor gibt es in der 6.x
; nicht, die CPU meldet #GP, und der Kernel springt mit allen Registern hierher
; (SEG_XCPTHND, struct fapi_xcpt_info auf dem Stapel xinfo). Ebenso kommen
; Seitenfehler (Stapel waechst) und unbekannte Befehle (BSWAP auf dem 386).
cpu 386
group DGROUP _DATA _BSS
segment _DATA public class=DATA use16 align=2
global _f_dsel, _f_csel, _f_xreg
_f_dsel:  dw    0                       ; flach Daten, flach Code
_f_csel:  dw    0
_f_xreg:  dw    x_entry, 0, xtop, 0     ; struct fapi_xcpt_reg
fix:      dw    0                       ; Ausnahme im Wirt: hier weiter
fixsp:    dw    0
hsp:      dw    0                       ; Stapel des Wirts
segment _BSS public class=BSS use16 align=4
global _f_rg, _f_xi
          resb  64                      ; .host legt hier etwas ab
_f_xi:
xinfo:    resb  68
xtop:
_f_rg:    resb  68                      ; Register des Programms

XVEC    equ     0                       ; struct fapi_xcpt_info
XCS     equ     6
XDS     equ     14
XES     equ     16
XEIP    equ     24
XESP    equ     28
XEFL    equ     32
XEDI    equ     36
XESI    equ     40
XEBP    equ     44
XEBX    equ     48
XEDX    equ     52
XECX    equ     56
XEAX    equ     60
XFS     equ     64
XGS     equ     66

segment _TEXT public class=CODE use16 align=1
extern f32_main_

; void f_arm(void): Handler (wieder) anmelden, er gilt immer nur einmal
global f_arm_
f_arm_: push    bx
        push    cx
        push    dx
        mov     ax, cs
        mov     [_f_xreg+2], ax
        mov     ax, ss
        mov     [_f_xreg+6], ax
        mov     ax, 66h                 ; FAPI_SEGCTL
        mov     bx, 12                  ; SEG_XCPTHND
        mov     cx, 1
        mov     dx, _f_xreg
        call    far [2]
        pop     dx
        pop     cx
        pop     bx
        ret

x_entry:
        mov     ax, ss                  ; Stapel liegt in DGROUP
        mov     ds, ax
        mov     es, ax
        cld
        mov     ax, cs
        cmp     [xinfo+XCS], ax
        je      .host
        mov     si, xinfo
        mov     di, _f_rg
        mov     cx, 17
        rep     movsd
        mov     sp, [hsp]
        call    f_arm_
        call    f32_main_
        jmp     f_go

.host:  cmp     word [fix], 0           ; der Wirt selbst: nur beim Kopieren
        je      .tot                    ; mit einem Zeiger des Programms
        call    f_arm_
        mov     ax, [fix]
        mov     sp, [fixsp]
        jmp     ax
.tot:   mov     bx, 254                 ; Fehler im Wirt
        mov     ax, 3
        call    far [2]

; void f_run(void): Programm mit den Registern aus _f_rg starten
global f_run_
f_run_: mov     [hsp], sp
        call    f_arm_
f_go:   mov     ebx, [_f_rg+XESP]
        sub     ebx, 16
        mov     word [fix], .weg
        mov     [fixsp], sp
        mov     es, [_f_dsel]
        movzx   eax, word [_f_rg+XDS]
        mov     [es:ebx], eax
        mov     eax, [_f_rg+XEIP]
        mov     [es:ebx+4], eax
        movzx   eax, word [_f_rg+XCS]
        mov     [es:ebx+8], eax
        mov     eax, [_f_rg+XEFL]
        mov     [es:ebx+12], eax
        mov     word [fix], 0
        mov     [_f_rg+XESP], ebx
        mov     edi, [_f_rg+XEDI]
        mov     esi, [_f_rg+XESI]
        mov     ebp, [_f_rg+XEBP]
        mov     edx, [_f_rg+XEDX]
        mov     ecx, [_f_rg+XECX]
        mov     fs, [_f_rg+XFS]
        mov     gs, [_f_rg+XGS]
        mov     es, [_f_rg+XES]
        mov     ebx, [_f_rg+XEBX]
        mov     eax, [_f_rg+XEAX]
        mov     ss, [_f_dsel]
        mov     esp, [_f_rg+XESP]
        o32 pop ds
        o32 iret
.weg:   mov     word [fix], 0           ; Stapelzeiger zeigt ins Leere
        mov     word [_f_rg+XVEC], 12
        call    f32_main_
        jmp     f_go

; unsigned f_in(void *d, unsigned long s, unsigned n)   Programm -> Wirt
; unsigned f_out(unsigned long d, void *s, unsigned n)  Wirt -> Programm
; 1 = Zeiger zeigt ins Leere. DI bzw. SI nah, DX:AX flach, CX = Laenge;
; BX = Selektor der nahen Seite, 0 = DGROUP
global f_in_, f_out_
f_in_:  pushad
        push    ds
        push    es
        shl     edx, 16
        mov     dx, ax
        mov     esi, edx
        movzx   edi, di
        test    bx, bx
        jnz     .s
        mov     bx, ds
.s:     mov     es, bx
        mov     [fixsp], sp
        mov     word [fix], f_bad
        call    f_end
        mov     ds, [_f_dsel]
        jmp     f_kop
f_out_: pushad
        push    ds
        push    es
        shl     edx, 16
        mov     dx, ax
        mov     edi, edx                ; (EDX fuer f_end)
        movzx   esi, si
        test    bx, bx
        jnz     .s
        mov     bx, ds
.s:     mov     [fixsp], sp
        mov     word [fix], f_bad
        call    f_end
        mov     es, [_f_dsel]
        mov     ds, bx
f_kop:  movzx   ecx, cx
        mov     edx, ecx
        shr     ecx, 2
        a32 rep movsd
        mov     ecx, edx
        and     ecx, 3
        a32 rep movsb
        pop     es
        pop     ds
        mov     word [fix], 0
        popad
        xor     ax, ax
        ret
f_bad:  mov     word [fix], 0           ; DS = DGROUP, SP wie oben
        pop     es
        pop     ds
        popad
        mov     ax, 1
        ret

; EDX + CX hinter dem Fenster? (Die Grenze prueft auch das Segment, QEMU
; aber nicht.)
f_end:  movzx   ecx, cx
        add     edx, ecx
        jc      .x
        dec     edx
        cmp     edx, 512 * 65536        ; SLOTS
        jae     .x
        ret
.x:     pop     dx
        jmp     f_bad
