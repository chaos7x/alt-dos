; SPDX-License-Identifier: GPL-2.0-or-later
; mpu.asm -> MPU.COM: spielt in der DOS-Box ueber die MPU-401 (330h, UART)
; A4 und A5 je 1 s auf Programm 0, wie Spiele mit "General MIDI"
        cpu 8086
        org 100h
        mov dx,331h
        mov al,0FFh
        call cmd
        mov al,3Fh
        call cmd
        mov si,seq
nxt:    lodsb
        cmp al,0FFh
        je  ende
        cmp al,0FEh
        je  pause
        dec dx
        out dx,al
        inc dx
        jmp nxt
pause:  mov ah,0
        int 1Ah
        mov bx,dx
w1:     mov ah,0
        int 1Ah
        sub dx,bx
        cmp dx,18
        jb  w1
        mov dx,331h
        jmp nxt
cmd:    out dx,al
        xor cx,cx
c1:     in  al,dx
        test al,80h
        loopnz c1
        dec dx
        in  al,dx
        inc dx
        ret
ende:   mov ax,4C00h
        int 21h
seq:    db 0C0h,0, 90h,69,127, 0FEh, 80h,69,0, 90h,81,127, 0FEh, 80h,81,0, 0FEh, 0FFh
