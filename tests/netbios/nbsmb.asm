; SPDX-License-Identifier: GPL-2.0-or-later
; NBSMB.COM - NetBIOS-Sitzung gegen einen SMB-Server (Samba): ADD NAME,
; CALL SERVER<20>, SMB1 NEGOTIATE senden, Antwort empfangen, HANG UP.
; Nicht auf den Disketten. nasm -f bin -o NBSMB.COM nbsmb.asm
; Ausgabe: "Befehl AL NCB_RETCODE LSN", nach RECEIVE Laenge und Kopf.
        org 100h
        push cs
        pop es
        mov si, me                      ; ADD NAME NBSMB
        mov di, ncb+26
        call cp16
        mov al, 30h
        call run
        mov si, srv                     ; CALL SAMBAPI<20>
        mov di, ncb+10
        call cp16
        mov al, 10h
        call run
        mov al, [ncb+2]
        mov [lsn], al
        call clr                        ; SEND NEGOTIATE
        mov al, [lsn]
        mov [ncb+2], al
        mov word [ncb+4], neg
        mov [ncb+6], cs
        mov word [ncb+8], negl
        mov al, 14h
        call run
        call clr                        ; RECEIVE
        mov al, [lsn]
        mov [ncb+2], al
        mov word [ncb+4], buf
        mov [ncb+6], cs
        mov word [ncb+8], 512
        mov al, 15h
        call run
        mov ax, [ncb+8]
        call hex4
        mov dl, ' '
        call putc
        mov si, buf                     ; Kopf: FF 'SMB' Befehl Status
        mov cx, 9
.h:     lodsb
        call hex2
        loop .h
        mov dl, ' '
        call putc
        mov ax, [buf+33]                ; Woerter: Dialekt-Index
        call hex4
        call crlf
        call clr                        ; HANG UP
        mov al, [lsn]
        mov [ncb+2], al
        mov al, 12h
        call run
        mov ax, 4C00h
        int 21h

cp16:   mov cx, 16
        rep movsb
        ret
clr:    mov di, ncb
        mov cx, 64
        xor al, al
        rep stosb
        ret
run:    mov [ncb], al
        call hex2
        mov dl, ' '
        call putc
        mov bx, ncb
        int 5Ch
        call hex2
        mov dl, ' '
        call putc
        mov al, [ncb+1]
        call hex2
        mov dl, ' '
        call putc
        mov al, [ncb+2]
        call hex2
        jmp crlf
hex4:   push ax
        mov al, ah
        call hex2
        pop ax
hex2:   push ax
        shr al, 4
        call hex1
        pop ax
hex1:   and al, 15
        add al, '0'
        cmp al, '9'
        jbe .o
        add al, 7
.o:     mov dl, al
putc:   push ax
        mov ah, 2
        int 21h
        pop ax
        ret
crlf:   mov dl, 13
        call putc
        mov dl, 10
        jmp putc

me:     db 'NBSMB           '
srv:    db 'SAMBAPI        ', 20h
neg:    db 0FFh, 'SMB', 72h, 0, 0, 0, 0, 18h, 1, 0, 0, 0
        times 8 db 0
        dw 0, 0, 0FEFFh, 0, 1
        db 0
        dw dlen
dial:   db 2, 'LANMAN1.0', 0, 2, 'NT LM 0.12', 0
dlen    equ $ - dial
negl    equ $ - neg
lsn:    db 0
ncb:    times 64 db 0
buf:    times 512 db 0
