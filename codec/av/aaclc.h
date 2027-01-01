/* SPDX-License-Identifier: GPL-2.0-or-later */
/* aaclc.h - AAC ohne SBR, PS und USAC (Patente, docs/CODEC-AV.md): Ersatz fuer
   die Funktionen von libavcodec, fuer AV.COD und AVSND.COD. Alles davon kann
   AVAAC.COD (getrenntes Paket) */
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
