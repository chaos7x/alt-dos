; SPDX-License-Identifier: GPL-2.0-or-later
; BOXINI.COM - was beim Start der DOS-Box feststeht: Speicher unter 640 KB (INT 12h),
; Laufwerk (INT 21h 19h), Art der Diskette A: (INT 13h 08h), eine Zeile
        cpu     8086
org 100h
int 12h
mov bx,10
xor cx,cx
.a: xor dx,dx
div bx
push dx
inc cx
or ax,ax
jnz .a
.b: pop dx
add dl,'0'
mov ah,2
int 21h
loop .b
mov ah,19h
int 21h
add al,'A'
mov dl,al
mov ah,2
int 21h
mov ah,8
xor dl,dl
int 13h
mov dl,bl
add dl,'0'
mov ah,2
int 21h
ret
