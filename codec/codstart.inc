; SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
; Kopf und Einsprung eines Dekoderblocks (struct codec_head, codec/codec.h).
; Vorher setzen: CO_WORK, CO_STACK, CO_OUT, CO_IN, CO_FLAGS, CO_CPU, CO_NAME,
; CO_FMTS, wenn mehr Kennungen als 23 Zeichen: CO_MORE. Muss die erste Objektdatei des Linklaufs sein.
cpu 386
segment _TEXT public class=CODE use32 align=16
extern codec_main_
..start:
head:   db      "ATCD"
        dw      103h, headend - head
        dd      entry
        dd      CO_WORK, CO_STACK, CO_OUT, CO_IN
        dw      CO_FLAGS, CO_CPU
n1:     db      CO_NAME
        times   16 - ($ - n1) db 0
n2:     db      CO_FMTS
        times   24 - ($ - n2) db 0
        dd      0                       ; image: Laenge der Datei
%ifdef CO_MORE
n3:     db      CO_MORE
        times   40 - ($ - n3) db 0
%else
        times   40 db 0
%endif
headend:
entry:  cld
        call    codec_main_             ; EAX = struct codec_req
        retf
