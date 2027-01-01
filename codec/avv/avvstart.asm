; SPDX-License-Identifier: GPL-2.0-or-later
; Kopf und Einsprung eines Bilddekoder-Blocks aus libavcodec (struct codec_head,
; codec.h), fuer GCC/ELF; mit AV_SND eines Tondekoders. AV_NAME, AV_FMTS, AV_MORE, AV_WPIX setzt build-avv.sh.
cpu 586
%define STACK 0xE000
section .head progbits alloc exec nowrite align=16
extern codec_main, _end
head:   db      "ATCD"
        dw      106h, headend - head
        dd      entry
%ifdef AV_SND
        dd      AV_WORK, STACK, 4608, 0x5000
        dw      13h, 686                ; CF_FPU, CF_PACKET, CF_ONE
%else
        dd      AV_WORK, STACK, 0, 0x1000
        dw      73h, 686                ; CF_FPU, CF_PACKET, CF_ONE, CF_VIDEO, CF_AHEAD
%endif
n1:     db      AV_NAME
        times   16 - ($ - n1) db 0
n2:     db      AV_FMTS
        times   24 - ($ - n2) db 0
        dd      _end - 0x10000
n3:     db      AV_MORE
        times   40 - ($ - n3) db 0
        dd      AV_WPIX
headend:
entry:  cld                             ; EAX = struct codec_vreq
        mov     edx, esp
        and     esp, -16                ; GCC und SSE verlangen 16 Byte
        sub     esp, 4
        push    edx
        push    AV_WORK                 ; nur der Ton fragt danach
        push    eax
        call    codec_main
        mov     esp, [esp + 8]
        retf
