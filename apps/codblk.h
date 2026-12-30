/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * codblk.h - Dekoderblock (*.COD, codec/codec.h) aus einem 16-Bit-Programm
 * (6.9, docs/CODEC.md). Ein Block je Programm.
 *
 * Fenster (SEG_W32WIN): 0 frei, 10000h Block (bis 256 KB), dahinter je
 * 64 KB Stapel, Eingabe und Ton, dann der Arbeitsspeicher, im letzten
 * Platz der Auftrag. Belegt wird nur, was der Block verlangt.
 */
#ifndef CODBLK_H
#define CODBLK_H
#include "../codec/codec.h"

#define CB_STACK    0x050000UL
#define CB_IN       0x060000UL
#define CB_PCM      0x070000UL
#define CB_WORK     0x080000UL
#define CB_INLEN    0x7000              /* Eingabepuffer (dahinter CODEC_PAD) */

extern struct codec_head cb_head;       /* nach cb_open                      */
extern struct codec_req __far *cb_req;
extern unsigned cb_insel, cb_pcmsel;    /* 16-Bit-Selektoren auf CB_IN, CB_PCM */

/* Block laden und Strom beginnen (opt = CO_*) */
unsigned cb_open(const char *file, unsigned opt);
#define CB_OK       0
#define CB_NOFILE   1
#define CB_BAD      2                   /* kein Block dieser Fassung         */
#define CB_NOFPU    3
#define CB_NOMEM    4
void cb_close(void);
int  cb_run(unsigned fn);               /* cb_req ist gefuellt -> CR_*       */

/* FAPI-Aufruf mit DS = sel (Lesen und Ton direkt im Fenster) */
unsigned fapi_far(unsigned fn, unsigned sel, unsigned a1, unsigned a2, unsigned a3);
#pragma aux fapi_far = \
    0x1E                        /* push ds                       */ \
    0xFF 0x36 0x04 0x00         /* push word [4] (Gate: Segment) */ \
    0xFF 0x36 0x02 0x00         /* push word [2] (Gate: Offset)  */ \
    0x8E 0xDE                   /* mov ds, si                    */ \
    0x89 0xE6                   /* mov si, sp                    */ \
    0x36 0xFF 0x1C              /* call far ss:[si]              */ \
    0x83 0xC4 0x04              /* add sp, 4                     */ \
    0x1F                        /* pop ds                        */ \
    __parm [__ax] [__si] [__bx] [__cx] [__dx] \
    __value [__ax] \
    __modify [__bx __cx __dx __si];
#endif
