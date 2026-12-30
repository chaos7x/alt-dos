; SPDX-License-Identifier: GPL-2.0-or-later
; PORTS.COM - Drucker und serielle Anschluesse ueber das BIOS: INT 17h Status, "A" an
; LPT1, Portadressen und Ausstattung aus 0040h, "B" an COM1 (INT 14h)
        cpu     386
org 100h
mov ah,2
mov dx,0
int 17h
call p
mov ax,0041h
mov dx,0
int 17h
call p
mov ax,40h
mov es,ax
mov ax,[es:8]
call p
mov ax,[es:0]
call p
mov ax,[es:10h]
call p
mov ax,0142h
mov dx,0
int 14h
call p
ret
p: push es
mov cx,4
.h: rol ax,4
push ax
and al,15
cmp al,10
sbb al,69h
das
mov dl,al
mov ah,2
int 21h
pop ax
loop .h
mov dl,' '
mov ah,2
int 21h
pop es
ret
