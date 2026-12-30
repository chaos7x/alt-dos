; SPDX-License-Identifier: GPL-2.0-or-later
; DOS-Aufrufe der Box (eigener Kern atdoscm, kernel/dem.c), je Pruefung
; "ok" oder "FEHLER". Bauen: nasm -f bin dostest.asm -o DOSTEST.COM
; Aufruf: DOSTEST (alle ohne Tasten), Z (F6 am Zeilenanfang), 5 (F5 nach
; langer Zeile), A (Diskette A: mit 1 KB frei). Arbeitet in C:\O.
        cpu 8086
        org 100h
        jmp start
%macro T 2
        mov dx, %%t
        mov ah, 9
        int 21h
        call %2
        call say
        jmp %%e
%%t:    db %1, ': $'
%%e:
%endmacro
tzj:    jmp tz
start:  cld
        mov ah, 4Ah
        push cs
        pop es
        mov bx, 1000h
        int 21h
        mov sp, 0FFF0h
        mov al, [82h]
        cmp al, 'z'
        je tzj
        cmp al, 'Z'
        je tzj
        cmp al, 'a'
        jne .na
        jmp ta
.na:
        cmp al, '5'
        jne .n5
        jmp t5
.n5:
        mov ah, 48h
        mov bx, 1000h
        int 21h
        mov [seg2], ax
        T 'FCB 27h, 65535 Saetze', fcb27
        T 'FCB 28h, 65535 Saetze', fcb28
        T 'CHDIR ueber 66 Zeichen', chd
        T 'zehn Sperren', lck
        T 'Umbenennen beim Suchen', ren
        T 'lange Namen, Muster "*."', lfn
        T '67h gibt alte Tabelle frei', h67
ende0:  mov ax, 4C00h
        int 21h
ta:     T 'FCB 28h, Diskette voll', voll
        jmp ende0
tz:     T 'F6 am Zeilenanfang', rdz
        jmp ende0
t5:     T 'F5 nach langer Zeile', rd5
        jmp ende0
say:    mov dx, ok
        jnc .o
        mov dx, fe
.o:     mov ah, 9
        int 21h
        ret
ok:     db 'ok', 13, 10, '$'
fe:     db 'FEHLER', 13, 10, '$'
; ---- Datei mit 1000 Byte, lesen mit Satzlaenge 1 und CX = FFFFh
fcb27:  mov dx, odir
        mov ah, 3Bh
        int 21h
        mov dx, fdat
        call mk
        mov ah, 40h
        mov cx, 1000
        mov dx, start
        int 21h
        mov ah, 3Eh
        int 21h
        mov ah, 0Fh
        mov dx, fcb
        int 21h
        or al, al
        jnz bad
        mov word [fcb+0Eh], 1
        mov word [fcb+21h], 0
        mov word [fcb+23h], 0
        push ds
        mov ds, [seg2]
        xor dx, dx
        mov ah, 1Ah
        int 21h
        pop ds
        mov ah, 27h
        mov cx, 0FFFFh
        mov dx, fcb
        int 21h
        push cx
        push ax
        mov ah, 10h
        mov dx, fcb
        int 21h
        pop ax
        pop cx
        cmp cx, 1000
        jne bad
        cmp al, 1
        jne bad
        mov es, [seg2]
        xor di, di
        mov si, start
        mov cx, 500
        repe cmpsw
        jne bad
good:   clc
        ret
bad:    stc
        ret
; Schreiben: DTA bei Offset 8000h, 65535 Saetze -> 32768, AL = 2
fcb28:  mov ah, 16h
        mov dx, fcb
        int 21h
        or al, al
        jnz bad
        mov word [fcb+0Eh], 1
        mov word [fcb+21h], 0
        mov word [fcb+23h], 0
        push ds
        mov ds, [seg2]
        mov dx, 8000h
        mov ah, 1Ah
        int 21h
        pop ds
        mov ah, 28h
        mov cx, 0FFFFh
        mov dx, fcb
        int 21h
        push cx
        push ax
        mov ah, 10h
        mov dx, fcb
        int 21h
        pop ax
        pop cx
        cmp cx, 8000h
        jne bad
        cmp al, 2
        jne bad
        jmp good
; ---- sieben Ebenen zu 8 Zeichen, eine zu 6: Pfad 72 Zeichen
chd:    mov cx, 7
        mov di, lng + 2
.m:     add di, 9
        mov byte [di], 0
        push cx
        push di
        mov ah, 39h
        mov dx, lng
        int 21h
        pop di
        pop cx
        mov byte [di], '\'
        loop .m
        mov byte [di+7], 0              ; letzte Ebene 6 Zeichen: 72
        mov ah, 39h
        mov dx, lng
        int 21h
        mov ah, 3Bh
        mov dx, lng
        int 21h
        pushf
        mov ah, 47h
        mov dl, 0
        mov si, buf
        int 21h
        mov dx, roots
        mov ah, 3Bh
        int 21h
        popf
        jc good                         ; abgelehnt wie MS-DOS
        mov si, buf                     ; sonst muss 47h den ganzen kennen
        xor cx, cx
.l:     lodsb
        inc cx
        or al, al
        jnz .l
        cmp cx, 70
        jb bad
        jmp good
; ---- zehn Bereiche sperren und freigeben
lck:    mov dx, fdat
        call mk
        mov si, 0
.l:     mov ax, 5C00h
        call reg
        jc .x
        inc si
        cmp si, 10
        jb .l
        mov si, 0
.u:     mov ax, 5C01h
        call reg
        jc .x
        inc si
        cmp si, 10
        jb .u
        clc
.x:     pushf
        mov ah, 3Eh
        int 21h
        popf
        ret
reg:    push si
        xor cx, cx
        mov dx, si
        mov cl, 4
        shl dx, cl
        xor cx, cx
        xor si, si
        mov di, 8
        int 21h
        pop si
        ret
; ---- vier Dateien, jede beim Suchen umbenennen: genau vier Treffer
ren:    mov ah, 39h
        mov dx, rdir
        int 21h
        mov dx, buf
        mov ah, 1Ah
        int 21h
.d:     mov ah, 4Eh                     ; leeren
        mov cx, 0
        mov dx, rpat
        int 21h
        jc .c
        mov si, buf + 1Eh
        mov di, rnam
        call cpy
        mov ah, 41h
        mov dx, rful
        int 21h
        jmp .d
.c:     mov byte [rnam+1], 0
        mov byte [rnam], 'A'
.c1:    mov dx, rful
        call mk
        mov ah, 3Eh
        int 21h
        inc byte [rnam]
        cmp byte [rnam], 'E'
        jb .c1
        mov word [cnt], 0
        mov ah, 4Eh
        mov cx, 0
        mov dx, rpat
        int 21h
        jc bad
.n:     inc word [cnt]
        cmp word [cnt], 20
        jae .e
        mov si, buf + 1Eh
        mov di, rnam
        call cpy
        mov si, buf + 1Eh
        mov di, rna2 + 1
        call cpy
        mov byte [rna2], 'X'
        mov byte [rna2 + 8], 0
        push ds
        pop es
        mov dx, rful
        mov di, rfu2
        mov ah, 56h
        int 21h
        mov ah, 4Fh
        int 21h
        jnc .n
.e:     cmp word [cnt], 4
        jne .b
        jmp good
.b:     jmp bad
; ---- 714Eh: "*." nur Namen ohne Endung (OHNE, nicht MIT.TXT)
lfn:    mov ah, 39h
        mov dx, ldir
        int 21h
        mov dx, lf1
        call mk
        mov ah, 3Eh
        int 21h
        mov dx, lf2
        call mk
        mov ah, 3Eh
        int 21h
        push ds
        pop es
        mov word [cnt], 0
        mov ax, 714Eh
        xor cx, cx
        mov si, 1
        mov dx, lpat
        mov di, big
        stc
        int 21h
        jc .e
        mov bx, ax
.n:     inc word [cnt]
        mov ax, 714Fh
        mov si, 1
        mov di, big
        int 21h
        jnc .n
        mov ax, 71A1h
        int 21h
.e:     cmp word [cnt], 1
        jne .b
        jmp good
.b:     jmp bad
; ---- A: hat 1 KB frei: 28h mit 5000 Saetzen muss es melden
voll:   mov byte [fcb], 1
        mov ah, 16h
        mov dx, fcb
        int 21h
        or al, al
        jnz .b
        mov word [fcb+0Eh], 1
        mov word [fcb+21h], 0
        mov word [fcb+23h], 0
        mov dx, start
        mov ah, 1Ah
        int 21h
        mov ah, 28h
        mov cx, 5000
        mov dx, fcb
        int 21h
        push ax
        mov ah, 10h
        mov dx, fcb
        int 21h
        pop ax
        cmp al, 1
        jne .b
        jmp good
.b:     jmp bad
; ---- freier Speicher vor und nach 67h 60 / 90 / 20
h67:    mov ah, 49h
        mov es, [seg2]
        int 21h
        call fr
        push ax
        mov ah, 67h
        mov bx, 60
        int 21h
        mov ah, 67h
        mov bx, 1000
        int 21h
        mov ah, 67h
        mov bx, 2000
        int 21h
        mov ah, 67h
        mov bx, 20
        int 21h
        call fr
        pop bx
        cmp ax, bx
        jne .b
        jmp good
.b:     jmp bad
fr:     mov ah, 48h
        mov bx, 0FFFFh
        int 21h
        mov ax, bx
        ret
; ---- Tasten
rdz:    mov ah, 3Fh
        xor bx, bx
        mov cx, 100
        mov dx, buf
        int 21h
        jc .r
        cmp ax, 1
        cmc
.r:     ret
rd5:    mov byte [buf], 255             ; 240 Zeichen, F5, dann "ok"
        mov byte [buf+1], 0
        mov ah, 0Ah
        mov dx, buf
        int 21h
        cmp byte [buf+1], 2
        jne .b
        cmp word [buf+2], 'ok'
        jne .b
        jmp good
.b:     jmp bad
mk:     mov ah, 3Ch
        xor cx, cx
        int 21h
        mov bx, ax
        ret
cpy:    lodsb
        mov [di], al
        inc di
        or al, al
        jnz cpy
        ret
fdat:   db 'C:\O\FCBTEST.DAT', 0
ldir:   db 'C:\O\LFN', 0
lf1:    db 'C:\O\LFN\OHNE', 0
lf2:    db 'C:\O\LFN\MIT.TXT', 0
lpat:   db 'C:\O\LFN\*.', 0
rdir:   db 'C:\O\REN', 0
rpat:   db 'C:\O\REN\*.*', 0
rful:   db 'C:\O\REN\'
rnam:   times 14 db 0
rfu2:   db 'C:\O\REN\'
rna2:   times 24 db 0
odir:   db 'C:\O', 0
roots:  db 'C:\', 0
lng:    db 'C:'
        times 7 db '\DDDDDDDD'
        db '\DDDDDD', 0, 0
fcb:    db 3, 'FCBTEST DAT'
        times 40 db 0
cnt     dw 0
seg2    dw 0
buf:    times 300 db 0
big     equ buf + 300
