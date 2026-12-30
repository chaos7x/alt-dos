/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * mp3mad.c - MPEG Audio Layer I bis III mit libmad (Festkomma), Huelle fuer
 * codec/codec.h. libmad: Underbit Technologies, GPL-2.0-or-later (mad/).
 */
#include "../codec.h"
#include "../codlib.h"
#include "mad/fixed.h"
#include "mad/bit.h"
#include "mad/stream.h"
#include "mad/frame.h"
#include "mad/synth.h"

struct st {
    struct mad_stream s;
    struct mad_frame  f;
    struct mad_synth  y;
    mad_fixed_t       overlap[2][32][18];
    unsigned char     md[MAD_BUFFER_MDLEN];
    unsigned          errors;
    int               opt;
};
typedef char st_size[sizeof(struct st) <= MP3_WORK ? 1 : -1];

static void start(struct st *t)
{
    mad_stream_init(&t->s);
    mad_frame_init(&t->f);
    mad_synth_init(&t->y);
    memset(t->overlap, 0, sizeof(t->overlap));
    t->s.main_data = &t->md;
    t->f.overlap = &t->overlap;
    t->s.options = MAD_OPTION_IGNORECRC |
                   (t->opt & CO_HALF ? MAD_OPTION_HALFSAMPLERATE : 0);
}

static void put(short *o, const mad_fixed_t *p, unsigned n, unsigned step)
{
    int v;
    for (; n; n--, o += step) {
        v = (*p++ + (1L << (MAD_F_FRACBITS - 16))) >> (MAD_F_FRACBITS - 15);
        if (v != (short)v)
            v = v < 0 ? -32768 : 32767;
        *o = (short)v;
    }
}

static void mix(struct mad_frame *f)
{
    mad_fixed_t *l = f->sbsample[0][0], *r = f->sbsample[1][0];
    unsigned n;
    for (n = MAD_NSBSAMPLES(&f->header) * 32; n; n--, l++, r++)
        *l = (*l >> 1) + (*r >> 1);
}

int codec_main(struct codec_req *r)
{
    struct st *t = (struct st *)r->work;
    struct mad_pcm *p;
    unsigned i, end;
    int rc = CR_OK;

    r->used = r->made = 0;
    if (r->fn == CX_OPEN) {
        t->opt = r->opt;
        t->errors = 0;
        r->errors = 0;
        start(t);
        return CR_OK;
    }
    if (r->fn == CX_FLUSH) {
        start(t);
        return CR_OK;
    }
    if (r->fn != CX_DECODE)
        return CR_BAD;

    /* skiplen und sync gelten ueber die Aufrufe hinweg; der Puffer beginnt
       jedes Mal an der Stelle, die zuletzt als verbraucht gemeldet wurde */
    t->s.buffer = r->in;
    end = r->inlen + (r->opt & CD_LAST ? MAD_BUFFER_GUARD : 0);
    t->s.bufend = r->in + end;          /* letzter Rahmen: CODEC_PAD         */
    t->s.this_frame = t->s.next_frame = r->in;
    mad_bit_init(&t->s.ptr, r->in);
    i = mad_frame_decode(&t->f, &t->s);
    r->used = t->s.next_frame - r->in;
    if (i) {
        if (t->s.error == MAD_ERROR_BUFLEN)
            rc = r->opt & CD_LAST ? CR_END : CR_MORE;
        else {
            if (r->used < r->inlen)     /* nicht erst in den Nullen dahinter */
                r->errors = ++t->errors;
            if (!MAD_RECOVERABLE(t->s.error))
                return CR_BAD;
            if (!r->used)
                r->used = 1;            /* nie auf der Stelle treten         */
        }
    } else {
        if ((t->opt & CO_MONO) && t->f.header.mode != MAD_MODE_SINGLE_CHANNEL) {
            /* vor der Synthese mischen: sie ist der groesste Posten, der
               zweite Kanal entfaellt ganz */
            mix(&t->f);
            t->f.header.mode = MAD_MODE_SINGLE_CHANNEL;
        }
        mad_synth_frame(&t->y, &t->f);
        p = &t->y.pcm;
        for (i = 0; i < p->channels; i++)
            put((short *)r->out + i, p->samples[i], p->length, p->channels);
        r->made = p->length * p->channels * 2;
        r->rate = p->samplerate;
        r->chans = p->channels;
        r->bitrate = t->f.header.bitrate;
    }
    if (r->used > r->inlen)
        r->used = r->inlen;
    return rc;
}
