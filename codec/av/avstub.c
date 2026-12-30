/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * avstub.c - ersetzt Teile von libavutil/libavcodec, die ein Dekoderblock
 * nie braucht (Optionen als Text, Bildformate, Zufall, Meldungen, Fourier in
 * double). Steht im Linklauf vorn, "-z muldefs" nimmt die erste Fassung.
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
int av_sscanf(const char *s, const char *f, ...) { return 0; }
void av_log(void *a, int l, const char *f, ...) { }
void av_vlog(void *a, int l, const char *f, va_list v) { }
unsigned av_get_random_seed(void) { return 1; }
const AVCodecDescriptor *avcodec_descriptor_get(enum AVCodecID id)
{
    static const AVCodecDescriptor d;
    return &d;
}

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
