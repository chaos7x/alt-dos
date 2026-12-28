; SPDX-License-Identifier: GPL-2.0-or-later
; DPMI 1.0 in der DOS-Box: erweiterter Ausnahmerahmen (0210h-0213h),
; Geraete- und DOS-Speicher einblenden (0508h, 0509h).
; Bauen: nasm -f bin dpmi10.asm -o DPMI10.COM
; Aufruf: DPMI10 [3|4|5] (3 = 32-Bit-Programm, 4 = am Ende haengen, 5 =
; Bildspeicher im Grafikmodus vergleichen und fuellen bis Taste);
; je Pruefung "ok" oder "FEHLER".
        cpu 386
        org 100h
%macro I31 1
        mov ax, %1
        int 31h
%endmacro
%macro T 2                              ; Pruefung: CF = 1 falsch
        mov dx, %%t
        call say
        jmp %%e
%%t:    db %1, ': $'
%%e:
%endmacro
%macro CHK 1                            ; Bedingung falsch -> CF, Sprung %1
        jne %1
%endmacro

start:  cld
        mov ah, 4Ah
        mov bx, 1000h
        int 21h
        mov ax, 4F01h                   ; linearer Bildspeicher?
        mov cx, 4101h
        mov di, vbe
        int 10h
        mov ax, 1687h
        int 2Fh
        or ax, ax
        jnz ende
        mov [ent], di
        mov [ent+2], es
        mov ah, 48h
        mov bx, si
        or bx, bx
        jz .n
        int 21h
        mov es, ax
.n:     xor ax, ax
        cmp byte [82h], '3'
        jne .k
        inc ax
        mov byte [is32], 1
.k:     mov [rmcs], cs
        call far [ent]
        jc ende
        mov [selp], es                  ; PSP
        push ds
        pop es
        mov [seld], ds
        mov [sels], ss
        movzx esp, sp
        mov ah, 62h                     ; PSP als derselbe Selektor
        int 21h
        cmp bx, [selp]
        je .ps
        stc
.ps:    T '62h PSP', 0
        ; Faehigkeiten
        mov edi, buf
        I31 0401h
        jc .c
        test al, 0Ch
        jz .cf
        test al, 08h
        jz .cf
        test al, 04h
        jnz .c
.cf:    stc
.c:     T '0401h Faehigkeiten', 0

        ; #GP, Ruecksprung ueber den neuen Rahmen, DS/ES/EIP geaendert
        mov bl, 13
        I31 0210h
        jc .g
        mov [old13], edx
        mov [old13+4], cx
        mov cx, cs
        mov edx, hgp
        mov bl, 13
        I31 0212h
        jc .g
        mov byte [mode], 1
        mov dword [resume], .g1
        mov esi, 12345678h
        xor ax, ax
        mov fs, ax
        mov ax, 0FFFCh                  ; Selektor hinter der LDT (QEMU
.gf:    mov fs, ax                      ; prueft FS = 0 nicht): #GP(FFFCh)
        jmp .gb
.g1:    cmp esi, 12345678h
        CHK .gb
        cmp dword [xip], .gf
        CHK .gb
        mov ax, fs
        cmp ax, [seld]                  ; vom Handler im Rahmen gesetzt
        CHK .gb
        cmp byte [bad], 0
        CHK .gb
        cmp byte [hits], 1
        CHK .gb
        clc
        jmp .g
.gb:    stc
.g:     T '#GP neuer Rahmen', 0
        ; dasselbe, Ruecksprung ueber den alten
        mov byte [mode], 2
        mov dword [resume], .o1
        xor ax, ax
        mov fs, ax
        mov ax, 0FFFCh
        mov fs, ax
        jmp .ob
.o1:    cmp byte [hits], 2
        CHK .ob
        mov ax, fs                      ; hier zaehlt nur der alte
        or ax, ax
        CHK .ob
        clc
        jmp .o
.ob:    stc
.o:     T '#GP alter Rahmen', 0

        ; Seitenfehler im reservierten Block: CR2, Seite zusagen, weiter
        xor ebx, ebx
        mov ecx, 10000h
        xor edx, edx
        I31 0504h
        jc .p
        mov [lin], ebx
        mov [hnd], esi
        xor ax, ax
        mov cx, 1
        I31 0000h
        jc .p
        mov [selb], ax
        mov bx, ax
        mov cx, [lin+2]
        mov dx, [lin]
        I31 0007h
        mov cx, 0
        mov dx, 0FFFFh
        I31 0008h
        mov cx, cs
        mov edx, hpf
        mov bl, 14
        I31 0212h
        jc .p
        mov gs, [selb]
        mov byte [bad], 0
        mov dword [gs:3004h], 0CAFE1234h
        cmp dword [gs:3004h], 0CAFE1234h
        CHK .pb
        cmp dword [gs:3000h], 0
        CHK .pb
        mov eax, [lin]
        add eax, 3004h
        cmp eax, [xcr2]
        CHK .pb
        cmp byte [bad], 0
        CHK .pb
        clc
        jmp .p
.pb:    stc
.p:     T '#PF CR2 und Wiederholung', 0

        ; INT 3 und Einzelschritt
        mov cx, cs
        mov edx, hbp
        mov bl, 3
        I31 0212h
        jc .b
        mov cx, cs
        mov edx, hdb
        mov bl, 1
        I31 0212h
        jc .b
        mov byte [steps], 0
        int3                            ; Handler setzt TF
.b1:    nop
        nop
        nop
        nop
        nop
        cmp dword [xip], .b1
        CHK .bb
        cmp byte [steps], 4             ; Handler loescht TF beim 4.
        CHK .bb
        cmp byte [bad], 0
        CHK .bb
        clc
        jmp .b
.bb:    stc
.b:     T 'INT 3, Einzelschritt', 0

        ; Division im PM, an den Real Mode weitergereicht (INT 0 dort)
        mov bl, 0
        I31 0200h
        mov [iv0], dx
        mov [iv0+2], cx
        mov cx, [rmcs]
        mov dx, rm0
        mov bl, 0
        I31 0201h
        mov bl, 0
        I31 0210h
        mov [old0], edx
        mov [old0+4], cx
        mov cx, cs
        mov edx, hch
        mov bl, 0
        I31 0212h
        mov ax, 100
        xor dx, dx
        xor bx, bx
        div bx                          ; rm0 setzt BX = 5
        cmp ax, 20
        CHK .db
        cmp byte [rmhit], 1
        CHK .db
        clc
        jmp .d
.db:    stc
.d:     T 'Weitergabe an INT 0', 0

        ; Ausnahmen im Real Mode: Division, #UD, INT 3
        mov bl, 0
        I31 0211h
        jc .r
        mov [old0], edx
        mov [old0+4], cx
        mov byte [bad], 0
        mov cx, cs
        mov edx, hrm
        mov bl, 0
        I31 0213h
        jc .r
        mov bl, 6
        mov cx, cs
        mov edx, hrm
        I31 0213h
        jc .r
        mov byte [hits], 0
        mov word [regs+2Ah], rmp
        mov ax, [rmcs]
        mov [regs+2Ch], ax
        mov [regs+24h], ax
        mov dword [regs+2Eh], 0
        mov edi, regs
        xor bx, bx
        xor cx, cx
        I31 0301h
        jc .r
        cmp byte [hits], 2
        CHK .rb
        cmp word [regs+1Ch], 4711
        CHK .rb
        cmp word [regs+22h], 1234h      ; ES im Rahmen gesetzt
        CHK .rb
        cmp byte [bad], 0
        CHK .rb
        clc
        jmp .r
.rb:    stc
.r:     T 'Real Mode: Division, #UD', 0
        mov byte [rmhit], 0             ; Handler reicht weiter -> INT 0
        mov cx, cs
        mov edx, hch
        mov bl, 0
        I31 0213h
        mov word [regs+2Ah], rmq
        mov dword [regs+2Eh], 0
        mov edi, regs
        xor bx, bx
        xor cx, cx
        I31 0301h
        jc .s
        cmp byte [rmhit], 1
        CHK .sb
        cmp word [regs+1Ch], 20
        CHK .sb
        clc
        jmp .s
.sb:    stc
.s:     T 'Real Mode: Weitergabe', 0
        mov cx, [iv0+2]
        mov dx, [iv0]
        mov bl, 0
        I31 0201h

        ; 0509h: 3 Seiten DOS-Speicher im Block
        mov bx, 400h
        I31 0100h
        jc .m
        movzx eax, ax
        shl eax, 4
        add eax, 0FFFh
        and eax, ~0FFFh
        mov [dos], eax
        mov dword [gs:2000h], 11111111h ; Seite 2: Zugesagtes weicht
        mov esi, [hnd]
        mov ebx, 1000h
        mov ecx, 3
        mov edx, [dos]
        I31 0509h
        jc .m
        mov cx, 1
        I31 0000h
        mov [sell], ax
        mov bx, ax
        mov cx, [dos+2]
        mov dx, [dos]
        I31 0007h
        mov cx, 0
        mov dx, 2FFFh
        I31 0008h
        mov fs, [sell]
        mov dword [gs:1010h], 0AAAA5555h
        cmp dword [fs:10h], 0AAAA5555h
        CHK .mb
        mov dword [fs:2FFCh], 0DEADBEEFh
        cmp dword [gs:3FFCh], 0DEADBEEFh
        CHK .mb
        mov esi, [hnd]                  ; Arten: 0 2 2 2 0
        xor ebx, ebx
        mov ecx, 5
        mov edx, buf
        I31 0506h
        jc .m
        mov ax, [buf]
        or ax, [buf+8]
        and ax, 7
        CHK .mb
        mov ax, [buf+2]
        and ax, 0Fh
        cmp ax, 0Ah
        CHK .mb
        mov ax, [buf+6]
        and ax, 0Fh
        cmp ax, 0Ah
        CHK .mb
        clc
        jmp .m
.mb:    stc
.m:     T '0509h DOS-Speicher', 0
        ; Seite wieder zugesagt: eigener Speicher, DOS-Speicher bleibt
        mov word [buf], 9
        mov esi, [hnd]
        mov ebx, 1000h
        mov ecx, 1
        mov edx, buf
        I31 0507h
        jc .u
        cmp dword [gs:1010h], 0
        CHK .ub
        mov dword [gs:1010h], 1
        cmp dword [fs:10h], 0AAAA5555h
        CHK .ub
        clc
        jmp .u
.ub:    stc
.u:     T '0507h nach 0509h', 0

        ; was nicht gehen darf
        mov bp, tabe
.e1:    mov esi, [hnd]
        cmp word [bp+10], 8023h
        jne .e2
        mov esi, 200
.e2:    mov ebx, [bp+2]
        mov ecx, 1
        mov edx, [bp+6]
        mov ax, [bp]
        int 31h
        jnc .eb
        cmp ax, [bp+10]
        CHK .eb
        add bp, 12
        cmp bp, tabx
        jb .e1
        clc
        jmp .e
.eb:    stc
.e:     T 'Fehler 8003h 8023h 8025h', 0

        ; 0508h: Bildspeicher, Gegenprobe ueber 0800h
        test byte [vbe], 80h
        jz .v0
        mov esi, [hnd]
        mov ebx, 4000h
        mov ecx, 2
        mov edx, [vbe+28h]
        or edx, edx
        jz .v0
        I31 0508h
        jc .v
        mov cx, [vbe+28h]
        mov bx, [vbe+2Ah]
        xor si, si
        mov di, 2000h
        I31 0800h
        jc .v
        mov dx, cx
        mov cx, bx
        mov bx, [sell]
        I31 0007h
        mov fs, [sell]
        cmp byte [82h], '5'             ; der Inhalt nur im Grafikmodus: S3
        clc
        jne .v                          ; schaltet das Fenster sonst ab
        mov ax, 4F02h
        mov bx, 4101h
        int 10h
        mov dword [gs:4100h], 01020304h
        cmp dword [fs:100h], 01020304h
        CHK .vb
        mov dword [fs:1200h], 55667788h
        cmp dword [gs:5200h], 55667788h
        CHK .vb
        clc
        jmp .vg
.vb:    mov byte [82h], 0               ; Fehler: Meldung stehen lassen
        stc
.vg:    pushf
        mov ax, 3
        int 10h
        popf
.v:     T '0508h Bildspeicher', 0
        jmp .w
.v0:    mov dx, tnov
        call puts
.w:     cmp byte [82h], '5'
        je svga
.w1:    xor ax, ax
        mov gs, ax
        mov fs, ax
        mov di, [hnd]                   ; Block frei, DOS-Speicher heil
        mov si, 0
        I31 0502h
        jc .x
        mov bx, [sell]
        mov cx, [dos+2]
        mov dx, [dos]
        I31 0007h
        mov fs, bx
        cmp dword [fs:10h], 0AAAA5555h
        CHK .xb
        cmp dword [fs:2FFCh], 0DEADBEEFh
        CHK .xb
        clc
        jmp .x
.xb:    stc
.x:     T 'Block frei', 0
        cmp byte [82h], '4'
        je halt
        jmp ende

; "5": Grafik 101h, die obersten 102 Zeilen ueber 0508h fuellen, bis eine
; Taste kommt - dabei die Sitzung wechseln (hinten muss es warten)
svga:   mov ax, 4F02h
        mov bx, 4101h
        int 10h
        mov esi, [hnd]
        xor ebx, ebx
        mov ecx, 16
        mov edx, [vbe+28h]
        I31 0508h
        mov es, [selb]
        jc .e
        xor ebp, ebp
.l:     mov eax, ebp
        shr eax, 3
        mov ah, al
        mov dx, ax
        shl eax, 16
        mov ax, dx
        xor edi, edi
        mov ecx, 4000h
        a32 rep stosd
        inc ebp
        mov ah, 1
        int 16h
        jz .l
        xor ax, ax
        int 16h
        clc
.e:     push ds
        pop es
        pushf
        mov ax, 3
        int 10h
        popf
        T '0508h Grafik', 0
ende:   mov ax, 4C00h
        int 21h
halt:   hlt
        jmp halt

; ---- Handler: E = Anfang des neuen Rahmens ----
%macro HIN 0
        push ebp
        push eax
        push ds
        mov ds, [cs:seld]
        movzx ebp, sp
        add ebp, 10 + 20h               ; Gesichertes + alter Rahmen
%endmacro
%macro HOUT 0
        pop ds
        pop eax
        pop ebp
        add sp, 20h
        cmp byte [cs:is32], 0
        je %%a
        o32 retf
%%a:    retf
%endmacro
; neuer Rahmen bei [ebp]: 8 Fehler, 0Ch EIP, 10h CS, 14h EFLAGS, 18h ESP,
; 1Ch SS, 20h ES, 24h DS, 28h FS, 2Ch GS, 30h CR2, 34h PTE
hgp:    HIN
        inc byte [hits]
        mov eax, [ebp+0Ch]
        mov [xip], eax
        cmp word [ebp+8], 0FFFCh
        jne .a0
        mov ax, cs
        cmp ax, [ebp+10h]
        je .a
.a0:    inc byte [bad]
.a:     cmp word [ebp+12h], 0           ; Info-Bits
        je .b
        inc byte [bad]
.b:     mov ax, [seld]
        cmp ax, [ebp+24h]
        jne .c
        mov ax, [sels]
        cmp ax, [ebp+1Ch]
        je .d
.c:     inc byte [bad]
.d:     mov ax, [seld]
        mov [ebp+28h], ax               ; FS neu
        mov eax, [resume]
        cmp byte [mode], 2
        je .old
        mov [ebp+0Ch], eax
        HOUT
.old:   cmp byte [is32], 0
        je .o16
        mov [ebp-20h+0Ch], eax
        pop ds
        pop eax
        pop ebp
        o32 retf
.o16:   mov [ebp-20h+6], ax
        pop ds
        pop eax
        pop ebp
        retf
hpf:    HIN
        mov eax, [ebp+30h]
        mov [xcr2], eax
        test byte [ebp+34h], 1
        jz .a
        inc byte [bad]
.a:     push ebx
        push ecx
        push edx
        push esi
        push es
        push ds
        pop es
        mov ebx, eax
        sub ebx, [lin]
        and ebx, ~0FFFh
        mov ecx, 1
        mov edx, attr
        mov esi, [hnd]
        I31 0507h
        jnc .b
        inc byte [bad]
.b:     pop es
        pop esi
        pop edx
        pop ecx
        pop ebx
        HOUT
hbp:    HIN
        mov eax, [ebp+0Ch]
        mov [xip], eax
        or word [ebp+14h], 100h
        HOUT
hdb:    HIN
        inc byte [steps]
        test word [ebp+8], 8000h
        jnz .a
        inc byte [bad]
.a:     cmp byte [steps], 4
        jne .b
        and word [ebp+14h], ~100h
.b:     HOUT
hch:    cmp byte [cs:is32], 0
        je .a
        jmp far dword [cs:old0]
.a:     push word [cs:old0+4]           ; Weitergabe an den alten
        push word [cs:old0]
        retf
hrm:    HIN
        inc byte [hits]
        test byte [ebp+16h], 2          ; VM
        jnz .a
        inc byte [bad]
.a:     mov ax, [rmcs]
        cmp ax, [ebp+10h]
        jne .c
        cmp ax, [ebp+24h]
        je .b
.c:     inc byte [bad]
.b:     mov word [ebp+20h], 1234h       ; ES
        add dword [ebp+0Ch], 2          ; DIV BX bzw. UD2 uebergehen
        HOUT

; ---- Real Mode ----
rm0:    mov byte [cs:rmhit], 1
        mov bx, 5
        iret
rmp:    xor dx, dx
        xor bx, bx
        div bx
        db 0Fh, 0Bh
        mov ax, 4711
        retf
rmq:    mov ax, 100
        xor dx, dx
        xor bx, bx
        div bx
        retf

say:    pushf
        inc byte [num]
        call puts
        mov dx, tok
        popf
        jnc puts
        mov dx, tbad
puts:   pusha
        mov si, dx
.l:     lodsb
        cmp al, '$'
        je .e
        mov dl, al
        mov ah, 2
        int 21h
        jmp .l
.e:     popa
        ret
        align 4
ent     dd 0
resume  dd 0
xip     dd 0
xcr2    dd 0
lin     dd 0
hnd     dd 0
dos     dd 0
iv0     dd 0
old13   dd 0, 0
old0    dd 0, 0
seld    dw 0
sels    dw 0
selp    dw 0
selb    dw 0
sell    dw 0
rmcs    dw 0
attr    dw 9
is32    db 0
mode    db 0
hits    db 0
bad     db 0
steps   db 0
rmhit   db 0
num     db 0
tok     db 'ok', 13, 10, '$'
tbad    db 'FEHLER', 13, 10, '$'
tnov    db '0508h: kein linearer Bildspeicher', 13, 10, '$'
; Aufruf, EBX, EDX, erwarteter Fehler
%macro E 4
        dw %1
        dd %2, %3
        dw %4
%endmacro
tabe:   E 0508h, 0, 00100000h, 8003h    ; RAM
        E 0508h, 0, 000A0000h, 8003h    ; VGA-Fenster (nachgebildet)
        E 0508h, 0, 0FEE00000h, 8003h   ; APIC
        E 0508h, 0, 0FFFFF000h, 8003h   ; BIOS
        E 0509h, 0, 000A0000h, 8003h
        E 0509h, 0, 00100000h, 8003h
        E 0509h, 0, 00010001h, 8025h
        E 0509h, 1, 00010000h, 8025h
        E 0509h, 10000h, 00010000h, 8025h
        E 0508h, 0, 0E0000000h, 8023h
tabx:
regs    times 32h db 0
        align 4
buf     times 128 db 0
vbe     times 256 db 0
