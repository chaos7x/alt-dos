/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * avblk.c - Huelle um libavcodec (FFmpeg) als Dekoderblock (codec.h),
 * docs/CODEC-AV.md. AAC, ALAC, FLAC und Vorbis.
 *
 * libavcodec haelt Tabellen und Zustand in Variablen: Der Block hat deshalb
 * beschreibbare Daten und kann genau einen Strom (CF_ONE).
 */
#include <stddef.h>
#include "libavcodec/avcodec.h"
#include "libavcodec/codec_internal.h"
#include "libavutil/channel_layout.h"
#include "libavutil/mem.h"
#include "../codec.h"

extern const FFCodec ff_aac_decoder, ff_aac_fixed_decoder, ff_alac_decoder,
                     ff_flac_decoder, ff_vorbis_decoder;
void heap_init(void *p, unsigned n);
unsigned heap_peak(void);

#define OUTMAX 4608u                    /* wie MP3: 26 ms bei 44,1 kHz       */

static AVCodecContext *cx;
static AVFrame *fr;
static AVPacket *pk;
static void *jb[5];                      /* abort()                           */
static int pos;                         /* so weit ist fr ausgegeben, -1 leer */

static int start(struct codec_req *r, unsigned worksize)
{
    const FFCodec *c;
    heap_init(r->work, worksize);
    pos = -1;
    switch (r->format) {
#ifndef NOAAC
#ifdef AACFIX
    case CODEC_ID('a','a','c',' '): c = &ff_aac_fixed_decoder; break;
#else
    case CODEC_ID('a','a','c',' '): c = &ff_aac_decoder; break;
#endif
#endif
#ifndef NOALAC
    case CODEC_ID('a','l','a','c'): c = &ff_alac_decoder; break;
#endif
#ifndef NOFLAC
    case CODEC_ID('f','l','a','c'): c = &ff_flac_decoder; break;
#endif
#ifndef NOVORBIS
    case CODEC_ID('v','o','r','b'): c = &ff_vorbis_decoder; break;
#endif
    default: return CR_BAD;
    }
    if (!(cx = avcodec_alloc_context3(&c->p)) || !(fr = av_frame_alloc()) ||
        !(pk = av_packet_alloc()))
        return CR_BAD;
    cx->thread_count = 1;
    cx->max_samples = 65536;            /* avstub.c: keine Vorgaben           */
    if (r->rate)
        cx->sample_rate = (int)r->rate;
    if (r->chans)
        av_channel_layout_default(&cx->ch_layout, (int)r->chans);
    if (r->inlen) {
        if (!(cx->extradata = av_mallocz(r->inlen + AV_INPUT_BUFFER_PADDING_SIZE)))
            return CR_BAD;
        __builtin_memcpy(cx->extradata, r->in, r->inlen);
        cx->extradata_size = (int)r->inlen;
    }
    return avcodec_open2(cx, &c->p, NULL) < 0 ? CR_BAD : CR_OK;
}

static short clip(int v)
{
    return (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

/* ein Stueck aus fr nach out */
static void emit(struct codec_req *r)
{
    int ch = fr->ch_layout.nb_channels > 1 ? 2 : 1, n = fr->nb_samples - pos, k, c;
    int max = (int)(OUTMAX / 2 / (unsigned)ch);
    short *o = (short *)r->out;
    if (n > max)
        n = max;
    for (c = 0; c < ch; c++) {
        short *q = o + c;
        int pl = av_sample_fmt_is_planar(fr->format), st = pl ? 1 : fr->ch_layout.nb_channels;
        const void *d = fr->extended_data[pl ? c : 0];
        int i = pl ? pos : pos * st + c;
        switch (av_get_packed_sample_fmt(fr->format)) {
        case AV_SAMPLE_FMT_S16: {
            const short *s = (const short *)d + i;
            for (k = 0; k < n; k++, s += st, q += ch)
                *q = *s;
            break;
        }
        case AV_SAMPLE_FMT_S32: {
            const int *s = (const int *)d + i;
            for (k = 0; k < n; k++, s += st, q += ch)
                *q = (short)((*s >> 16) + ((*s >> 15) & (*s < 0x7FFF8000)));
            break;
        }
        default: {
            const float *s = (const float *)d + i;
            for (k = 0; k < n; k++, s += st, q += ch) {
                int v;
                float f = *s * 32768.0f;
                __asm__("fistpl %0" : "=m"(v) : "t"(f) : "st");
                *q = clip(v);
            }
        }
        }
    }
    pos += n;
    if (pos >= fr->nb_samples) {
        av_frame_unref(fr);
        pos = -1;
    }
    r->made = (cod_u32)(n * ch * 2);
    r->rate = (cod_u32)cx->sample_rate;
    r->chans = (cod_u32)ch;
    r->bitrate = (cod_u32)cx->bit_rate;
}

void abort(void)                        /* av_assert0: Strom aufgeben          */
{
    __builtin_longjmp(jb, 1);
}

int codec_main(struct codec_req *r, unsigned worksize)
{
    int got = 0, n;
    r->used = r->made = 0;
    if (__builtin_setjmp(jb))
        return CR_BAD;
    if (r->fn == CX_OPEN) {
        r->errors = 0;
        return start(r, worksize);
    }
    if (r->fn == CX_FLUSH) {
        avcodec_flush_buffers(cx);
        av_frame_unref(fr);
        pos = -1;
        return CR_OK;
    }
    if (r->fn == 99) {                  /* Pruefstand: Speicherbedarf        */
        r->made = heap_peak();
        return CR_OK;
    }
    if (r->fn != CX_DECODE)
        return CR_BAD;
    if (pos >= 0) {
        emit(r);
        return CR_OK;
    }
    if (!r->inlen)
        return r->opt & CD_LAST ? CR_END : CR_MORE;
    pk->data = r->in;
    pk->size = (int)r->inlen;
    n = ffcodec(cx->codec)->cb.decode(cx, fr, &got, pk);
    if (n < 0) {
        r->errors++;
        av_frame_unref(fr);
        r->used = r->format == CODEC_ID('f','l','a','c') ? 1 : r->inlen;
        return CR_OK;
    }
    r->used = r->format == CODEC_ID('f','l','a','c') ? (cod_u32)n : r->inlen;
    if (got && fr->nb_samples > 0) {
        pos = 0;
        emit(r);
    }
    return CR_OK;
}
