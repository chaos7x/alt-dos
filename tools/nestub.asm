; SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
; DOS-Stub fuer NE- und PE-Dateien des Systems (GUI.EXE, WIN16.DLL,
; KERNEL32.DLL, DOSCALLS.DLL ...): tools/stub.asm mit MZ-Kopf, damit wlink
; (option stub=) nicht seinen eigenen Text einsetzt ("This is an OS/2
; executable"). Die FX-Dateien bekommen den Kopf von mkfx.py.

bits 16
org 0

kopf:   db      "MZ"
        dw      (ende - kopf) % 512     ; Byte in der letzten Seite
        dw      (ende - kopf + 511) / 512
        dw      0                       ; keine Relokationen
        dw      4                       ; Kopf 64 Byte
        dw      20h, 0FFFFh             ; 512 Byte Stack
        dw      (ende - code + 15) / 16 ; SS
        dw      200h                    ; SP
        dw      0, 0, 0                 ; Pruefsumme, IP, CS
        dw      40h, 0                  ; Relokationstabelle, Overlay
        times 64 - ($ - kopf) db 0      ; e_lfanew setzt wlink

code:   incbin  "stub.bin"
ende:
