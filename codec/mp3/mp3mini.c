/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * mp3mini.c - MPEG Audio Layer I bis III mit minimp3 (Gleitkomma, braucht
 * einen Koprozessor), Huelle fuer codec/codec.h. minimp3: CC0-1.0.
 */
#include "../codec.h"
#include "../codlib.h"
#define MINIMP3_NO_SIMD
#define MINIMP3_IMPLEMENTATION
#include "minimp3/minimp3.h"

struct st {
    mp3dec_t d;
    unsigned errors;
};
typedef char st_size[sizeof(struct st) <= MP3_WORK ? 1 : -1];

int codec_main(struct codec_req *r)
{
    struct st *t = (struct st *)r->work;
    mp3dec_frame_info_t fi;
    int n;

    r->used = r->made = 0;
    if (r->fn == CX_OPEN || r->fn == CX_FLUSH) {
        if (r->fn == CX_OPEN)
            r->errors = t->errors = 0;
        memset(&t->d, 0, sizeof(t->d));
        return CR_OK;
    }
    if (r->fn != CX_DECODE)
        return CR_BAD;
    n = mp3dec_decode_frame(&t->d, r->in, r->inlen, (short *)r->out, &fi);
    r->used = fi.frame_bytes;
    if (!n) {
        if (!r->used || r->used >= r->inlen)
            return r->opt & CD_LAST ? CR_END : CR_MORE;
        r->errors = ++t->errors;
        return CR_OK;
    }
    r->made = n * fi.channels * 2;
    r->rate = fi.hz;
    r->chans = fi.channels;
    r->bitrate = fi.bitrate_kbps * 1000;
    return CR_OK;
}
