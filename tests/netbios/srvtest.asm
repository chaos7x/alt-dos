; SPDX-License-Identifier: GPL-2.0-or-later
; SRVTEST.COM - prueft 21h 5F4Ch NetServerEnum, 5F3Fh NetRemoteTOD und
; 5F44h NetWkstaGetInfo in der Box (docs/DOSKERN.md). Erwartet LOGONSERVER
; bzw. ein Netzlaufwerk von \\DC1; schreibt C:\NT.BIN: je Aufruf 16 Byte
; (AX BX CX DX FL), ab 256 time_of_day_info, dann die Serverlisten.
cpu 386
org 100h
 mov ax,5F4Ch
 mov bx,0FF00h
 mov cx,512
 mov di,b0
 call go
 mov ax,5F4Ch
 mov bx,1
 mov cx,512
 mov di,b1
 call go
 mov ax,5F4Ch      ; zu klein
 mov bx,0
 mov cx,10
 mov di,b2
 call go
 mov ax,5F4Ch      ; Stufe falsch
 mov bx,2
 mov cx,512
 mov di,b2
 call go
 mov [arg+4],ds
 mov [arg+8],ds
 mov word [arg+6],s1
 call tod
 mov word [arg+6],s2
 call tod
 mov word [arg+6],s1
 mov word [arg],20
 call tod
 mov word [arg],21
 mov word [arg+6],0
 mov word [arg+8],0
 call tod
 mov ax,5F44h
 mov bx,1
 mov cx,512
 mov di,b2
 call go
 mov ah,3Ch
 xor cx,cx
 mov dx,fn
 int 21h
 mov bx,ax
 mov ah,40h
 mov cx,ende-regs
 mov dx,regs
 int 21h
 mov ax,4C00h
 int 21h
tod: mov ax,5F3Fh
 mov cx,91
 mov bx,arg+6
 mov dx,0
 mov si,pd
 mov di,dd_
go: int 21h
 pushf
 mov si,[rp]
 mov [si],ax
 mov [si+2],bx
 mov [si+4],cx
 mov [si+6],dx
 pop word [si+8]
 add word [rp],16
 ret
rp dw regs
arg dw 21,tb,0,0,0
s1 db '\\DC1',0
s2 db '\\NIXDA',0
pd db 'rL',0
dd_ db 'DDBBBBWWBBWB',0
fn db 'C:\NT.BIN',0
 align 16
regs times 256 db 0
tb times 32 db 0
b0 times 128 db 0
b1 times 128 db 0
b2 times 512 db 0
ende:
