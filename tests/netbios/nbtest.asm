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
        mov cx, 0                       ; fertig abwarten: das NCB darf
.bw:    cmp byte [ncb+49], 0FFh         ; vorher nicht wiederverwendet
        jne .bf                         ; werden (der Dienst schreibt es
        push cx                         ; spaeter zurueck)
        mov ah, 2Ch
        int 21h
        pop cx
        loop .bw
.bf:
        mov al, 33h                     ; LANA 1 -> 23
        call clear
        mov byte [ncb+48], 1
        call run2
        call crlf

; Teil 2 (mit Dienst NETBIOS.EXE und einem NBT-Rechner "SAMBAPI" im Netz)
        mov al, 0
        call clear
        mov si, nm3                     ; ADD NAME NBBOX1 (bleibt)
        mov al, 30h
        call runn
        mov al, [ncb+3]
        mov [n1], al
        mov si, nm4                     ; SAMBAPI<00>: im Netz vergeben -> 16
        mov al, 30h
        call runn
        mov si, nm5                     ; FIND NAME SAMBAPI<20>
        mov word [ncb+4], abuf
        mov [ncb+6], cs
        mov word [ncb+8], 400
        mov al, 78h
        call runn
        mov al, [abuf]                  ; Knoten
        call hex2
        call crlf
        mov si, nm5                     ; ADAPTER STATUS fern
        mov word [ncb+4], abuf
        mov [ncb+6], cs
        mov word [ncb+8], 400
        mov al, 33h
        call runn
        call names
        mov si, nm6                     ; ohne Warten: ADD NAME NBBOX2
        mov al, 0B0h
        call runn
        mov cx, 0                       ; bis NCB_CPLT <> FFh
.w:     cmp byte [ncb+49], 0FFh
        jne .f
        push cx
        mov ah, 2Ch                     ; (Zeit vergehen lassen)
        int 21h
        pop cx
        loop .w
.f:     mov al, [ncb+49]
        call hex2
        mov al, [ncb+3]
        call hex2
        call crlf
;
; Teil 3: Datagramme (N2c)
        mov bx, nc2                     ; RECV BCAST DG ohne Warten
        mov byte [bx], 0A3h
        call post
        mov bx, nc3                     ; RECV DG fuer NBBOX1 ohne Warten
        mov byte [bx], 0A1h
        call post
        mov si, nm3                     ; SEND DG an NBBOX1 (hier)
        mov al, 20h
        call sendd
        mov bx, nc3
        call show
        mov si, nm3                     ; SEND BCAST DG (auch an uns)
        mov al, 22h
        call sendd
        mov bx, nc2
        call show
        mov si, nm5                     ; SEND DG an SAMBAPI<20> (Netz)
        mov al, 20h
        call sendd
        mov bx, nc2                     ; RECV BCAST: Rundruf von aussen
        mov byte [bx], 0A3h
        call post
        mov bh, 40
.r:     cmp byte [nc2+49], 0FFh
        jne .rf
        push bx
        mov bh, 1
        call wsec
        pop bx
        dec bh
        jnz .r
.rf:    mov bx, nc2
        call show
        mov bx, nc3                     ; CANCEL eines offenen RECV DG
        mov byte [bx], 0A1h
        call post
        call clear
        mov word [ncb+4], nc3
        mov [ncb+6], cs
        mov al, 35h
        call run2
        call crlf
        mov bx, nc3
        call show
;
; Teil 4: Sitzungen (N2d)
; (a) CALL SAMBAPI<20> (auf 10.9.0.1:139 ein Echo-Dienst), SEND, RECEIVE
        call clear
        mov si, nm5
        mov di, ncb+10
        call cp16
        mov si, nm3
        mov di, ncb+26
        call cp16
        mov al, 10h
        call run2
        call lsnout
        mov al, [ncb+2]
        mov [l1], al
        call ssend                      ; "HALLO AT-DOS"
        call srecv
        call shang
; (b) LISTEN NBBOX1 * ohne Warten, Linux-Rechner ruft an
        mov bx, nc2
        call lsnb
        mov si, nm3
        mov di, nc2+26
        call cp16
        mov byte [nc2+10], '*'
        mov byte [nc2], 91h
        call post
        mov bh, 90
.l:     cmp byte [nc2+49], 0FFh
        jne .lf
        push bx
        mov bh, 1
        call wsec
        pop bx
        dec bh
        jnz .l
.lf:    mov al, [nc2+49]
        call hex2
        mov al, [nc2+2]
        mov [l1], al
        call hex2
        mov dl, ' '
        call putc
        mov si, nc2+10
        mov cx, 16
.c:     mov dl, [si]
        call putc
        inc si
        loop .c
        call crlf
        call srecv
        call ssend
        call shang
; (c) zwischen zwei Boxnamen: LISTEN NBBOX2 ohne Warten, CALL von NBBOX1
        mov bx, nc2
        call lsnb
        mov si, nm6
        mov di, nc2+26
        call cp16
        mov byte [nc2+10], '*'
        mov byte [nc2], 91h
        call post
        call clear
        mov si, nm6
        mov di, ncb+10
        call cp16
        mov si, nm3
        mov di, ncb+26
        call cp16
        mov al, 10h
        call run2
        call lsnout
        mov al, [ncb+2]
        mov [l1], al
        mov al, [nc2+49]                ; LISTEN fertig?
        call hex2
        mov al, [nc2+2]
        mov [l2], al
        call hex2
        call crlf
        mov bx, nc3                     ; CHAIN SEND ohne Warten
        call lsnb
        mov al, [l1]
        mov [nc3+2], al
        mov word [nc3+4], txt
        mov [nc3+6], cs
        mov word [nc3+8], 6
        mov word [nc3+10], 6
        mov word [nc3+12], txt+6
        mov [nc3+14], cs
        mov byte [nc3], 97h
        mov byte [nc3+48], 0
        mov bx, nc3
        int 5Ch
        call hex2
        mov al, [nc3+49]
        call hex2
        call crlf
        mov al, [l2]                    ; RECEIVE (8 Byte) -> 06h
        mov [l1], al
        mov word [rlen], 8
        call srecv
        mov word [rlen], 100
        call srecv                      ; Rest -> 00h
        mov al, [nc3+49]                ; CHAIN SEND jetzt fertig
        call hex2
        call crlf
        call clear                      ; SESSION STATUS NBBOX1
        mov si, nm3
        mov di, ncb+26
        call cp16
        mov word [ncb+4], abuf
        mov [ncb+6], cs
        mov word [ncb+8], 400
        mov al, 34h
        call run2
        mov al, [abuf+1]
        call hex2
        mov al, [abuf+4+1]
        call hex2
        call crlf
        mov al, [ncb+2]                 ; (Rufer-LSN steht noch in ncb? nein)
        mov al, [l2]
        push ax
        mov al, [nc3+2]                 ; HANGUP der Rufer-Seite
        mov [l1], al
        call shang
        pop ax
        mov [l1], al
        call srecv                      ; Gegenseite: 0Ah
;
; Teil 5: POST-Routine (RECEIVE DG ohne Warten, dann SEND DG an uns)
        mov bx, nc3
        call lsnb
        mov word [nc3+44], postr
        mov [nc3+46], cs
        mov byte [nc3], 0A1h
        mov bx, nc3
        call post
        mov si, nm3
        mov al, 20h
        call sendd
        mov cx, 0
.p:     cmp byte [pcnt], 0
        jne .pf
        push cx
        mov ah, 2Ch
        int 21h
        pop cx
        loop .p
.pf:    mov al, [pcnt]                  ; Aufrufe, AL, ES:BX = NCB?
        call hex2
        mov al, [pal]
        call hex2
        mov dl, ' '
        call putc
        mov ax, [pes]
        mov bx, cs
        sub ax, bx
        call hex4
        mov ax, [pbx]
        sub ax, nc3
        call hex4
        mov dl, ' '
        call putc
        mov al, [pif]
        call hex2
        call crlf
        mov bh, 25                      ; 25 s warten: nmblookup von aussen
        call wsec
        mov ax, 4C00h
        int 21h

; POST-Routine: zaehlen, AL/ES:BX/IF merken, IRET
postr:  inc byte [cs:pcnt]
        mov [cs:pal], al
        mov [cs:pbx], bx
        mov [cs:pes], es
        push ax
        pushf
        pop ax
        mov [cs:pif], ah                ; Bit 1 = IF
        pop ax
        iret

; 16 Byte SI -> DI
cp16:   mov cx, 16
        rep movsb
        ret

; NCB bei BX leeren
lsnb:   mov di, bx
        mov cx, 64
        xor al, al
        rep stosb
        ret

lsnout: mov al, [ncb+2]
        call hex2
        jmp crlf

; SEND "HALLO AT-DOS" auf Sitzung l1
ssend:  call clear
        mov al, [l1]
        mov [ncb+2], al
        mov word [ncb+4], txt
        mov [ncb+6], cs
        mov word [ncb+8], 12
        mov al, 14h
        call run2
        jmp crlf

; RECEIVE auf l1 (rlen Byte) und zeigen
srecv:  call clear
        mov al, [l1]
        mov [ncb+2], al
        mov word [ncb+4], dbuf
        mov [ncb+6], cs
        mov ax, [rlen]
        mov [ncb+8], ax
        mov al, 15h
        call run2
        mov bx, ncb
        jmp show

shang:  call clear
        mov al, [l1]
        mov [ncb+2], al
        mov al, 12h
        call run2
        jmp crlf

; BH Sekunden warten
wsec:   mov ah, 2Ch
        int 21h
        mov bl, dh
.s:     mov ah, 2Ch
        int 21h
        cmp dh, bl
        je .s
        mov bl, dh
        dec bh
        jnz .s
        ret

; NCB bei BX (Befehl schon gesetzt) mit NBBOX1-Nummer und dbuf abschicken
post:   mov al, [n1]
        mov [bx+3], al
        mov word [bx+4], dbuf
        cmp bx, nc2
        jne .p
        mov word [bx+4], dbuf2
.p:     mov [bx+6], cs
        mov word [bx+8], 100
        mov byte [bx+48], 0
        push bx
        mov al, [bx]
        call hex2
        mov dl, ' '
        call putc
        pop bx
        int 5Ch
        call hex2
        jmp crlf

; SEND (BCAST) DG AL an Name SI, Text "HALLO AT-DOS"
sendd:  push ax
        call clear
        mov di, ncb+10
        mov cx, 16
        rep movsb
        mov al, [n1]
        mov [ncb+3], al
        mov word [ncb+4], txt
        mov [ncb+6], cs
        mov word [ncb+8], 12
        pop ax
        call run2
        jmp crlf

; Ergebnis eines NCB bei BX: CPLT, Laenge, Absender, Daten
show:   mov al, [bx+49]
        call hex2
        mov dl, ' '
        call putc
        mov ax, [bx+8]
        call hex4
        mov dl, ' '
        call putc
        mov si, bx
        add si, 10
        mov cx, 16
.a:     mov dl, [si]
        call putc
        inc si
        loop .a
        mov dl, ' '
        call putc
        mov si, [bx+4]
        mov cx, [bx+8]
        cmp byte [bx+49], 0
        jne .e
        jcxz .e
        cmp cx, 40
        jbe .d
        mov cx, 40
.d:     mov dl, [si]
        cmp dl, ' '
        jae .k
        mov dl, '.'
.k:     call putc
        inc si
        loop .d
.e:     jmp crlf

; Namen aus abuf (ADAPTER STATUS): Zahl, dann je Name Text, Nummer, Status
names:  mov al, [abuf+58]
        call hex2
        call crlf
        xor cx, cx
        mov cl, [abuf+58]
        jcxz .e
        mov si, abuf+60
.n:     push cx
        mov cx, 15
.c:     mov dl, [si]
        call putc
        inc si
        loop .c
        mov dl, ' '
        call putc
        lodsb
        call hex2
        lodsb
        call hex2
        lodsb
        call hex2
        call crlf
        pop cx
        loop .n
.e:     ret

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
nm3:    db 'NBBOX1          '
nm4:    db 'SAMBAPI        ', 0
nm5:    db 'SAMBAPI        ', 20h
nm6:    db 'NBBOX2          '
ncb:    times 64 db 0
abuf:   times 400 db 0
n1:     db 0
l1:     db 0
l2:     db 0
rlen:   dw 100
pcnt:   db 0
pal:    db 0
pif:    db 0
pbx:    dw 0
pes:    dw 0
txt:    db 'HALLO AT-DOS'
nc2:    times 64 db 0
nc3:    times 64 db 0
dbuf:   times 100 db 0
dbuf2:  times 100 db 0
