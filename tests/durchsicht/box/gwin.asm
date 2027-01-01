; SPDX-License-Identifier: GPL-2.0-or-later
; GWIN.COM: Grafik der DOS-Box im Fenster (docs/DOSBOX.md "Grafik im Fenster")
; Tasten: 1 Modus 13h (Farbfelder, Schrift), 2 eigene Farben ueber die Ports,
; 4/5/6 CGA, 3 Textmodus, 0 EGA (Vollbild), x Mode X (Vollbild), a laufender
; Balken 3 s mit Strahlruecklauf, Bilder je Lauf als Hexzahl, k ganzer Schirm
; neu in jedem Bild (schlimmster Fall), m Maus (Stelle und Tasten, bis
; Taste), s Bild ueber die Startadresse rollen, d Farbtabelle nach DACn.BIN, q Ende
cpu 386
org 100h
start:  cld
next:   xor ah,ah
        int 16h
        cmp al,'q'
        je  ende
        mov si,tab
.s:     cmp byte [si],0
        je  next
        cmp al,[si]
        je  .g
        add si,3
        jmp .s
.g:     call [si+1]
        jmp next
ende:   mov ax,3
        int 10h
        mov ax,4C00h
        int 21h
tab:    db '1'
        dw m13
        db '2'
        dw farb
        db '4'
        dw m4
        db '5'
        dw m5
        db '6'
        dw m6
        db '3'
        dw m3
        db '0'
        dw ega
        db 'x'
        dw modex
        db 'a'
        dw balken
        db 'k'
        dw voll
        db 'm'
        dw maus
        db 's'
        dw rollen
        db 'd'
        dw dac
        db 0
m3:     mov ax,3
        int 10h
        mov dx,txt
        mov ah,9
        int 21h
        ret
ega:    mov ax,0Dh
        int 10h
        mov ax,0C0Ah            ; Punkt ueber das BIOS
        mov cx,100
        mov dx,100
        xor bx,bx
        int 10h
        ret
m13:    mov ax,13h
        int 10h
        push word 0A000h
        pop es
        xor di,di
        xor dx,dx               ; 16 x 16 Felder zu 20 x 12
.y:     xor bx,bx
.x:     mov ax,dx
        push dx
        mov cl,12
        div cl
        shl al,4
        add al,bl
        mov cx,20
        rep stosb
        pop dx
        inc bx
        cmp bx,16
        jb  .x
        inc dx
        cmp dx,192
        jb  .y
        mov dx,0101h
        call pos
        mov si,txt
        jmp bios
farb:   mov dx,3C8h             ; Farbe i = (i/4, 0, 63-i/4)
        xor al,al
        out dx,al
        inc dx
        xor cx,cx
.f:     mov al,cl
        shr al,2
        out dx,al
        mov ah,al
        xor al,al
        out dx,al
        mov al,63
        sub al,ah
        out dx,al
        inc cl
        jnz .f
        ret
m4:     mov ax,4
        jmp cga
m5:     mov ax,5
        jmp cga
m6:     mov ax,6
cga:    int 10h
        push word 0B800h
        pop es
        mov di,80*20            ; senkrechte Streifen in beiden Baenken
        mov cx,80*40
        mov al,1Bh
        rep stosb
        mov di,2000h+80*20
        mov cx,80*40
        mov al,1Bh
        rep stosb
        mov cx,100              ; Schraege ueber das BIOS
.p:     mov dx,cx
        add dx,90
        mov ax,0C01h
        xor bx,bx
        int 10h
        loop .p
        mov dx,0101h
        call pos
        mov si,txt
        jmp bios
pos:    mov ah,2
        xor bh,bh
        int 10h
        ret
bios:   lodsb
        cmp al,'$'
        je  .e
        mov ah,0Eh
        mov bx,15
        int 10h
        jmp bios
.e:     ret
; AX als Hexzahl
hex:    mov cx,4
.h:     rol ax,4
        push ax
        push cx
        and al,15
        add al,'0'
        cmp al,'9'
        jbe .o
        add al,7
.o:     mov ah,0Eh
        mov bx,15
        int 10h
        pop cx
        pop ax
        loop .h
        mov ax,0E20h
        mov bx,15
        int 10h
        ret
retr:   mov dx,3DAh
.a:     in  al,dx
        test al,8
        jnz .a
.b:     in  al,dx
        test al,8
        jz  .b
        ret
zeit:   push ds                 ; BIOS-Takt (18,2 Hz)
        push word 40h
        pop ds
        mov ax,[6Ch]
        pop ds
        ret
; Takte bis 55 = 3 s; BP zaehlt Bilder
lauf:   call zeit
        mov [t0],ax
        xor bp,bp
.l:     call retr
        call [was]
        inc bp
        call zeit
        sub ax,[t0]
        cmp ax,55
        jb  .l
        mov dx,0000h
        call pos
        mov ax,bp
        jmp hex
balken: mov word [was],.b
        jmp lauf
.b:     push word 0A000h
        pop es
        mov ax,bp
        and ax,127
        mov bx,ax
        mov di,320*100
        mov dx,20
.y:     push di
        xor al,al
        mov cx,200
        push di
        rep stosb
        pop di
        add di,bx
        mov al,40
        mov cx,40
        rep stosb
        pop di
        add di,320
        dec dx
        jnz .y
        ret
voll:   mov word [was],.v
        jmp lauf
.v:     push word 0A000h
        pop es
        xor di,di
        mov ax,bp
        mov ah,al
        mov cx,32000
        rep stosw
        ret
rollen: mov cx,64               ; 64 Zeilen nach oben, 13h: 80 je Zeile
        xor bx,bx
.r:     call retr
        add bx,80
        mov dx,3D4h
        mov al,0Ch
        mov ah,bh
        out dx,ax
        mov al,0Dh
        mov ah,bl
        out dx,ax
        loop .r
        ret
modex:  mov ax,13h
        int 10h
        mov dx,3C4h
        mov ax,0604h
        out dx,ax
        push word 0A000h
        pop es
        xor di,di
        mov cx,16000
        mov al,3
        rep stosb
        ret
maus:   xor ax,ax
        int 33h
        mov ax,1
        int 33h
.m:     mov ax,3
        int 33h
        push bx
        push dx
        push cx
        mov dx,0000h
        call pos
        pop ax
        call hex
        pop ax
        call hex
        pop ax
        call hex
        mov ah,1
        int 16h
        jz  .m
        mov ax,2
        int 33h
        ret
dac:    push ds
        pop es
        mov ax,1017h
        xor bx,bx
        mov cx,256
        mov dx,buf
        int 10h
        mov ah,0Fh
        int 10h
        add al,'0'              ; 13h -> C
        mov [dn+3],al
        mov ah,3Ch
        xor cx,cx
        mov dx,dn
        int 21h
        jc  .e
        mov bx,ax
        mov ah,40h
        mov cx,768
        mov dx,buf
        int 21h
        mov ah,3Eh
        int 21h
.e:     ret
dn:     db 'DAC0.BIN',0
txt:    db 'AT-DOS im Fenster$'
t0:     dw 0
was:    dw 0
buf:
