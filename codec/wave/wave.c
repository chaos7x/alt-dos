/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * wave.c - WAVE.COD: die kleinen Formate aus WAV- und AVI-Dateien
 * (docs/CODEC.md "ADPCM"): MS-ADPCM, IMA-ADPCM, A-law und u-law. Eigener
 * Code nach den Formatbeschreibungen (Microsoft "New Multimedia Data Types",
 * IMA "Recommended Practices", ITU-T G.711).
 *
 * Angaben fuer CX_OPEN: der fmt-Teil der Datei (WAVEFORMATEX samt Anhang).
 * Die Eingabe ist ein Strom ganzer Bloecke (nBlockAlign), je Aufruf einer;
 * bei A-law und u-law darf er in beliebigen Stuecken kommen.
 */
#include "../codec.h"
#include "../codlib.h"

#define MAXBLK  4096                    /* CO_IN; CO_OUT = 4 Byte je Byte    */

struct st {
    unsigned fmt, ch, rate, align, spb, avg;
    unsigned errors, nc;
    short    co[32][2];
};

static unsigned g2(const unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned g4(const unsigned char *p) { return g2(p) | g2(p + 2) << 16; }
static int s2(const unsigned char *p) { return (short)g2(p); }
static int clip(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

static const short adapt[16] = { 230, 230, 230, 230, 307, 409, 512, 614,
                                 768, 614, 512, 409, 307, 230, 230, 230 };
static const short stdco[7][2] = { { 256, 0 }, { 512, -256 }, { 0, 0 }, { 192, 64 },
                                   { 240, 0 }, { 460, -208 }, { 392, -232 } };

static int ms(struct st *t, const unsigned char *p, unsigned n, short *o)
{
    int c1[2], c2[2], d[2], a[2], b[2];
    unsigned ch = t->ch, i, k, left;
    int x, v;
    if (n < 7 * ch)
        return 0;
    for (i = 0; i < ch; i++) {
        k = p[i];
        if (k >= t->nc) {
            t->errors++;
            k = 0;
        }
        c1[i] = t->co[k][0];
        c2[i] = t->co[k][1];
        d[i] = s2(p + ch + 2 * i);
        a[i] = s2(p + 3 * ch + 2 * i);
        b[i] = s2(p + 5 * ch + 2 * i);
    }
    for (i = 0; i < ch; i++) {
        o[i] = (short)b[i];
        o[ch + i] = (short)a[i];
    }
    o += 2 * ch;
    left = t->spb > 2 ? (t->spb - 2) * ch : 0;
    k = (n - 7 * ch) * 2;
    if (left > k)
        left = k;
    left -= left % ch;
    p += 7 * ch;
    for (i = 0; i < left; i++) {
        unsigned c = ch == 2 ? i & 1 : 0;
        x = i & 1 ? *p++ & 15 : *p >> 4;
        /* |a|, |b| <= 32768, Koeffizienten 16 Bit: Summe kann 32 Bit
           ueberschreiten, wenn die Datei Unsinn enthaelt - dann ohne
           Vorzeichen rechnen, das Ergebnis wird ohnehin beschnitten */
        v = (int)((unsigned)a[c] * (unsigned)c1[c] + (unsigned)b[c] * (unsigned)c2[c]) / 256;
        v = clip((int)((unsigned)v + (unsigned)((x & 8 ? x - 16 : x) * d[c])));
        *o++ = (short)v;
        b[c] = a[c];
        a[c] = v;
        d[c] = (int)((unsigned)adapt[x] * (unsigned)d[c]) >> 8;
        if (d[c] < 16)
            d[c] = 16;
        else if (d[c] > 0x100000)       /* nur in kaputten Dateien           */
            d[c] = 0x100000;
    }
    return (2 * ch + left) * 2;
}

static const signed char istep[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
static const short step[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
    253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
    1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
    3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
    11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767 };

static int ima(struct st *t, const unsigned char *p, unsigned n, short *o)
{
    unsigned ch = t->ch, c, i, k, words, made = 0;
    int v, x, s, d;
    if (n < 4 * ch)
        return 0;
    words = (n - 4 * ch) / (4 * ch);    /* je Wort und Kanal 8 Werte         */
    for (c = 0; c < ch; c++) {
        const unsigned char *q = p + 4 * ch + 4 * c;
        short *w = o + c;
        v = s2(p + 4 * c);
        x = p[4 * c + 2];
        if (x > 88) {
            t->errors++;
            x = 88;
        }
        *w = (short)v;
        w += ch;
        for (i = 0; i < words; i++, q += 4 * ch) {
            unsigned z = g4(q);
            for (k = 0; k < 8; k++, z >>= 4) {
                s = step[x];
                d = s >> 3;
                if (z & 4) d += s;
                if (z & 2) d += s >> 1;
                if (z & 1) d += s >> 2;
                v = clip(z & 8 ? v - d : v + d);
                *w = (short)v;
                w += ch;
                x += istep[z & 7];
                if (x < 0) x = 0;
                if (x > 88) x = 88;
            }
        }
        made = 1 + words * 8;
    }
    if (t->spb && made > t->spb)
        made = t->spb;
    return made * ch * 2;
}

static int law(struct st *t, const unsigned char *p, unsigned n, short *o)
{
    unsigned i;
    int v, e, x;
    for (i = 0; i < n; i++) {
        x = p[i];
        if (t->fmt == CODEC_ID('u','l','a','w')) {
            x = ~x;
            v = (((x & 15) << 3) + 132 << (x >> 4 & 7)) - 132;
            o[i] = (short)(x & 128 ? -v : v);
        } else {
            x ^= 0x55;
            e = x >> 4 & 7;
            v = ((x & 15) << 4) + 8;
            if (e)
                v = v + 256 << (e - 1);
            o[i] = (short)(x & 128 ? v : -v);
        }
    }
    return n * 2;
}

int codec_main(struct codec_req *r)
{
    struct st *t = (struct st *)r->work;
    const unsigned char *f = r->in;
    unsigned n, i;

    r->used = r->made = 0;
    if (r->fn == CX_OPEN) {
        memset(t, 0, sizeof(*t));
        r->errors = 0;
        t->fmt = r->format;
        if (r->inlen < 16)
            return CR_BAD;
        t->ch = g2(f + 2);
        t->rate = g4(f + 4);
        t->avg = g4(f + 8);
        t->align = g2(f + 12);
        if (t->ch < 1 || t->ch > 2 || !t->align || t->align > MAXBLK || !t->rate)
            return CR_BAD;
        if (r->inlen >= 20)
            t->spb = g2(f + 18);
        if (t->fmt == CODEC_ID('m','s','a','d')) {
            if (t->align < 7 * t->ch)
                return CR_BAD;
            t->nc = 7;
            memcpy(t->co, stdco, sizeof(stdco));
            if (r->inlen >= 22) {
                n = g2(f + 20);
                if (n && n <= 32 && r->inlen >= 22 + 4 * n) {
                    for (i = 0; i < n; i++) {
                        t->co[i][0] = (short)g2(f + 22 + 4 * i);
                        t->co[i][1] = (short)g2(f + 24 + 4 * i);
                    }
                    t->nc = n;
                }
            }
            if (!t->spb)
                t->spb = (t->align - 7 * t->ch) * 2 / t->ch + 2;
        } else if (t->fmt == CODEC_ID('i','m','a','w')) {
            if (t->align < 4 * t->ch || g2(f + 14) != 4)
                return CR_BAD;          /* 3 Bit je Wert: selten             */
        } else if (t->fmt == CODEC_ID('a','l','a','w') || t->fmt == CODEC_ID('u','l','a','w'))
            t->align = 1024;            /* je Aufruf hoechstens              */
        else
            return CR_BAD;
        return CR_OK;
    }
    if (r->fn == CX_FLUSH)
        return CR_OK;                   /* jeder Block steht fuer sich       */
    if (r->fn != CX_DECODE)
        return CR_BAD;
    n = r->inlen;
    if (n > t->align)
        n = t->align;
    if (t->fmt == CODEC_ID('a','l','a','w') || t->fmt == CODEC_ID('u','l','a','w')) {
        if (n > t->ch)                  /* kein Block: gleich, was da ist    */
            n -= n % t->ch;
    } else if (n < t->align && !(r->opt & CD_LAST))
        return CR_MORE;
    if (!n || (n < t->ch && !(r->opt & CD_LAST)))
        return r->opt & CD_LAST ? CR_END : CR_MORE;
    if (t->fmt == CODEC_ID('m','s','a','d'))
        r->made = ms(t, f, n, (short *)r->out);
    else if (t->fmt == CODEC_ID('i','m','a','w'))
        r->made = ima(t, f, n, (short *)r->out);
    else
        r->made = law(t, f, n - n % t->ch, (short *)r->out);
    r->used = n;
    r->rate = t->rate;
    r->chans = t->ch;
    r->bitrate = t->avg * 8;
    r->errors = t->errors;
    return CR_OK;
}
