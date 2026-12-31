/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * mpeg1.c - Bilddekoder MPEG1.COD (codec/codec.h 1.3, docs/MEDIEN.md).
 * Den Bildkern stellt pl_mpeg (Dominic Szablewski, MIT, rmagic/pl_mpeg.h);
 * hier liegen Eingabe, Bildgrenzen, Bildnummern, Timecode, Auslassen und
 * Springen. Keine beschreibbaren Variablen, alles in struct st.
 */
#include "../codec.h"
#include "../codlib.h"
#include "../mpvtime.h"
#include "../timecode.h"
#include "../vidout.h"

#ifdef __WATCOMC__
typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned uint32_t;
typedef __int64 int64_t;
typedef unsigned __int64 uint64_t;
#define _STDINT_H_INCLUDED
#ifndef NULL
#define NULL ((void *)0)
#endif
int abs(int);
#pragma intrinsic(abs)
#else
#include <stdint.h>
#include <stdlib.h>
#endif

#define MAXMB   1620                    /* 720 x 576                         */
#define ESLEN   0x80000
#define NMARK   64
#define PLM_MAXMB MAXMB
#define PLM_VIDEO_ONLY
#define PLM_NO_STDIO
#define PLM_MALLOC(n)       NULL        /* wird nie gerufen                  */
#define PLM_FREE(p)         ((void)(p))
#define PLM_REALLOC(p, n)   NULL
#define PLM_VIDEO_MEM(v, n) frames_of(v)
#ifdef VO_MMX
#include "../sidct.h"
#define PLM_MMX                         /* bldmmx.asm, wo der Prozessor es kann */
#endif
#define PL_MPEG_IMPLEMENTATION
static uint8_t *frames_of(void *v);
#include "../../rmagic/pl_mpeg.h"

struct pic {
    unsigned n, type, tc, tcf;
};
struct mark {
    unsigned at, flags, n;
};
struct st {
    plm_video_t   v;                    /* muss vorn stehen (PLM_VIDEO_MEM)  */
    plm_buffer_t  b;
    struct mpvt   t;
    struct pic    back, out;            /* juengstes Bezugsbild; geliefertes */
    plm_frame_t   show;
    unsigned      have;                 /* show gilt                         */
    unsigned      pend;                 /* back ist noch nicht gezeigt       */
    unsigned      refs, closed, next;   /* Bezugsbilder; naechste Nummer     */
    unsigned      len, pos, scan, cur;  /* Fuellstand, Anfang, bis dahin durchsucht,
                                           Bildkopf (~0 = noch keiner)       */
    unsigned      last;
    unsigned      gtc, gtcf;
    unsigned      serial, errors;
    unsigned      anum, aden, code;
    unsigned      nmark;
    struct mark   m[NMARK];
    struct vidout vo;
    unsigned char es[ESLEN + CODEC_PAD];
    unsigned      align[4];
    unsigned char frames[MAXMB * 384 * 3 + 4096];
};

static uint8_t *frames_of(void *v)
{
    return ((struct st *)v)->frames;
}

static void flush(struct st *s)
{
    s->len = s->pos = s->scan = s->nmark = s->last = 0;
    s->cur = ~0u;
    s->refs = s->pend = s->closed = s->gtcf = 0;
    mpv_reset(&s->t, 0);
}

/* Platz schaffen: Verbrauchtes vorn weg */
static void shift(struct st *s)
{
    unsigned i, k = s->pos;
    if (!k)
        return;
    memmove(s->es, s->es + k, s->len - k);
    s->len -= k;
    s->scan -= k;
    if (s->cur != ~0u)
        s->cur -= k;
    s->pos = 0;
    for (i = 0; i < s->nmark; i++)
        s->m[i].at = s->m[i].at > k ? s->m[i].at - k : 0;
}

static void feed(struct st *s, struct codec_vreq *q)
{
    unsigned n = q->inlen;
    q->used = 0;
    if (n > ESLEN - s->len)
        shift(s);
    if (n > ESLEN - s->len)
        n = ESLEN - s->len;
    if (!n && q->inlen)
        return;
    if (q->opt & CP_PTS && n) {
        if (s->nmark == NMARK) {        /* aelteste faellt weg               */
            memmove(s->m, s->m + 1, sizeof(s->m) - sizeof(s->m[0]));
            s->nmark--;
        }
        s->m[s->nmark].at = s->len;
        s->m[s->nmark].flags = q->opt;
        s->m[s->nmark++].n = q->pts.lo;
    }
    memcpy(s->es + s->len, q->in, n);
    s->len += n;
    q->used = n;
    if (q->opt & CP_LAST && n == q->inlen) {
        s->last = 1;
        memset(s->es + s->len, 0, CODEC_PAD);
    }
}

static void header(struct st *s, unsigned i, unsigned end)
{
    plm_video_t *v = &s->v;
    plm_frame_t a = v->frame_current, b = v->frame_forward, c = v->frame_backward;
    int w = v->mb_width, h = v->mb_height, had = v->has_sequence_header;
    if (end - i < 8)
        return;
    s->b.bit_index = i << 3;
    s->b.length = i + 8 + 128 + 4;      /* laenger ist kein Kopf; dahinter ist
                                           immer lesbarer Speicher           */
    v->has_sequence_header = 0;
    if (!plm_video_decode_sequence_header(v)) {
        s->errors++;
        v->mb_width = 0;
        s->refs = s->pend = 0;
        return;
    }
    s->code = s->es[i + 3] & 15;
    s->anum = 10000;
    s->aden = mpv_aspect(s->es[i + 3] >> 4);
    if (had && w == v->mb_width && h == v->mb_height) {
        v->frame_current = a;           /* wiederholter Kopf                 */
        v->frame_forward = b;
        v->frame_backward = c;
        v->frame_current.width = v->frame_forward.width = v->frame_backward.width = v->width;
        v->frame_current.height = v->frame_forward.height = v->frame_backward.height = v->height;
        return;
    }
    s->refs = s->pend = s->have = 0;
    memset(s->frames, 0x80, sizeof(s->frames));
}

/* Koepfe vor dem Bild */
static void heads(struct st *s, unsigned end)
{
    const unsigned char *p = s->es;
    unsigned i;
    for (i = s->pos; i + 8 <= end; i++) {
        if (p[i] || p[i + 1] || p[i + 2] != 1)
            continue;
        if (p[i + 3] == 0xB3)
            header(s, i + 4, end);
        else if (p[i + 3] == 0xB8) {
            mpv_gop(&s->t);
            s->gtc = (unsigned)(p[i + 4] >> 2 & 31) << 24 |
                     (unsigned)((p[i + 4] & 3) << 4 | p[i + 5] >> 4) << 16 |
                     (unsigned)((p[i + 5] & 7) << 3 | p[i + 6] >> 5) << 8 |
                     (unsigned)((p[i + 6] & 31) << 1 | p[i + 7] >> 7);
            s->gtcf = CTC_VALID | (p[i + 4] & 0x80 ? CTC_DROP : 0);
            s->closed = p[i + 7] >> 6 & 1;
        }
        i += 3;
    }
}

/* Ende des naechsten Bildes suchen: 1 = steht in *end */
static int unit(struct st *s, unsigned *end)
{
    const unsigned char *p = s->es;
    unsigned i = s->scan, n = s->len, c;
    while (i + 4 <= n) {
        if (p[i + 2] > 1)
            i += 3;
        else if (p[i] || p[i + 1] || p[i + 2] != 1)
            i++;
        else {
            c = p[i + 3];
            if (s->cur != ~0u && (c == 0 || c == 0xB3 || c == 0xB7 || c == 0xB8)) {
                *end = s->scan = i;
                return 1;
            }
            if (c == 0)
                s->cur = i;
            i += 4;
        }
    }
    s->scan = i;
    if (s->last || n - s->pos >= ESLEN) {
        *end = s->scan = n;
        if (s->cur != ~0u)
            return 1;
        s->pos = n;                     /* kein Bild darin                   */
    }
    return 0;
}

static void deliver(struct st *s, struct codec_vreq *q, const struct pic *c, const plm_frame_t *f)
{
    if (q->opt & CV_CATCH && (int)(c->n - q->pts.lo) < 0)
        return;
    s->out = *c;
    s->show = *f;
    s->have = 1;
    s->serial++;
    q->made = 1;
}

static unsigned decode(struct st *s, struct codec_vreq *q)
{
    plm_video_t *v = &s->v;
    struct pic c, was;
    unsigned end, i, k, tr, haspts = 0, n = 0, keep, pend;
    unsigned char *to;
    if (!unit(s, &end)) {
        if (!s->last)
            return CR_MORE;
        s->pos = s->scan = s->len;
        if (s->pend) {
            s->pend = 0;
            deliver(s, q, &s->back, &v->frame_backward);
            return CR_OK;
        }
        return CR_END;
    }
    heads(s, s->cur);
    k = s->cur;
    for (i = 0; i < s->nmark && s->m[i].at <= k; i++) {
        haspts = 1;
        n = s->m[i].n;
    }
    if (i) {
        s->nmark -= i;
        memmove(s->m, s->m + i, s->nmark * sizeof(s->m[0]));
    }
    s->cur = ~0u;
    s->pos = end;
    if (end - k < 8 || !v->has_sequence_header) {
        s->errors++;
        return CR_OK;
    }
    tr = (unsigned)s->es[k + 4] << 2 | s->es[k + 5] >> 6;
    c.type = s->es[k + 5] >> 3 & 7;
    c.n = mpv_pic(&s->t, tr, haspts, n);
    c.tcf = s->gtcf;
    c.tc = 0;
    if (c.tcf) {
        i = tc_base(mpv_fnum(s->code), mpv_fden(s->code));
        c.tc = tc_make(tc_count(s->gtc, c.tcf, i) + tr, c.tcf, i);
    }
    if (q->opt & CV_SKIPREF && c.type != CVT_I)
        s->refs = 0;
    switch (c.type) {
    case CVT_I:
        break;
    case CVT_P:
        if (!s->refs)
            return CR_OK;
        break;
    case CVT_B:
        keep = s->refs > 1 || (s->refs == 1 && s->closed);
        if (!keep || q->opt & CV_SKIPB ||
            (q->opt & CV_CATCH && (int)(c.n - q->pts.lo) < 0)) {
            if ((int)(c.n + 1 - s->next) > 0)
                s->next = c.n + 1;
            return CR_OK;
        }
        break;
    default:
        s->errors++;
        return CR_OK;
    }
    s->b.bit_index = (k + 4) << 3;
    s->b.length = end + 4;              /* mit dem naechsten Startcode, sonst fehlen
                                           die letzten kurzen Bloecke        */
    to = v->frame_current.y.data;
    v->macroblock_address = 0;
    plm_video_decode_picture(v);
    if (v->macroblock_address < v->mb_size - 1)
        s->errors++;
    if (c.type == CVT_B) {
        s->next = c.n + 1;
        deliver(s, q, &c, &v->frame_current);
        return CR_OK;
    }
    if (v->frame_backward.y.data != to)
        return CR_OK;                   /* Bildkopf unbrauchbar              */
    was = s->back;
    pend = s->pend;
    /* Kein B-Bild kann noch davor kommen? Dann gleich zeigen */
    i = s->refs ? c.n == s->next : tr == 0 || !s->closed;
    s->back = c;
    s->refs++;
    s->pend = 1;
    if (pend) {
        if ((int)(was.n + 1 - s->next) > 0)
            s->next = was.n + 1;
        deliver(s, q, &was, &v->frame_forward);
    } else if (i) {
        s->pend = 0;
        s->next = c.n + 1;
        deliver(s, q, &c, &v->frame_backward);
    } else if (s->refs == 1)
        s->next = c.n - tr;
    return CR_OK;
}

static void result(struct st *s, struct codec_vreq *q)
{
    q->errors = s->errors;
    q->width = s->v.has_sequence_header ? s->v.width : 0;
    q->height = s->v.has_sequence_header ? s->v.height : 0;
    q->anum = s->anum;
    q->aden = s->aden;
    q->serial = s->serial;
    q->plane[0] = 0;
    if (!s->have)
        return;
    q->width = s->show.width;
    q->height = s->show.height;
    q->type = s->out.type;
    q->pts.lo = s->out.n;
    q->pts.hi = 0;
    q->tcode = s->out.tc;
    q->tcflags = s->out.tcf;
    q->plane[0] = s->show.y.data;
    q->plane[1] = s->show.cb.data;
    q->plane[2] = s->show.cr.data;
    q->plane[3] = 0;
    q->pitch[0] = s->show.y.width;
    q->pitch[1] = q->pitch[2] = s->show.cb.width;
    q->pitch[3] = 0;
    q->layout = CVL_420;
    q->depth = 8;
    q->matrix = 1;
    q->range = 0;
}

unsigned codec_main(struct codec_vreq *q)
{
    struct st *s = (struct st *)q->work;
    struct cod_t64 want = q->pts;
    unsigned rc = CR_OK;
    if (q->size < sizeof(struct codec_vreq))
        return CR_BAD;
    q->made = q->used = 0;
    switch (q->fn) {
    case CX_VOPEN:
        memset(s, 0, sizeof(*s) - sizeof(s->frames) - sizeof(s->es));
        memset(s->es + ESLEN, 0, CODEC_PAD);
        s->v.buffer = &s->b;
#ifdef VO_MMX
        s->v.mmx = vo_cpu();
#endif
        s->b.bytes = s->es;
        s->b.capacity = ESLEN;
        s->v.start_code = -1;
        s->anum = s->aden = s->code = 1;
        flush(s);
        if (q->inlen >= 12 && q->inlen <= 4096) {       /* Kopf vom Behaelter */
            memcpy(s->es, q->in, q->inlen);
            memset(s->es + q->inlen, 0, 256);
            heads(s, q->inlen);
            flush(s);
        }
        break;
    case CX_VFEED:
        feed(s, q);
        return CR_OK;
    case CX_VDECODE:
        if (q->opt & CV_CATCH && q->pts.hi & 0x80000000UL)
            q->pts.lo = 0;
        rc = decode(s, q);
#ifdef VO_MMX
        if (s->v.mmx)
            vo_emms();
#endif
        break;
    case CX_VFLUSH:
        flush(s);
        break;
    case CX_VDRAW:
        result(s, q);
        return s->have ? vo_draw(&s->vo, q) : CR_BAD;
    default:
        return CR_BAD;
    }
    result(s, q);
    if (!q->made)
        q->pts = want;
    return rc;
}
