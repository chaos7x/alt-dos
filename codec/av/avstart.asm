; SPDX-License-Identifier: GPL-2.0-or-later
; Kopf und Einsprung des libavcodec-Blocks (struct codec_head, codec.h), fuer
; GCC/ELF. AV_WORK, AV_NAME, AV_FMTS, AV_MORE, AV_FLAGS setzt build-av.sh.
cpu 386
%define STACK 0x7000
section .head progbits alloc exec nowrite align=16
extern codec_main, _end
head:   db      "ATCD"
        dw      102h, headend - head
        dd      entry
        dd      AV_WORK, STACK, 4608, 0x5000
        dw      AV_FLAGS, 486
n1:     db      AV_NAME
        times   16 - ($ - n1) db 0
n2:     db      AV_FMTS
        times   24 - ($ - n2) db 0
        dd      _end - 0x10000
n3:     db      AV_MORE
        times   40 - ($ - n3) db 0
headend:
entry:  cld                             ; EAX = struct codec_req
        mov     edx, esp
        and     esp, -16                ; GCC verlangt 16 Byte
        sub     esp, 16
        push    edx
        push    AV_WORK
        push    eax
        mov     eax, [esp + 8]
        sub     esp, 0
        call    go
        mov     esp, [esp + 8]
        retf
go:     ; Rueckkehradresse, r, worksize liegen richtig fuer cdecl
        jmp     codec_main
