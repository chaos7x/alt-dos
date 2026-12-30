/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * avstub.c - ersetzt Teile von libavutil/libavcodec, die ein Dekoderblock
 * nie braucht (Optionen als Text, Bildformate, Zufall, Meldungen, Fourier in
 * double) und libswresample (Opus: Sprache mit 8 bis 16 kHz auf 48 kHz).
 * Steht im Linklauf vorn, "-z muldefs" nimmt die erste Fassung.
 */
#include <stddef.h>
#include "libavutil/tx_priv.h"
#include "libavutil/pixdesc.h"
#include "libavutil/opt.h"
#include "libavutil/log.h"
#include "libavcodec/codec_desc.h"

const FFTXCodelet * const ff_tx_codelet_list_double_c[] = { NULL };
#ifndef AACFIX
const FFTXCodelet * const ff_tx_codelet_list_int32_c[] = { NULL };
#elif defined(NOVORBIS)
const FFTXCodelet * const ff_tx_codelet_list_float_c[] = { NULL };
#endif
void av_opt_set_defaults(void *s) { }
void av_opt_set_defaults2(void *s, int m, int f) { }
int av_opt_set_dict(void *o, struct AVDictionary **d) { return 0; }
int av_opt_set_dict2(void *o, struct AVDictionary **d, int f) { return 0; }
void av_opt_free(void *o) { }
int av_opt_copy(void *d, const void *s) { return 0; }
const AVPixFmtDescriptor *av_pix_fmt_desc_get(enum AVPixelFormat f) { return NULL; }
const char *av_get_pix_fmt_name(enum AVPixelFormat f) { return NULL; }
enum AVPixelFormat av_get_pix_fmt(const char *n) { return AV_PIX_FMT_NONE; }
const AVPixFmtDescriptor *av_pix_fmt_desc_next(const AVPixFmtDescriptor *p) { return NULL; }
enum AVPixelFormat av_pix_fmt_desc_get_id(const AVPixFmtDescriptor *d) { return AV_PIX_FMT_NONE; }
int av_pix_fmt_count_planes(enum AVPixelFormat f) { return -22; }
int av_opt_set(void *o, const char *n, const char *v, int f) { return 0; }
int av_opt_set_from_string(void *o, const char *a, const char *const *b, const char *k, const char *p) { return 0; }
int av_sscanf(const char *s, const char *f, ...) { return 0; }
void av_log(void *a, int l, const char *f, ...) { }
void av_vlog(void *a, int l, const char *f, va_list v) { }
unsigned av_get_random_seed(void) { return 1; }
const AVCodecDescriptor *avcodec_descriptor_get(enum AVCodecID id)
{
    static const AVCodecDescriptor d;
    return &d;
}

#ifndef NOOPUS
/* libswresample im Kleinen: nur was der Opus-Dekoder verlangt - Gleitkomma,
 * Kanaele getrennt, Rate mal 6, 4 oder 3. Dasselbe Filter wie das Vorbild (16
 * Stuetzstellen, Kaiser 9), dieselbe Verzoegerung, sonst passen die
 * Umschaltungen zwischen Sprache und Musik nicht. */
#include <math.h>
#include "libavutil/mem.h"
#include "libavutil/mathematics.h"
#include "libswresample/swresample.h"
#define SWN 16
#define SWB 1024                        /* 60 ms bei 16 kHz sind 960         */
struct SwrContext {
    int rate, ch, on, l, n, at;         /* l Phasen; n Werte da, at = Stelle
                                           des naechsten in 1/l              */
    float c[6][SWN];
    float b[2][SWN / 2 - 1 + SWB + SWN];
};
struct SwrContext *swr_alloc(void) { return av_mallocz(sizeof(struct SwrContext)); }
void swr_free(struct SwrContext **s) { av_freep(s); }
int swr_is_initialized(struct SwrContext *s) { return s->on; }
void swr_close(struct SwrContext *s) { s->on = 0; }
int swr_init(struct SwrContext *s)
{
    int i, p;
    double x, w, y, sum;
    if (s->rate != 8000 && s->rate != 12000 && s->rate != 16000)
        return -22;
    s->l = 48000 / s->rate;
    for (p = 0; p < s->l; p++) {
        for (sum = 0, i = 0; i < SWN; i++) {
            x = i - 7 - (double)p / s->l;
            w = x / 8;
            w = 1 - w * w;
            y = x == 0 ? 1 : sin(M_PI * x) / (M_PI * x);
            y *= av_bessel_i0(9 * sqrt(w > 0 ? w : 0));
            s->c[p][i] = y;
            sum += y;
        }
        for (i = 0; i < SWN; i++)
            s->c[p][i] /= sum;
    }
    __builtin_memset(s->b, 0, sizeof(s->b));
    s->n = s->at = 0;
    s->on = 1;
    return 0;
}
int swr_convert(struct SwrContext *s, uint8_t *const *out, int max, const uint8_t *const *in, int n)
{
    int c, i, k, made = 0, at = 0, lim;
    if (n < 0 || n > 960 || s->n + n > SWB)
        return -22;
    for (c = 0; c < s->ch; c++) {
        float *b = s->b[c] + SWN / 2 - 1;
        if (in)
            for (i = 0; i < n; i++)
                b[s->n + i] = ((const float *)in[c])[i];
        else                            /* Ende: gespiegelt                  */
            for (i = 0; i < 8; i++)
                b[s->n + i] = s->n > i ? b[s->n - 1 - i] : 0;
    }
    s->n += in ? n : 8;
    lim = (s->n - 8) * s->l;
    for (c = 0; c < s->ch && out; c++) {
        const float *b = s->b[c];
        float *o = (float *)out[c];
        for (made = 0, at = s->at; made < max && at < lim; made++, at++) {
            const float *q = b + at / s->l, *f = s->c[at % s->l];
            float v = 0;
            for (k = 0; k < SWN; k++)
                v += q[k] * f[k];
            *o++ = v;
        }
    }
    if (made)
        s->at = at;
    k = s->at / s->l;                   /* Verbrauchtes weg                  */
    if (k > s->n)
        k = s->n;
    for (c = 0; c < s->ch; c++)
        __builtin_memmove(s->b[c], s->b[c] + k, (s->n - k + SWN / 2 - 1) * sizeof(float));
    s->n -= k;
    s->at -= k * s->l;
    return made;
}
int av_opt_set_int(void *s, const char *n, int64_t v, int f)
{
    if (n[0] == 'i' && n[10] == 'r')    /* in_sample_rate                    */
        ((struct SwrContext *)s)->rate = (int)v;
    return 0;
}
int av_opt_get_int(void *s, const char *n, int f, int64_t *v)
{
    *v = ((struct SwrContext *)s)->rate;
    return 0;
}
int av_opt_set_chlayout(void *s, const char *n, const AVChannelLayout *l, int f)
{
    ((struct SwrContext *)s)->ch = l->nb_channels;
    return 0;
}
#endif

#ifdef LCONLY                           /* AAC ohne SBR, PS und USAC          */
#define N0(n) int n() { return 0; }
#define NM(n) int n() { return -1; }
#include "libavcodec/aac/aacdec.h"
int ff_aac_sbr_ctx_alloc_init(void *ac, ChannelElement **che, int id)
{
    /* dahinter der Zustand der Vorhersage (Main-Profil) */
#ifdef AACFIX
    unsigned n = 672 * 8 * 8;           /* MAX_PREDICTORS * PredictorStateFixed */
#else
    unsigned n = 672 * 8 * 4;           /* hoechstens 8 float                */
#endif
    if (!(*che = av_mallocz(sizeof(**che) + 2 * n)))
        return -12;
    (*che)->ch[0].predictor_state = (void *)(*che + 1);
    (*che)->ch[1].predictor_state = (void *)((char *)(*che + 1) + n);
    return 0;
}
int ff_aac_sbr_ctx_alloc_init_fixed(void *ac, ChannelElement **che, int id)
{
    return ff_aac_sbr_ctx_alloc_init(ac, che, id);
}
N0(ff_aac_sbr_init) N0(ff_aac_sbr_ctx_close)
N0(ff_aac_sbr_decode_extension) N0(ff_aac_sbr_apply) N0(ff_ps_init_common)
N0(ff_aac_sbr_init_fixed) N0(ff_aac_sbr_ctx_close_fixed)
N0(ff_aac_sbr_decode_extension_fixed) N0(ff_aac_sbr_apply_fixed)
N0(ff_aac_usac_reset_state) NM(ff_aac_usac_config_decode) NM(ff_aac_usac_decode_frame)
#endif
