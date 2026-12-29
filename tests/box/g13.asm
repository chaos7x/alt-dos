; SPDX-License-Identifier: GPL-2.0-or-later
; G13.COM: Modus 13h voll 5Ah, wartet auf eine Taste (zu gfxt.c)
cpu 286
org 100h
mov ax,13h
int 10h
push 0a000h
pop es
xor di,di
mov cx,64000
mov al,5ah
rep stosb
xor ax,ax
int 16h
mov ax,3
int 10h
ret
