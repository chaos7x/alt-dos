; SPDX-License-Identifier: GPL-2.0-or-later
; FPUPROB.COM - FPU-Probe wie DOS-Programme der Zeit (AT-DOS 6.6)
;
; Wort vorbelegen, FNINIT, FNSTSW: steht danach im Low-Byte 0, ist ein
; Koprozessor da. Ohne 387 muss die Box "keine FPU" melden und darf nicht
; abbrechen (v86.c esc_len, MSW.EM; vor dem 15.12.2026 brach sie mit #NM
; ab). Test auf einem 386 ohne 387 (86Box fpu_type = none).
cpu 386
org 100h
    mov word [sw], 5A5Ah
    fninit
    fnstsw [sw]
    mov dx, ja
    cmp byte [sw], 0
    je .p
    mov dx, nein
.p: mov ah, 9
    int 21h
    mov ax, 4C00h
    int 21h
sw: dw 0
ja: db 'FPU vorhanden', 13, 10, '$'
nein: db 'keine FPU', 13, 10, '$'
