/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * codblk.h - Dekoderblock (*.COD, codec/codec.h) aus einem 16-Bit-Programm
 * (6.9, docs/CODEC.md). Seit 6.10 mehrere Bloecke zugleich (struct cb_ctx).
 *
 * Fenster (SEG_W32WIN): 0 frei, ab 10000h der Block samt Variablen (bis
 * 4 MB), dahinter je 64 KB Stapel, Eingabe und Ton, dann der Arbeitsspeicher,
 * im letzten Platz der Auftrag. Belegt wird nur, was der Block verlangt, vom
 * Arbeitsspeicher nur, was er anfasst.
 */
#ifndef CODBLK_H
#define CODBLK_H
#include "../codec/codec.h"

#define CB_INLEN    0x7000              /* Eingabepuffer mindestens          */

/* Ein geladener Block. Jeder hat Fenster und Stapel fuer sich: verschiedene
   Bloecke duerfen in verschiedenen Threads zugleich laufen, derselbe nur in
   einem. Die ersten Felder kennt codthk.asm */
struct cb_ctx {
    unsigned      csel, dsel;           /* Fenster: Code, Daten; 0 = leer    */
    unsigned long entry, esp, arg;
    struct codec_req __far *req;        /* Auftrag, bei CF_VIDEO struct
                                           codec_vreq                        */
    unsigned      insel, pcmsel;        /* 16-Bit-Selektoren: Eingabe, Ton   */
    unsigned long in, pcm;              /* dieselben Stellen im Fenster      */
    unsigned      inlen;                /* Eingabepuffer (dahinter CODEC_PAD) */
    unsigned long work;
    unsigned long pix;                  /* vor cbx_load: Bildpunkte, fuer einen
                                           Kopf mit wpix; 0 = unbekannt      */
    unsigned long wlen;                 /* so gross wurde work               */
    unsigned char sse;                  /* der Kernel sichert XMM (CV_SSE)   */
    struct codec_head head;
#ifdef FAPI32                           /* 7.x, kernel7/fapi/media.c         */
    unsigned long base;                 /* Anfang des Fensters               */
    struct codec_vreq room;             /* hier liegt der Auftrag            */
#endif
};
/* Block laden; die Eingabe steht dann schon bereit (Angaben fuer CX_OPEN).
   Laden und Schliessen nur in einem Thread des Programms */
unsigned cbx_load(struct cb_ctx *c, const char *file);
/* Strom beginnen: opt = CO_*, format = CODEC_ID, off/len = Angaben des
   Behaelters in der Eingabe */
unsigned cbx_start(struct cb_ctx *c, unsigned opt, unsigned long format, unsigned long rate,
                   unsigned chans, unsigned off, unsigned len);
#define CB_OK       0
#define CB_NOFILE   1
#define CB_BAD      2                   /* kein Block dieser Fassung         */
#define CB_NOFPU    3
#define CB_NOMEM    4
#define CB_NOCPU    6
#define CB_FORMAT   5                   /* der Block nimmt den Strom nicht an */
void cbx_close(struct cb_ctx *c);
int  cbx_run(struct cb_ctx *c, unsigned fn);    /* req ist gefuellt -> CR_*   */

/* Programme mit einem Block zur Zeit */
extern struct cb_ctx cb_cur;
#define cb_head     cb_cur.head
#define cb_req      cb_cur.req
#define cb_insel    cb_cur.insel
#define cb_pcmsel   cb_cur.pcmsel
#define cb_in       cb_cur.in
#define cb_pcm      cb_cur.pcm
#define cb_inlen    cb_cur.inlen
#define cb_load(f)  cbx_load(&cb_cur, (f))
#define cb_start(o, f, r, c, p, l) cbx_start(&cb_cur, (o), (f), (r), (c), (p), (l))
#define cb_close()  cbx_close(&cb_cur)
#define cb_run(fn)  cbx_run(&cb_cur, (fn))

#ifdef CB_MULTI                         /* mehrere im Wechsel (MSACM.DLL)    */
void cb_get(struct cb_ctx *c);          /* diesen Block sichern              */
void cb_set(const struct cb_ctx *c);    /* und wieder einsetzen; 0: keiner   */
#endif

#ifdef FAPI32
/* flache Adresse, wie der Block sie sieht */
#define cbx_ptr(c, p) ((unsigned long)(p) - (c)->base)
#else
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
#endif
