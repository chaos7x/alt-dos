; SPDX-License-Identifier: GPL-2.0-or-later
; NBTEST.COM - Pruefprogramm fuer NetBIOS (INT 5Ch) in der DOS-Box
; (docs/NETBIOS-BOX.md). Nicht auf den Disketten. nasm -f bin -o NBTEST.COM
; Ausgabe je Befehl: "Befehl Rueckgabe(AL) NCB_RETCODE NCB_CPLT NCB_NUM [Text]"
        org 100h
        mov ax, 355Ch                   ; Vektor zeigen
        int 21h
        mov ax, es
        call hex4
        mov dl, ':'
        call putc
        mov ax, bx
        call hex4
        call crlf
        push cs
        pop es

        mov al, 7Fh                     ; Erkennung -> 03
        call run
        mov al, 32h                     ; RESET
        call run
        mov si, nm1
        mov al, 30h                     ; ADD NAME
        call runn
        mov si, nm1
        mov al, 30h                     ; doppelt -> 0D
        call runn
        mov si, nm2
        mov al, 36h                     ; ADD GROUP NAME
        call runn
        mov byte [ncb+10], '*'          ; ADAPTER STATUS lokal
        mov word [ncb+4], abuf
        mov [ncb+6], cs
        mov word [ncb+8], 400
        mov al, 33h
        call run2
        mov al, [abuf+58]               ; Zahl der Namen
        call hex2
        call crlf
        mov word [ncb+8], 20            ; zu kurz -> 06
        mov al, 33h
        call run2
        call crlf
        mov si, nm1                     ; SESSION STATUS
        mov word [ncb+8], 400
        mov al, 34h
        call runn
        mov si, nm1                     ; CALL -> 14
        mov al, 10h
        call runn
        mov si, nm1
        mov al, 31h                     ; DELETE NAME -> 00
        call runn
        mov si, nm1
        mov al, 31h                     ; noch einmal -> 15
        call runn
        mov al, 0B2h                    ; RESET ohne Warten
        call run
        mov al, 33h                     ; LANA 1 -> 23
        call clear
        mov byte [ncb+48], 1
        call run2
        call crlf
        mov ax, 4C00h
        int 21h

; Befehl AL mit Name aus SI (16 Byte) in NCB_NAME und NCB_CALL
runn:   push ax
        mov di, ncb+26
        mov cx, 16
        rep movsb
        sub si, 16
        mov di, ncb+10
        mov cx, 16
        rep movsb
        pop ax
        call run2
        jmp crlf
run:    call clear
        call run2
        jmp crlf
clear:  push ax
        mov di, ncb
        mov cx, 64
        xor al, al
        rep stosb
        pop ax
        ret
run2:   mov [ncb], al
        mov byte [ncb+1], 0EEh
        mov byte [ncb+49], 0EEh
        push ax
        call hex2
        mov dl, ' '
        call putc
        pop ax
        mov bx, ncb
        mov al, 0EEh
        int 5Ch
        call hex2
        mov dl, ' '
        call putc
        mov al, [ncb+1]
        call hex2
        mov dl, ' '
        call putc
        mov al, [ncb+49]
        call hex2
        mov dl, ' '
        call putc
        mov al, [ncb+3]
        call hex2
        mov dl, ' '
        call putc
        ret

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
        jbe .p
        add al, 7
.p:     mov dl, al
putc:   push ax
        mov ah, 2
        int 21h
        pop ax
        ret
crlf:   mov dl, 13
        call putc
        mov dl, 10
        jmp putc

nm1:    db 'ATTEST          '
nm2:    db 'ATGRUPPE        '
ncb:    times 64 db 0
abuf:   times 400 db 0
