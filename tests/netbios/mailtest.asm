; SPDX-License-Identifier: GPL-2.0-or-later
; MAILTEST.COM - Mailslots und NetMessageBufferSend in der DOS-Box (21h
; 5F40h, 5F4Dh-5F52h; docs/NETBIOS-BOX.md "Mailslots und Nachrichten").
; Aufruf: MAILTEST [Empfaenger]  - mit Empfaenger zuletzt eine Kurznachricht.
; Jeder Schritt: Name, dann ok oder das falsche Ergebnis (AX hex).
cpu 386
org 100h
%macro T 2                      ; Text, erwartetes AX; CF muss 0 sein
 pushf
 push ax
 mov dx,%%t
 mov ah,9
 int 21h
 pop ax
 popf
 jc %%f
 cmp ax,%2
 je %%o
%%f: call hex
 inc word [err]
 jmp %%e
%%o: mov dx,ok
 mov ah,9
 int 21h
 jmp %%e
%%t: db %1,"$"
%%e:
%endmacro
%macro E 2                      ; Text, Fehler: CF 1 und AX = Nummer
 cmc
 T %1,%2
%endmacro
 push cs
 pop es
 mov ax,5F4Dh                   ; anlegen
 mov bx,100
 mov cx,1000h
 mov si,name
 mov di,mem
 int 21h
 jc .nix
 mov [h],ax
 xor ax,ax
.nix:
 T "Anlegen",0
 mov ax,5F4Dh                   ; derselbe Name noch einmal
 mov bx,100
 mov cx,1000h
 mov si,name
 mov di,mem
 int 21h
 E "Doppelt",183
 mov ax,5F50h                   ; leer, ohne Warten
 mov bx,[h]
 xor cx,cx
 xor dx,dx
 mov di,buf
 int 21h
 E "Leer lesen",121
 mov ah,0                       ; 1,5 s warten: Uhr mitlaufen lassen
 int 1Ah
 mov [t0],dx
 mov ax,5F50h
 mov bx,[h]
 mov cx,1500
 xor dx,dx
 mov di,buf
 int 21h
 E "Frist 1,5 s",121
 mov ah,0
 int 1Ah
 sub dx,[t0]
 cmp dx,24
 jb .kurz
 cmp dx,60
 ja .kurz
 xor dx,dx
.kurz: mov ax,dx
 clc
 T "  Dauer",0
 mov ax,5F52h                   ; schreiben: eigener Rechner
 mov bx,2
 mov cx,5
 mov dx,3
 mov si,name
 mov di,wr
 mov [wr+4],word hallo
 mov [wr+6],ds
 int 21h
 T "Schreiben",0
 mov ax,5F52h
 mov bx,2
 mov cx,6
 xor dx,dx
 mov si,name
 mov di,wr
 mov [wr+4],word hallo2
 int 21h
 T "Schreiben 2",0
 mov ax,5F4Fh
 mov bx,[h]
 int 21h
 pushf
 cmp bx,1000h
 jne .if
 cmp cx,5
 jne .if
 cmp dx,3
 jne .if
 cmp si,2
 jne .if
 popf
 jmp .i2
.if: popf
 stc
.i2:
 T "Info",100
 mov ax,5F51h
 mov bx,[h]
 mov di,buf
 int 21h
 T "Ansehen",5
 mov ax,5F50h
 mov bx,[h]
 mov cx,0FFFFh
 mov dx,cx
 mov di,buf
 int 21h
 pushf
 cmp cx,6
 jne .rf
 cmp dword [buf],"Hall"
 jne .rf
 popf
 jmp .r2
.rf: popf
 stc
.r2:
 T "Lesen",5
 mov ax,5F4Eh
 mov bx,[h]
 xor di,di
 int 21h
 pushf
 cmp di,mem
 jne .df
 popf
 jmp .d2
.df: popf
 stc
.d2:
 T "Loeschen",0
 mov ax,5F50h
 mov bx,[h]
 xor cx,cx
 xor dx,dx
 mov di,buf
 int 21h
 E "Handle weg",6
 mov ax,5F44h                   ; NetWkstaGetInfo: Mailslots an?
 xor bx,bx
 mov cx,512
 mov di,buf
 int 21h
 mov ax,[buf+50h]
 T "Wksta: Mailslots",1
 mov si,81h                     ; Empfaenger?
.sp: lodsb
 cmp al,' '
 je .sp
 cmp al,13
 je ende
 dec si
 mov [ms],si
 mov [ms+2],ds
.nx: lodsb
 cmp al,13
 jne .nx
 mov byte [si-1],0
 mov ax,5F40h
 mov dx,ms
 mov [ms+4],word gruss
 mov [ms+6],ds
 mov word [ms+8],gruss_n
 int 21h
 T "Kurznachricht",0
ende:
 mov dx,fertig
 mov ah,9
 int 21h
 mov al,[err]
 mov ah,4Ch
 int 21h
hex: push ax
 mov dx,fa
 mov ah,9
 int 21h
 pop bx
 mov cx,4
.l: rol bx,4
 mov dl,bl
 and dl,15
 add dl,'0'
 cmp dl,'9'
 jbe .z
 add dl,7
.z: mov ah,2
 int 21h
 loop .l
 mov dx,crlf
 mov ah,9
 int 21h
 ret
name db "\MAILSLOT\ATTEST\ZWEI",0
hallo db "Hallo"
hallo2 db "Zwei!!"
gruss db "Gruss aus der DOS-Box"
gruss_n equ $-gruss
ok db " ok",13,10,"$"
fa db " FEHLER AX=$"
crlf db 13,10,"$"
fertig db "Ende",13,10,"$"
err dw 0
h dw 0
t0 dw 0
wr dd 0,0
ms times 10 db 0
buf times 600 db 0
mem:
