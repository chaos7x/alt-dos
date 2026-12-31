; SPDX-License-Identifier: GPL-2.0-or-later
; Voller Speicher der DOS-Box, mehrere Boxen nebeneinander: voll.sh
; VOLL n : groessten Block holen, n Runden: Muster schreiben+pruefen, C:\BIG.BIN
; hineinlesen+pruefen, nach C:\Kx.BIN schreiben (x = 2. Argument), zurueck, pruefen
 org 100h
 mov sp,1000h
 mov bx,100h
 mov ah,4ah
 int 21h
 mov al,[82h]
 sub al,'0'
 xor ah,ah
 mov [runden],ax
 mov al,[84h]
 mov [kn+4],al
 mov bx,0ffffh
 mov ah,48h
 int 21h
 mov [par],bx
 mov ah,48h
 int 21h
 jc bad1
 mov [seg0],ax
rund: ; Speicher: Wort = Segment*7 + Offset + Runde
 mov ax,[seg0]
 mov bp,[par]
.f: mov es,ax
 xor di,di
 mov cx,8
 mov dx,ax
 imul dx,dx,7
 add dx,[runden]
.f2: mov [es:di],dx
 inc dx
 add di,2
 loop .f2
 inc ax
 dec bp
 jnz .f
 mov ax,[seg0]
 mov bp,[par]
.v: mov es,ax
 xor di,di
 mov cx,8
 mov dx,ax
 imul dx,dx,7
 add dx,[runden]
.v2: cmp [es:di],dx
 jne near bad2
 inc dx
 add di,2
 loop .v2
 inc ax
 dec bp
 jnz .v
 mov dx,big
 call lies
 jc near bad3
 ; schreiben
 mov dx,kn
 mov ah,3ch
 xor cx,cx
 int 21h
 jc near bad4
 mov bx,ax
 mov bp,[len]
 mov ax,[seg0]
.w: mov cx,bp
 cmp cx,7f0h
 jbe .w1
 mov cx,7f0h
.w1: sub bp,cx
 push cx
 shl cx,4
 mov ds,ax
 xor dx,dx
 push ax
 mov ah,40h
 int 21h
 jc near bad4
 cmp ax,cx
 jne near bad4
 pop ax
 pop cx
 add ax,cx
 push cs
 pop ds
 or bp,bp
 jnz .w
 mov ah,3eh
 int 21h
 mov dx,kn
 call lies
 jc near bad5
 dec word [runden]
 jnz near rund
 mov dx,okm
ende: push cs
 pop ds
 mov ah,9
 int 21h
 mov ax,4c00h
 int 21h
bad1: mov dx,m1
 jmp ende
bad2: mov dx,m2
 jmp ende
bad3: mov dx,m3
 jmp ende
bad4: mov dx,m4
 jmp ende
bad5: mov dx,m5
 jmp ende
lies: mov ax,3d00h
 int 21h
 jc .r
 mov bx,ax
 mov ax,[seg0]
 mov word [len],0
 mov bp,[par]
.l: mov cx,bp
 cmp cx,7f0h
 jbe .l1
 mov cx,7f0h
.l1: jcxz .e
 shl cx,4
 mov ds,ax
 push ax
 xor dx,dx
 mov ah,3fh
 int 21h
 pop dx
 push cs
 pop ds
 jc .r
 shr ax,4
 jz .e
 add [len],ax
 sub bp,ax
 add ax,dx
 jmp .l
.e: mov ah,3eh
 int 21h
 ; pruefen: Wort k des Absatzes p = p*13+k
 mov bp,[len]
 xor bx,bx
 mov ax,[seg0]
.c: mov es,ax
 imul dx,bx,13
 xor di,di
 mov cx,8
.c2: cmp [es:di],dx
 jne .x
 inc dx
 add di,2
 loop .c2
 inc ax
 inc bx
 cmp bx,bp
 jb .c
 cmp bp,20000
 jb .x
 clc
 ret
.x: stc
.r: ret
okm db 'ok',13,10,'$'
m1 db 'kein Block',13,10,'$'
m2 db 'FEHLER Muster',13,10,'$'
m3 db 'FEHLER Lesen',13,10,'$'
m4 db 'FEHLER Schreiben',13,10,'$'
m5 db 'FEHLER Rueck',13,10,'$'
big db 'C:\BIG.BIN',0
kn db 'C:\Kx.BIN',0
runden dw 0
par dw 0
seg0 dw 0
len dw 0
