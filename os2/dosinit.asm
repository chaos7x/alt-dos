; SPDX-License-Identifier: GPL-2.0-or-later
; Start-Routine der DOSCALLS.DLL, je Prozess vor dem Programm (INITINSTANCE):
; Umgebung wie OS/2 1.x anlegen (os2_mkenv in doscalls.c) und ueber SS:SI an
; das Programm geben (AX = Selektor, BX = Offset der Befehlszeile,
; kernel/neload.c ne_stubc). SI = 0: zur Laufzeit geladen.
cpu 286
segment _TEXT class=CODE public align=1 use16
segment _DATA class=DATA public align=2 use16
extern _env_cmd
group DGROUP _DATA
extern os2_mkenv_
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
