/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * avblk.c - Huelle um libavcodec (FFmpeg) als Dekoderblock (codec.h),
 * docs/CODEC-AV.md. AAC, ALAC, FLAC, Vorbis, Opus, WMA 1 und 2,
 * AC-3.
 *
 * libavcodec haelt Tabellen und Zustand in Variablen: Der Block hat deshalb
 * beschreibbare Daten und kann genau einen Strom (CF_ONE).
 */
#include <stddef.h>
#include "libavcodec/avcodec.h"
#include "libavcodec/codec_internal.h"
#include "libavcodec/internal.h"
#include "libavutil/channel_layout.h"
#include "libavutil/mem.h"
#include "libavutil/opt.h"
#ifndef NOAC3
#include "libavcodec/ac3dec.h"
#endif
#include "../codec.h"
#include "../pcmout.h"

extern const FFCodec ff_aac_decoder, ff_aac_fixed_decoder, ff_alac_decoder,
                     ff_flac_decoder, ff_vorbis_decoder, ff_opus_decoder,
                     ff_wmav1_decoder, ff_wmav2_decoder, ff_ac3_decoder;
void heap_init(void *p, unsigned n);
unsigned heap_peak(void);
void tab_init(int art);                 /* avtab.c                           */

#define OUTMAX 4608u                    /* wie MP3: 26 ms bei 44,1 kHz       */

static AVCodecContext *cx;
static AVFrame *fr;
static AVPacket *pk;
static void *jb[5];                      /* abort()                           */
static int pos;                         /* so weit ist fr ausgegeben, -1 leer */
static int strm;                        /* Strom statt Paketen: FLAC, WMA, AC-3 */
static int skip;                        /* Opus, WMA: Vorlauf wegwerfen       */
static int tail;                        /* WMA: letzter Rahmen ist geholt     */
static struct pcmout po;
static int po_ch, po_rate;              /* dafuer eingerichtet, 0 = nicht     */

static unsigned le2(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8; }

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
#ifndef NOOPUS
    case CODEC_ID('o','p','u','s'): c = &ff_opus_decoder; break;
#endif
#ifndef NOWMAV1
    case CODEC_ID('w','m','a','1'): c = &ff_wmav1_decoder; break;
#endif
#ifndef NOWMAV2
    case CODEC_ID('w','m','a','2'): c = &ff_wmav2_decoder; break;
#endif
#ifndef NOAC3
    case CODEC_ID('a','c','3',' '): c = &ff_ac3_decoder; break;
#endif
    default: return CR_BAD;
    }
    po_ch = skip = tail = 0;
    strm = r->format == CODEC_ID('f','l','a','c') || r->format == CODEC_ID('a','c','3',' ');
    if (!(cx = avcodec_alloc_context3(&c->p)) || !(fr = av_frame_alloc()) ||
        !(pk = av_packet_alloc()))
        return CR_BAD;
    tab_init(c->p.id == AV_CODEC_ID_AAC ? 3 : c->p.id == AV_CODEC_ID_VORBIS ? 4 :
             c->p.id == AV_CODEC_ID_WMAV1 || c->p.id == AV_CODEC_ID_WMAV2 ? 1 : 0);
    cx->thread_count = 1;
    cx->max_samples = 65536;            /* avstub.c: keine Vorgaben           */
    if (r->rate)
        cx->sample_rate = (int)r->rate;
    if (r->chans)
        av_channel_layout_default(&cx->ch_layout, (int)r->chans);
#ifndef NOWMAV2
    if ((r->format & 0xFFFFFF) == (CODEC_ID('w','m','a',' ') & 0xFFFFFF)) {
        const unsigned char *f = r->in; /* WAVEFORMATEX, Zusatz ab 18        */
        strm = 1;
        if (r->inlen < 18)
            return CR_BAD;
        cx->bit_rate = (long long)(le2(f + 8) | le2(f + 10) << 16) * 8;
        cx->block_align = (int)le2(f + 12);
        if (!cx->block_align || cx->bit_rate <= 0 || cx->bit_rate > 2000000 ||
            cx->sample_rate < 1000)
            return CR_BAD;
        r->in += 18;
        r->inlen -= 18;
    }
#endif
#ifndef NOAC3
    if (r->format == CODEC_ID('a','c','3',' ')) {
        AC3DecodeContext *a = cx->priv_data;    /* Vorgaben: avstub.c        */
        /* gleich beim Dekodieren auf Stereo mischen: nur zwei Kanaele zu
           rechnen, mit den Pegeln aus dem Strom */
        av_channel_layout_default(&a->downmix_layout, 2);
        a->drc_scale = 1.0f;
        a->preferred_stereo_downmix = -1;
        a->ltrt_center_mix_level = a->ltrt_surround_mix_level = -1.0f;
        a->loro_center_mix_level = a->loro_surround_mix_level = -1.0f;
        r->inlen = 0;                   /* WAVEFORMATEX nicht gebraucht      */
    }
#endif
    if (r->inlen) {
        if (!(cx->extradata = av_mallocz(r->inlen + AV_INPUT_BUFFER_PADDING_SIZE)))
            return CR_BAD;
        __builtin_memcpy(cx->extradata, r->in, r->inlen);
        cx->extradata_size = (int)r->inlen;
    }
#ifndef NOOPUS
    if (r->format == CODEC_ID('o','p','u','s')) {
        const AVOption *o = c->p.priv_class->option;
        *(int *)((char *)cx->priv_data + o->offset) = 1;    /* avstub.c      */
        if (r->inlen >= 12)
            skip = (int)le2(r->in + 10);
    }
#endif
    if (avcodec_open2(cx, &c->p, NULL) < 0)
        return CR_BAD;
    if (cx->block_align)
        skip = cx->internal->skip_samples;
    return CR_OK;
}

static short clip(int v)
{
    return (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

/* dasselbe ueber pcmout.h: mehr als zwei Kanaele, ueber 48 kHz */
static void emit_mix(struct codec_req *r)
{
    int ch = fr->ch_layout.nb_channels, k, c, x[PO_CH];
    int fmt = av_get_packed_sample_fmt(fr->format), pl = av_sample_fmt_is_planar(fr->format);
    short *o = (short *)r->out, *e = (short *)(r->out + OUTMAX) - 1;
    if (ch != po_ch || cx->sample_rate != po_rate) {
        po_ch = 0;
        if (!po_init(&po, (unsigned)ch, fr->ch_layout.order == AV_CHANNEL_ORDER_NATIVE ?
                     (unsigned)fr->ch_layout.u.mask : 0, (unsigned)cx->sample_rate)) {
            r->errors++;
            av_frame_unref(fr);
            pos = -1;
            return;
        }
        po_ch = ch;
        po_rate = cx->sample_rate;
    }
    for (k = pos; k < fr->nb_samples && o < e; k++) {
        for (c = 0; c < ch; c++) {
            const void *d = fr->extended_data[pl ? c : 0];
            int i = pl ? k : k * ch + c, v;
            if (fmt == AV_SAMPLE_FMT_S16)
                v = ((const short *)d)[i] << 4;
            else if (fmt == AV_SAMPLE_FMT_S32)
                v = ((const int *)d)[i] >> 12;
            else {
                float f = ((const float *)d)[i] * 524288.0f;
                __asm__("fistpl %0" : "=m"(v) : "t"(f) : "st");
                v = PO_CLIP(v);
            }
            x[c] = v;
        }
        o += po_put(&po, x, o);
    }
    pos = k;
    if (pos >= fr->nb_samples) {
        av_frame_unref(fr);
        pos = -1;
    }
    r->made = (cod_u32)((unsigned char *)o - r->out);
    r->rate = (cod_u32)cx->sample_rate >> po.half;
    r->chans = po.ch;
    r->bitrate = (cod_u32)cx->bit_rate;
}

/* ein Stueck aus fr nach out */
static void emit(struct codec_req *r)
{
    int ch = fr->ch_layout.nb_channels > 1 ? 2 : 1, n = fr->nb_samples - pos, k, c;
    int max = (int)(OUTMAX / 2 / (unsigned)ch);
    short *o = (short *)r->out;
    if (ch != fr->ch_layout.nb_channels || cx->sample_rate > 48000) {
        emit_mix(r);
        return;
    }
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
        /* Opus: der Leser springt mit Vorlauf */
        skip = cx->block_align ? cx->internal->skip_samples : 0;
        tail = 0;
        if (po_ch)
            po_flush(&po);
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
    if (!r->inlen && !cx->block_align)
        return r->opt & CD_LAST ? CR_END : CR_MORE;
    if (cx->block_align && r->inlen < (unsigned)cx->block_align) {
        if (!(r->opt & CD_LAST))
            return CR_MORE;
        r->used = r->inlen;
        pk->data = NULL;
        pk->size = 0;
        if (tail || ffcodec(cx->codec)->cb.decode(cx, fr, &got, pk) < 0 || !got)
            return CR_END;
        tail = 1;
        pos = skip < fr->nb_samples ? skip : fr->nb_samples;
        skip -= pos;
        emit(r);
        return CR_OK;
    }
    pk->data = r->in;
    pk->size = (int)r->inlen;
    n = ffcodec(cx->codec)->cb.decode(cx, fr, &got, pk);
    if (n < 0) {
        r->errors++;
        av_frame_unref(fr);
        r->used = cx->block_align ? (cod_u32)cx->block_align : strm ? 1 : r->inlen;
        return CR_OK;
    }
    r->used = cx->block_align ? (cod_u32)cx->block_align : strm ? (cod_u32)n : r->inlen;
    if (got && fr->nb_samples > 0) {
        pos = skip < fr->nb_samples ? skip : fr->nb_samples;
        skip -= pos;
        emit(r);
    }
    return CR_OK;
}
