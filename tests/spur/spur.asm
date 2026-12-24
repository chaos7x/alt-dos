; SPDX-License-Identifier: GPL-2.0-or-later
; SPUR.COM - Aufrufe eines DOS-Programms mitschreiben (Netz: 21h 3Dh, 44h,
; ab 5Eh; 2Fh; 2Ah ohne 82h; 5Ch). Startet das Programm in prog/tail und
; schreibt danach C:\SPUR.BIN: je Aufruf 64 Byte (Nummer, Register vorher,
; nachher, 32 Byte ab DS:DX bzw. ES:BX), lesbar mit spur.py. Bauen:
;   nasm -f bin -o SPUR.COM tests/spur/spur.asm
cpu 386
org 100h
 jmp start
%macro HOOK 2
h%1: 
%if %2==0x21
 cmp ah,3Dh
 je .y
 cmp ah,44h
 je .y
 cmp ah,5Eh
 jb .n
 cmp ah,62h
 je .n
 cmp ah,65h
 je .n
 jmp .y
.n: jmp far [cs:o%1]
.y:
%endif
%if %2==0x2A
 cmp ah,82h
 jne .y2
 jmp far [cs:o%1]
.y2:
%endif
 push ax
 pusha
 push ds
 push es
 mov bp,sp
 mov ax,cs
 mov ds,ax
 mov ax,[bufseg]
 mov si,[rec]
 cmp si,60000
 jae .full
 add word [rec],64
.full: mov [bp+20],si
 mov fs,ax
 mov word [fs:si],%2
 mov ax,[bp+18]
 mov [fs:si+2],ax    ; ax
 mov ax,[bp+12]
 mov [fs:si+4],ax    ; bx
 mov ax,[bp+16]
 mov [fs:si+6],ax    ; cx
 mov ax,[bp+14]
 mov [fs:si+8],ax    ; dx
 mov ax,[bp+0]
 mov [fs:si+10],ax   ; es
 mov ax,[bp+4]
 mov [fs:si+12],ax   ; di
 mov ax,[bp+2]
 mov [fs:si+14],ax   ; ds
 mov ds,ax
 mov bx,[bp+14]
%if %2==0x5C
 mov ds,[bp+0]
 mov bx,[bp+12]
%endif
 mov ax,[bp+6]
 mov [fs:si+26],ax
 mov ax,[bp+8]
 mov [fs:si+28],ax
 mov cx,32
 lea di,[si+32]
.c: mov al,[bx]
 mov [fs:di],al
 inc bx
 inc di
 loop .c
%if %2==0x21
%endif
 pop es
 pop ds
 popa
 pushf
 call far [cs:o%1]
 pushf
 pusha
 push ds
 mov bp,sp
 push es
 mov si,[bp+20]
 mov fs,[cs:bufseg]
 mov ax,[bp+16]
 mov [fs:si+16],ax
 mov ax,[bp+10]
 mov [fs:si+18],ax
 mov ax,[bp+14]
 mov [fs:si+20],ax
 mov ax,[bp+12]
 mov [fs:si+22],ax
 mov ax,[bp+18]
 mov [fs:si+24],ax
 mov [bp+26],al
%if %2==0x21
 cmp word [fs:si+2],0x5F44
 jne .z
 mov es,[fs:si+10]
 mov di,[fs:si+12]
.z:
%endif
%if %2==0x2F
%endif
 pop es
 pop ds
 popa
 popf
 lea sp,[esp+2]
 iret
o%1: dd 0
%endmacro
HOOK 21,0x21
HOOK 2F,0x2F
HOOK 2A,0x2A
HOOK 5C,0x5C
%macro SET 1
 mov ax,0x35%1
 int 21h
 mov [o%1],bx
 mov [o%1+2],es
 mov ax,0x25%1
 mov dx,h%1
 int 21h
%endmacro
%macro UNSET 1
 lds dx,[cs:o%1]
 mov ax,0x25%1
 int 21h
%endmacro
start:
 mov sp,stk
 mov bx,(stk-$$+100h+15)/16
 mov ah,4Ah
 int 21h
 mov ah,48h
 mov bx,1000h
 int 21h
 mov [bufseg],ax
 mov [pb+4],cs
 SET 2F
 SET 2A
 SET 5C
 SET 21
 push cs
 pop es
 push cs
 pop ds
 mov bx,pb
 mov dx,prog
 mov ax,4B00h
 int 21h
 mov ax,cs
 mov ss,ax
 mov sp,stk
 UNSET 21
 UNSET 2F
 UNSET 2A
 UNSET 5C
 push cs
 pop ds
 mov ah,3Ch
 xor cx,cx
 mov dx,fn
 int 21h
 mov bx,ax
 mov cx,[rec]
 mov ds,[bufseg]
 xor dx,dx
 mov ah,40h
 int 21h
 mov ah,3Eh
 int 21h
 mov ax,4C00h
 int 21h
prog db 'C:\MSD.EXE',0
fn db 'C:\SPUR.BIN',0
tail db 12,' /P C:\X.TXT',13
pb dw 0,tail,0,5Ch,0,6Ch,0
rec dw 0
bufseg dw 0
devn db 0
dgn db 'C:\DG0.BIN',0
lsrv db '\\DC1',0
 align 16
 times 512 db 0
stk:
