/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * sndblk.c - Huelle um die uebrigen Tondekoder von libavcodec (FFmpeg) als
 * Dekoderblock (codec.h), docs/CODEC-AVV.md. Die ueblichen (AAC, AC-3, FLAC,
 * Vorbis, Opus, WMA) stehen in codec/av/avblk.c; hier ist, was in Filmen sonst
 * noch vorkommt. Welche Dekoder ein Block enthaelt, sagt liste.h
 * (build-avv.sh).
 *
 * Was einen Parser hat (DTS, TrueHD, AAC aus dem Rundfunk ...), darf als Strom
 * kommen; bei Bloecken fester Laenge zaehlt nBlockAlign; alles andere ist ein
 * Paket je Aufruf.
 */
#include <stddef.h>
#include <string.h>
#include "libavcodec/avcodec.h"
#include "libavcodec/codec_internal.h"
#include "libavutil/channel_layout.h"
#include "libavutil/cpu.h"
#include "libavutil/mem.h"
#include "libavutil/opt.h"
#include "../codec.h"
#include "../pcmout.h"
#include "libavcodec/mpc.h"
#include "liste.h"

#define D(n, id, tag) extern const FFCodec ff_##n##_decoder;
DECS
#undef D
static const struct { const FFCodec *c; unsigned id; } decs[] = {
#define D(n, id, tag) { &ff_##n##_decoder, id },
DECS
#undef D
};
void heap_init(void *p, unsigned n);
unsigned heap_peak(void);

#define OUTMAX 4608u                    /* wie MP3: 26 ms bei 44,1 kHz       */

static AVCodecContext *cx;
static AVCodecParserContext *ps;
static AVFrame *fr;
static AVPacket *pk;
static void *jb[5];                     /* abort()                           */
static int pos;                         /* so weit ist fr ausgegeben, -1 leer */
static int blk;                         /* Bloecke zu block_align            */
static int stay;                        /* Parser nahm nichts                */
static unsigned char *wv;               /* WavPack mit Blockkoepfen          */
static unsigned wvn;
static unsigned char *big;              /* ein Paket in mehreren Stuecken    */
static unsigned bign, bigm;
static int eof;                         /* 1 = Rest im Parser geholt, 2 = Ende
                                           an den Dekoder                    */
static struct pcmout po;
/* Gesammelt wird bis OUTMAX: TrueHD hat 40 Werte je Rahmen, DTS 512; jedes
   Stueck einzeln kostet den Rufer mehrere Threadwechsel */
static short acc[OUTMAX / 2];
static unsigned accn, acc_rate, acc_ch; /* Worte, Format                     */
static int po_ch, po_rate;              /* dafuer eingerichtet, 0 = nicht     */

static unsigned le2(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8; }
static unsigned le4(const unsigned char *p) { return le2(p) | le2(p + 2) << 16; }

static void put4(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

/* Matroska speichert WavPack ohne die Blockkoepfe: wieder davorsetzen */
static int wvhead(struct codec_req *r)
{
    unsigned char *q = pk->data, *s = q + 4, *p;
    unsigned n = pk->size - 4, len, m = 0;
    if (pk->size < 12 || !memcmp(q, "wvpk", 4))
        return 0;
    while (n >= 8) {
        unsigned flags = le4(s), crc = le4(s + 4);
        s += 8; n -= 8;
        len = n;
        if ((flags & 0x1800) != 0x1800) {
            if (n < 4)
                return -1;
            len = le4(s);
            s += 4; n -= 4;
            if (len > n)
                return -1;
        }
        if (m + len + 32 + AV_INPUT_BUFFER_PADDING_SIZE > wvn) {
            if (!(p = av_realloc(wv, m + len + 0x4000)))
                return -1;
            wv = p;
            wvn = m + len + 0x4000;
        }
        p = wv + m;
        memset(p, 0, 32);
        memcpy(p, "wvpk", 4);
        put4(p + 4, len + 24);
        p[8] = cx->extradata_size > 1 ? cx->extradata[0] : 3;
        p[9] = cx->extradata_size > 1 ? cx->extradata[1] : 4;
        put4(p + 20, le4(q));
        put4(p + 24, flags);
        put4(p + 28, crc);
        memcpy(p + 32, s, len);
        m += len + 32;
        s += len; n -= len;
    }
    memset(wv + m, 0, AV_INPUT_BUFFER_PADDING_SIZE);
    pk->data = wv;
    pk->size = (int)m;
    return 0;
}
static int cpu_ok(void)                 /* gebaut fuer den i686: CMOV        */
{
    unsigned a, b, c, d;
    __asm__("pushfl; pop %0; mov %0,%1; xor $0x200000,%0; push %0; popfl; pushfl; pop %0;"
            "push %1; popfl" : "=&r"(a), "=&r"(b));
    if (!((a ^ b) & 0x200000))
        return 0;
    __asm__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(0));
    if (!a)
        return 0;
    __asm__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(1));
    return d >> 15 & 1;
}
static int start(struct codec_req *r, unsigned worksize)
{
    const FFCodec *c = NULL;
    const AVOption *o;
    unsigned i;
    if (!cpu_ok())
        return CR_BAD;
    heap_init(r->work, worksize);
    cx = NULL; ps = NULL; fr = NULL; pk = NULL;
    pos = -1;
    po_ch = eof = blk = stay = 0;
    wv = big = NULL;
    wvn = bign = bigm = 0;
    for (i = 0; i < sizeof(decs) / sizeof(decs[0]) && !c; i++)
        if (decs[i].id == r->format)
            c = decs[i].c;
    if (!c)
        return CR_BAD;
    /* der Auftrag sagt nicht, ob das System SSE sichert: ohne */
    av_force_cpu_flags(-1);
    av_force_cpu_flags(av_get_cpu_flags() & (AV_CPU_FLAG_MMX | AV_CPU_FLAG_CMOV));
    if (!(cx = avcodec_alloc_context3(&c->p)) || !(fr = av_frame_alloc()) ||
        !(pk = av_packet_alloc()))
        return CR_BAD;
    cx->thread_count = 1;
    cx->sample_rate = (int)r->rate;
    cx->pkt_timebase = (AVRational){ 1, r->rate ? (int)r->rate : 48000 };
    if (r->chans)
        av_channel_layout_default(&cx->ch_layout, (int)r->chans);
    /* WAVEFORMATEX (AVI, ASF, Matroska) davor? */
    if (r->inlen >= 16 && le2(r->in + 2) == r->chans && le4(r->in + 4) == r->rate) {
        cx->bit_rate = (long long)le4(r->in + 8) * 8;
        cx->block_align = (int)le2(r->in + 12);
        cx->bits_per_coded_sample = (int)le2(r->in + 14);
        i = r->inlen < 18 ? r->inlen : 18;
        r->in += i;
        r->inlen -= i;
        switch (c->p.id) {
        case AV_CODEC_ID_WMAPRO: case AV_CODEC_ID_WMALOSSLESS: case AV_CODEC_ID_WMAVOICE:
        case AV_CODEC_ID_ATRAC3: case AV_CODEC_ID_SIPR: case AV_CODEC_ID_COOK: case AV_CODEC_ID_IMC:
        case AV_CODEC_ID_IAC: case AV_CODEC_ID_METASOUND: case AV_CODEC_ID_GSM_MS: case AV_CODEC_ID_GSM:
        case AV_CODEC_ID_G723_1: case AV_CODEC_ID_RA_288: case AV_CODEC_ID_TRUESPEECH:
            blk = cx->block_align > 0;
        default:
            break;
        }
    } else if (c->p.id == AV_CODEC_ID_GSM_MS)
        cx->block_align = 65;
    if (c->p.id == AV_CODEC_ID_TTA && !r->inlen) {      /* Matroska laesst ihn weg */
        if (!(cx->extradata = av_mallocz(22 + AV_INPUT_BUFFER_PADDING_SIZE)))
            return CR_BAD;
        memcpy(cx->extradata, "TTA1\1", 5);
        cx->extradata[6] = (uint8_t)r->chans;
        cx->extradata[8] = (uint8_t)cx->bits_per_coded_sample;
        put4(cx->extradata + 10, r->rate);
        put4(cx->extradata + 14, 0x7FFFFFFF);
        cx->extradata_size = 22;
    }
    if (r->inlen) {
        if (!(cx->extradata = av_mallocz(r->inlen + AV_INPUT_BUFFER_PADDING_SIZE)))
            return CR_BAD;
        memcpy(cx->extradata, r->in, r->inlen);
        cx->extradata_size = (int)r->inlen;
    }
    /* gleich beim Dekodieren auf Stereo mischen: weniger zu rechnen, mit den
       Pegeln aus dem Strom (E-AC-3, DTS, TrueHD) */
    if (c->p.priv_class)
        for (o = c->p.priv_class->option; o && o->name; o++)
            if (!strcmp(o->name, "downmix") && o->type == AV_OPT_TYPE_CHLAYOUT)
                av_channel_layout_default((AVChannelLayout *)((char *)cx->priv_data + o->offset), 2);
    /* NULL: hat keinen; AAC aus MP4 und Matroska kommt in einzelnen Paketen */
    ps = r->format == CODEC_ID('a','a','c',' ') ? NULL : av_parser_init(c->p.id);
    if (avcodec_open2(cx, &c->p, NULL) < 0)
        return CR_BAD;
    return CR_OK;
}

static int deliver(struct codec_req *r)
{
    memcpy(r->out, acc, accn * 2);
    r->made = accn * 2;
    r->rate = acc_rate;
    r->chans = acc_ch;
    r->bitrate = (cod_u32)cx->bit_rate;
    accn = 0;
    return CR_OK;
}
/* aus fr nach acc; 1 = acc ist voll oder das Format wechselt */
static int emit(struct codec_req *r)
{
    int ch = fr->ch_layout.nb_channels, k, c, x[PO_CH], rate = fr->sample_rate ? fr->sample_rate : cx->sample_rate;
    int fmt = av_get_packed_sample_fmt(fr->format), pl = av_sample_fmt_is_planar(fr->format);
    short *o = acc + accn, *e = acc + OUTMAX / 2 - 1;
    if (ch != po_ch || rate != po_rate) {
        if (accn)
            return 1;
        po_ch = 0;
        if (rate < 1000 || !po_init(&po, (unsigned)ch, fr->ch_layout.order == AV_CHANNEL_ORDER_NATIVE ?
                                    (unsigned)fr->ch_layout.u.mask : 0, (unsigned)rate)) {
            r->errors++;
            av_frame_unref(fr);
            pos = -1;
            return 0;
        }
        po_ch = ch;
        po_rate = rate;
    }
    for (k = pos; k < fr->nb_samples && o < e; k++) {
        for (c = 0; c < ch; c++) {
            const void *d = fr->extended_data[pl ? c : 0];
            int i = pl ? k : k * ch + c, v;
            double f;
            switch (fmt) {
            case AV_SAMPLE_FMT_U8:  v = (((const unsigned char *)d)[i] - 128) * 4096; break;
            case AV_SAMPLE_FMT_S16: v = ((const short *)d)[i] * 16; break;
            case AV_SAMPLE_FMT_S32: v = ((const int *)d)[i] >> 12; break;
            default:
                f = (fmt == AV_SAMPLE_FMT_DBL ? ((const double *)d)[i] : ((const float *)d)[i]) * 524288.0;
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
    accn = (unsigned)(o - acc);
    acc_rate = (unsigned)rate >> po.half;
    acc_ch = po.ch;
    return o >= e;
}

void abort(void) { __builtin_longjmp(jb, 1); }          /* av_assert0        */

static int decode(struct codec_req *r)
{
    unsigned char *d;
    int n, len;
    for (;;) {
        if (pos < 0) {
            if (avcodec_receive_frame(cx, fr) < 0)
                break;
            if (fr->nb_samples <= 0 || fr->ch_layout.nb_channels <= 0) {
                av_frame_unref(fr);
                continue;
            }
            pos = 0;
        }
        if (emit(r))
            return deliver(r);
    }
    if (!r->inlen) {
        if (!(r->opt & CD_LAST))
            return CR_MORE;
        if (eof == 2)
            return accn ? deliver(r) : CR_END;
        if (ps && !eof) {
            eof = 1;
            av_parser_parse2(ps, cx, &d, &len, NULL, 0, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
            if (len > 0) {
                pk->data = d;
                pk->size = len;
                avcodec_send_packet(cx, pk);
                return CR_OK;
            }
        }
        eof = 2;
        pk->data = NULL;
        pk->size = 0;
        avcodec_send_packet(cx, pk);
        return CR_OK;
    }
    pk->data = r->in;
    pk->size = (int)r->inlen;
    if (ps) {
        n = av_parser_parse2(ps, cx, &d, &len, r->in, (int)r->inlen, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
        r->used = n > 0 ? (cod_u32)n : len > 0 || !stay++ ? 0 : r->inlen;
        if (n > 0 || len > 0)
            stay = 0;
        if (len <= 0)
            return CR_OK;
        pk->data = d;
        pk->size = len;
    } else if (blk) {
        if (r->inlen < (unsigned)cx->block_align) {
            if (!(r->opt & CD_LAST))
                return CR_MORE;
            r->used = r->inlen;
            return CR_OK;
        }
        r->used = (cod_u32)(pk->size = cx->block_align);
    } else
{
        r->used = r->inlen;
        if (r->opt & CD_PART || bign) {
            if (bign + r->inlen + AV_INPUT_BUFFER_PADDING_SIZE > bigm) {
                unsigned char *p = av_realloc(big, bign + r->inlen + 0x8000);
                if (!p) {
                    r->errors++;
                    bign = 0;
                    return CR_OK;
                }
                big = p;
                bigm = bign + r->inlen + 0x8000;
            }
            memcpy(big + bign, r->in, r->inlen);
            bign += r->inlen;
            if (r->opt & CD_PART)
                return CR_OK;
            memset(big + bign, 0, AV_INPUT_BUFFER_PADDING_SIZE);
            pk->data = big;
            pk->size = (int)bign;
            bign = 0;
        }
    }
    if (cx->codec_id == AV_CODEC_ID_WAVPACK && wvhead(r) < 0) {
        r->errors++;
        return CR_OK;
    }
    if (avcodec_send_packet(cx, pk) < 0)
        r->errors++;
    return CR_OK;
}
int codec_main(struct codec_req *r, unsigned worksize)
{
    static int dead = 1;
    int n;
    r->used = r->made = 0;
    if (__builtin_setjmp(jb)) {
        dead = 1;
        return CR_BAD;
    }
    if (r->fn == CX_OPEN) {
        r->errors = 0;
        n = start(r, worksize);
        dead = n != CR_OK;
        return n;
    }
    if (dead)
        return CR_BAD;
    switch (r->fn) {
    case CX_FLUSH:
        avcodec_flush_buffers(cx);
        /* er liesse 32 Rahmen aus, auch am Anfang; die liefert APEMPC.RDR mit */
        if (cx->codec_id == AV_CODEC_ID_MUSEPACK7)
            ((MPCContext *)cx->priv_data)->frames_to_skip = 0;
        if (ps) {                       /* (nie fuer "aac")                  */
            av_parser_close(ps);
            ps = av_parser_init(cx->codec_id);
        }
        av_frame_unref(fr);
        pos = -1;
        eof = 0;
        bign = 0;
        accn = 0;
        if (po_ch)
            po_flush(&po);
        return CR_OK;
    case CX_DECODE:
        n = decode(r);
        __asm__("emms");
        return n;
    case 99:                            /* Pruefstand: Speicherbedarf        */
        r->made = heap_peak();
        return CR_OK;
    }
    return CR_BAD;
}

/* DTS-HD Master Audio (XLL) bleibt aus, das letzte Patent laeuft bis 2027; der
   Kern im selben Strom wird gespielt. Der Linker nimmt diese Fassungen */
struct DCAXllDecoder;
int ff_dca_xll_parse(struct DCAXllDecoder *s, const uint8_t *d, void *a) { return AVERROR_INVALIDDATA; }
int ff_dca_xll_filter_frame(struct DCAXllDecoder *s, AVFrame *f) { return AVERROR_INVALIDDATA; }
void ff_dca_xll_flush(struct DCAXllDecoder *s) { }
void ff_dca_xll_close(struct DCAXllDecoder *s) { }

/* Transformationen nur einfach genau und hoechstens 32768 lang: Die Tafeln der
   groesseren belegten 16 MB, ohne dass sie jemand benutzt */
#define T(n) char ff_tx_tab_##n##_float[16];
T(65536) T(131072) T(262144) T(524288) T(1048576) T(2097152)
const void *const ff_tx_codelet_list_double_c[] = { NULL };
const void *const ff_tx_codelet_list_int32_c[] = { NULL };
