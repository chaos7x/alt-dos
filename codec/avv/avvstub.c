/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * avvstub.c - ersetzt Teile von libavutil, die ein Bilddekoder-Block nicht
 * braucht: Meldungen, Optionen als Text. Vorgaben der Dekoder setzt er wie das
 * Vorbild. Steht im Linklauf vorn, "-z muldefs" nimmt die erste Fassung.
 */
#include <stddef.h>
#include "libavutil/opt.h"
#include "libavutil/log.h"
#include "libavcodec/avcodec.h"
#include "libavcodec/codec_desc.h"

void av_opt_set_defaults2(void *s, int mask, int flags)
{
    const AVOption *o = *(const AVClass **)s ? (*(const AVClass **)s)->option : NULL;
    for (; o && o->name; o++) {
        void *d = (char *)s + o->offset;
        if ((o->flags & mask) != flags || o->flags & AV_OPT_FLAG_READONLY)
            continue;
        switch (o->type) {
        case AV_OPT_TYPE_BOOL: case AV_OPT_TYPE_FLAGS: case AV_OPT_TYPE_INT:
        case AV_OPT_TYPE_UINT: case AV_OPT_TYPE_PIXEL_FMT: case AV_OPT_TYPE_SAMPLE_FMT:
            *(int *)d = (int)o->default_val.i64;
            break;
        case AV_OPT_TYPE_INT64: case AV_OPT_TYPE_UINT64: case AV_OPT_TYPE_DURATION:
            *(int64_t *)d = o->default_val.i64;
            break;
        case AV_OPT_TYPE_DOUBLE: *(double *)d = o->default_val.dbl; break;
        case AV_OPT_TYPE_FLOAT: *(float *)d = (float)o->default_val.dbl; break;
        case AV_OPT_TYPE_RATIONAL: *(AVRational *)d = (AVRational){ (int)o->default_val.dbl, 1 }; break;
        default: break;
        }
    }
}
void av_opt_set_defaults(void *s) { av_opt_set_defaults2(s, 0, 0); }
int av_opt_set_dict(void *o, struct AVDictionary **d) { return 0; }
int av_opt_set_dict2(void *o, struct AVDictionary **d, int f) { return 0; }
void av_opt_free(void *o) { }
int av_opt_copy(void *d, const void *s) { return 0; }
int av_opt_set(void *o, const char *n, const char *v, int f) { return 0; }
int av_opt_set_int(void *s, const char *n, int64_t v, int f) { return 0; }
int av_opt_get_int(void *s, const char *n, int f, int64_t *v) { return -1; }
int av_opt_set_from_string(void *o, const char *a, const char *const *b, const char *k, const char *p) { return 0; }
int av_sscanf(const char *s, const char *f, ...) { return 0; }
void av_log(void *a, int l, const char *f, ...) { }
void av_vlog(void *a, int l, const char *f, va_list v) { }
void av_log_once(void *a, int l, int m, int *st, const char *f, ...) { }
unsigned av_get_random_seed(void) { return 1; }
int av_get_channel_layout_nb_channels(uint64_t l) { return 0; }
/* die Tabelle der Namen (32 KB) braucht hier nur seine Art */
const AVCodecDescriptor *avcodec_descriptor_get(enum AVCodecID id)
{
    static AVCodecDescriptor d;
    d.id = id;
#ifdef SND
    d.type = AVMEDIA_TYPE_AUDIO;
    d.props = AV_CODEC_PROP_LOSSY;
#else
    d.type = AVMEDIA_TYPE_VIDEO;
    d.props = AV_CODEC_PROP_REORDER | AV_CODEC_PROP_LOSSY;
#endif
    return &d;
}
const char *avcodec_get_name(enum AVCodecID id) { return ""; }
/* das Verzeichnis aller Dekoder zoege sie alle in jedes Modul */
const AVCodec *av_codec_iterate(void **o) { return 0; }
const AVCodec *avcodec_find_decoder(enum AVCodecID id) { return 0; }
const AVCodec *avcodec_find_encoder(enum AVCodecID id) { return 0; }
const AVCodec *avcodec_find_decoder_by_name(const char *n) { return 0; }
const AVCodec *avcodec_find_encoder_by_name(const char *n) { return 0; }
int av_cpu_count(void) { return 1; }

/* nur die Parser dieses Moduls (build-avv.sh) */
#include "liste.h"
#define P(n) extern const AVCodecParser ff_##n##_parser;
PARS
#undef P
const AVCodecParser *av_parser_iterate(void **opaque)
{
    static const AVCodecParser *const l[] = {
#define P(n) &ff_##n##_parser,
        PARS
#undef P
        0 };
    unsigned i = (unsigned)*opaque;
    if (!l[i])
        return 0;
    *opaque = (void *)(i + 1);
    return l[i];
}

#ifdef LCONLY
#include "../av/aaclc.h"
#endif
