; SPDX-License-Identifier: GPL-2.0-or-later
; GTON.COM: Ton neben laufender Grafik (docs/DOSBOX.md "Grafik im Fenster").
; Modus 13h, ein Balken laeuft im Takt des Strahlruecklaufs, dazu ein Sinus von
; 430,7 Hz ueber die Sound Blaster (220h, IRQ 5 oder erstes Zeichen der Zeile,
; DMA 1, 8 Bit, 11.025 Hz, selbst wiederholender Puffer von 4 KB). Rund 10 s, danach
; Bilder und Interrupts als Hexzahl nach C:\GTON.TXT; Soll 36h Interrupts.
cpu 386
org 100h
        cld
        mov al,[82h]
        cmp al,'1'
        jb  .v
        cmp al,'7'
        ja  .v
        and al,0Fh
        mov [irqn],al
.v:     mov ax,ds               ; Puffer: naechste 4-KB-Grenze (lin.) hinter uns
        add ax,1000h
        add ax,0FFh
        and ax,0FF00h
        mov [pseg],ax
        mov es,ax
        xor di,di
        fninit
        mov cx,4096
.s:     mov [n],di
        fild word [n]
        fmul dword [w]
        fsin
        fmul dword [amp]
        fistp word [n]
        mov al,[n]
        add al,80h
        stosb
        loop .s
        mov ax,13h
        int 10h
        mov al,[irqn]
        xor ah,ah
        add al,8
        mov bx,ax
        shl bx,2
        push 0
        pop es
        cli
        mov ax,[es:bx]
        mov [alt],ax
        mov ax,[es:bx+2]
        mov [alt+2],ax
        mov word [es:bx],isr
        mov [es:bx+2],cs
        mov cl,[irqn]
        mov ah,1
        shl ah,cl
        in  al,21h
        mov [maske],al
        not ah
        and al,ah
        out 21h,al
        sti
        mov dx,226h             ; DSP zuruecksetzen
        mov al,1
        out dx,al
        mov cx,200
.d:     in  al,80h
        loop .d
        xor al,al
        out dx,al
        mov cx,2000
        mov dx,22Eh
.r:     in  al,dx
        test al,80h
        loopz .r
        mov dl,2Ah
        in  al,dx
        mov [dsp],al
        mov al,5                ; DMA 1
        out 0Ah,al
        out 0Ch,al
        mov al,59h              ; Speicher -> Karte, wiederholen
        out 0Bh,al
        movzx eax,word [pseg]
        shl eax,4
        out 2,al
        mov al,ah
        out 2,al
        shr eax,16
        out 83h,al
        mov al,0FFh
        out 3,al
        mov al,0Fh
        out 3,al
        mov al,1
        out 0Ah,al
        mov al,0D1h
        call cmdo
        mov al,40h
        call cmdo
        mov al,165              ; 256 - 1000000/11025
        call cmdo
        mov al,48h
        call cmdo
        mov al,0FFh
        call cmdo
        mov al,7
        call cmdo
        mov al,1Ch
        call cmdo
        push 0A000h
        pop es
        mov ax,40h
        mov fs,ax
        mov ebp,[fs:6Ch]
.b:     mov dx,3DAh
.b1:    in  al,dx
        test al,8
        jnz .b1
.b2:    in  al,dx
        test al,8
        jz  .b2
        inc word [bild]
        mov bx,[x]
        call spalte0
        add bx,16
        cmp bx,320
        jb  .b3
        sub bx,320
.b3:    call spalte1
        mov bx,[x]
        inc bx
        cmp bx,320
        jb  .b4
        xor bx,bx
.b4:    mov [x],bx
        mov eax,[fs:6Ch]
        sub eax,ebp
        cmp eax,182
        jb  .b
        mov al,0DAh
        call cmdo
        mov al,0D3h
        call cmdo
        mov al,[maske]
        out 21h,al
        mov ax,3
        int 10h
        mov ax,[bild]
        mov di,t1
        call hex
        mov ax,[irqs]
        mov di,t2
        call hex
        mov al,[dsp]
        mov di,t3
        call hex
        push ds
        pop es
        mov ah,3Ch
        xor cx,cx
        mov dx,name
        int 21h
        mov bx,ax
        mov ah,40h
        mov cx,txte-txt
        mov dx,txt
        int 21h
        mov ah,3Eh
        int 21h
        mov ax,4C00h
        int 21h
spalte0: xor al,al
        jmp sp1
spalte1: mov al,14
sp1:    mov di,bx
        mov cx,200
.s:     mov [es:di],al
        add di,320
        loop .s
        ret
cmdo:   push ax
        mov dx,22Ch
.w:     in  al,dx
        test al,80h
        jnz .w
        pop ax
        out dx,al
        ret
hex:    push ds
        pop es
        mov cx,4
.h:     rol ax,4
        push ax
        and al,15
        add al,90h
        daa
        adc al,40h
        daa
        stosb
        pop ax
        loop .h
        ret
isr:    push ax
        push dx
        mov dx,22Eh
        in  al,dx
        inc word [cs:irqs]
        mov al,20h
        out 20h,al
        pop dx
        pop ax
        iret
w:      dd 0.245436926          ; 2 pi * 160 / 4096
amp:    dd 100.0
irqn:   db 5
maske:  db 0
dsp:    db 0
n:      dw 0
x:      dw 0
bild:   dw 0
irqs:   dw 0
pseg:   dw 0
alt:    dd 0
name:   db 'C:\GTON.TXT',0
txt:    db 'Bilder '
t1:     db '0000  Interrupts '
t2:     db '0000  DSP '
t3:     db '0000',13,10
txte:
