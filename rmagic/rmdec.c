/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * RMAGIC.BIN - Dekoder und Mischer der ReelMagic-Nachbildung, flacher
 * 32-Bit-Code ohne Laufzeitbibliothek (docs/REELMAGIC.md). Laeuft im
 * Fenster von RMAGIC.EXE, die ihn mit Dateidaten fuettert und Bild und Ton
 * abholt. Dekoder: pl_mpeg von Dominic Szablewski (MIT, pl_mpeg.h).
 *
 * f_code der "magischen" Filme nach NOTES_MPEG.md (Delta/Delta) von
 * github.com/jrdennisoss/dosboxrm.
 */
#include "rmdec.h"
#include "rmagic.h"

typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned uint32_t;
typedef __int64 int64_t;
typedef unsigned __int64 uint64_t;
typedef unsigned size_t;
#define _STDINT_H_INCLUDED
#define NULL ((void *)0)

int abs(int);
#pragma intrinsic(memcpy, memset, abs)
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
extern void mv_dw(void *d, const void *s, size_t n);
#pragma aux mv_dw = "mov edx,ecx" "shr ecx,2" "rep movsd" "mov ecx,edx" \
    "and ecx,3" "rep movsb" __parm [__edi] [__esi] [__ecx] __modify [__edx __esi __edi __ecx];
extern void st_dw(void *d, unsigned v, size_t n);
#pragma aux st_dw = "mov edx,ecx" "shr ecx,2" "rep stosd" "mov ecx,edx" \
    "and ecx,3" "rep stosb" __parm [__edi] [__eax] [__ecx] __modify [__edx __edi __ecx];

/* Speicher je Film: nur anwachsend, frei wird alles auf einmal (RX_OPEN) */
#define NC RM_NPLAY
static unsigned hp[NC];
static int cur;

static void *mem_get(size_t n)
{
    unsigned p = hp[cur];
    n = (n + 31) & ~15;                 /* Vorspann: Groesse              */
    if (n > RW_HEAPLEN || p + n > RW_HEAP + (cur + 1) * RW_HEAPLEN)
        return NULL;
    hp[cur] = p + n;
    *(unsigned *)p = n - 16;
    return (void *)(p + 16);
}

static void *mem_re(void *o, size_t n)
{
    void *p = mem_get(n);
    unsigned k = ((unsigned *)o)[-4];
    if (p)
        mv_dw(p, o, k < n ? k : n);
    return p;
}

static void *mv_over(void *d, const void *s, size_t n)
{
    mv_dw(d, s, n);                     /* nur nach vorn (d < s)          */
    return d;
}

#define PLM_MALLOC(n)       mem_get(n)
#define PLM_FREE(p)         ((void)(p))
#define PLM_REALLOC(p, n)   mem_re((p), (n))
#undef memcpy
#undef memset
#define memcpy(d, s, n)     mv_dw((d), (s), (n))
#define memset(d, c, n)     st_dw((d), (unsigned)(uint8_t)(c) * 0x01010101U, (n))
#define memmove(d, s, n)    mv_over((d), (s), (n))
#define PLM_NO_STDIO
#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"

#define E ((struct rw_env *)RW_ENV)

struct film {
    plm_buffer_t *src;
    plm_t        *plm;                  /* Programmstrom                  */
    plm_video_t  *es;                   /* reiner Videostrom              */
    plm_frame_t  *pic;                  /* zuletzt dekodiert              */
    unsigned      serial;               /* zaehlt die Bilder              */
    int           ended;
    long          shown;                /* Bilder seit RX_START            */
    int           corr, lead0;
};
static struct film f[NC];
static unsigned long key_now[NC];

static plm_video_t *vid(struct film *p)
{
    return p->es ? p->es : p->plm ? p->plm->video_decoder : NULL;
}

static void set_key(plm_video_t *v, unsigned long key)
{
    static const uint8_t even[2][4] = { { 4, 3, 2, 3 }, { 1, 3, 3, 3 } };
    const uint8_t *e = even[key == 0xC39D7088UL];
    int i, d = 2;
    for (i = 0; i < 56; i++) {
        d += i & 1 ? 6 : e[(i >> 1) & 3];
        v->fc_add[i] = (uint8_t)(d % 7);
    }
}

static void film_open(int c)
{
    hp[c] = RW_HEAP + c * RW_HEAPLEN;
    memset(&f[c], 0, sizeof(f[c]));
    key_now[c] = 0;
    f[c].src = plm_buffer_create_with_capacity(0x30000);
}

/* Art bestimmen: erster Startcode BAh Programmstrom, B3h Videostrom */
static void probe(int c)
{
    struct film *p = &f[c];
    plm_buffer_t *b = p->src;
    plm_video_t *v;
    unsigned i, n = b->length;
    int all = b->total_size != 0;
    E->r[0] = all ? -1 : 0;
    if (!p->plm && !p->es) {
        for (i = 0; i + 4 <= n; i++)
            if (!b->bytes[i] && !b->bytes[i + 1] && b->bytes[i + 2] == 1 &&
                (b->bytes[i + 3] == 0xBA || b->bytes[i + 3] == 0xB3))
                break;
        if (i + 4 > n || (n - i < 4096 && !all))
            return;
        b->bit_index = i << 3;
        if (b->bytes[i + 3] == 0xBA)
            p->plm = plm_create_with_buffer(b, FALSE);
        else
            p->es = plm_video_create_with_buffer(b, FALSE);
    }
    if (p->plm && !plm_init_decoders(p->plm))
        return;
    v = vid(p);
    if (!v)
        return;
    if (!plm_video_has_header(v)) {
        if (n > 0x14000)
            E->r[0] = -1;
        return;
    }
    set_key(v, (unsigned long)E->a);
    key_now[c] = E->a;
    E->r[1] = RMF_VIDEO | (p->plm ? RMF_SYSTEM : 0);
    E->r[2] = v->width;
    E->r[3] = v->height;
    E->r[4] = 0;
    if (p->plm && p->plm->audio_decoder) {
        E->r[1] |= RMF_AUDIO;
        E->r[4] = plm_get_samplerate(p->plm);
        if (!E->r[4] && !all && n < 0x10000) {
            E->r[0] = 0;                /* Tonkopf kommt noch             */
            return;
        }
    }
    E->r[0] = 1;
}

static void empty(plm_buffer_t *b)
{
    b->bit_index = b->length = b->total_size = 0;
    b->has_ended = FALSE;
}

static void flush(struct film *p)
{
    plm_video_t *v = vid(p);
    empty(p->src);
    p->ended = 0;
    if (p->plm) {
        p->plm->demux->current_packet.length = 0;
        p->plm->demux->next_packet.length = 0;
        p->plm->demux->start_code = -1;
        if (p->plm->video_buffer)
            empty(p->plm->video_buffer);
        if (p->plm->audio_decoder) {
            empty(p->plm->audio_buffer);
            p->plm->audio_decoder->has_header = 0;
            p->plm->audio_decoder->next_frame_data_size = 0;
        }
    }
    if (v) {
        v->start_code = -1;
        v->has_reference_frame = FALSE;
    }
}

static void video(int c)
{
    struct film *p = &f[c];
    plm_video_t *v = vid(p);
    plm_frame_t *fr;
    if (!v) {
        E->r[0] = -1;
        return;
    }
    if (key_now[c] != (unsigned long)E->b) {
        set_key(v, (unsigned long)E->b);
        key_now[c] = E->b;
    }
    plm_nob = E->a;
    fr = plm_video_decode(v);
    plm_nob = 0;
    if (fr) {
        p->pic = fr;
        p->serial++;
        p->shown++;
        E->r[0] = 1;
    } else
        E->r[0] = plm_buffer_has_ended(v->buffer) ? -1 : 0;
}

static void audio(int c)
{
    struct film *p = &f[c];
    plm_samples_t *s;
    short *d = (short *)E->pcm[E->pcmno];
    int l = E->a * 65536 / 100, r = E->b * 65536 / 100, i;
    E->r[0] = 0;
    if (!p->plm || !p->plm->audio_decoder)
        return;
    s = plm_audio_decode(p->plm->audio_decoder);
    if (!s) {
        if (plm_buffer_has_ended(p->plm->audio_buffer))
            E->r[0] = -1;
        return;
    }
    for (i = 0; i < 2304; i += 2) {
        d[i] = (short)((s->interleaved[i] * l) >> 16);
        d[i + 1] = (short)((s->interleaved[i + 1] * r) >> 16);
    }
    E->r[0] = 1;
}

/* a * b / d, gerundet; das Zwischenergebnis hat 64 Bit */
extern int muldiv(int a, int b, int d);
#pragma aux muldiv = "imul edx" "mov ebx,ecx" "sar ebx,1" "add eax,ebx" \
    "adc edx,0" "idiv ecx" __parm [__eax] [__edx] [__ecx] __value [__eax] \
    __modify [__ebx __edx];

/* faellige Bilder: Uhr des Rechners, vom Ton nachgezogen. Der Vorsprung der
   geschriebenen Daten ist der Puffer der Karte; bleibt er zurueck, hat der
   Ton gestockt und der Film wartet mit. */
static void clock(int c)
{
    struct film *p = &f[c];
    plm_video_t *v = vid(p);
    int t = (int)E->a * 10, lead, rate; /* ms                             */
    E->r[0] = 0;
    if (!v)
        return;
    if (E->b && p->plm && (rate = plm_get_samplerate(p->plm)) != 0) {
        lead = muldiv((int)E->b, 250, rate) - (t + p->corr);
        if (E->a < 60) {
            if (lead > p->lead0)
                p->lead0 = lead;
        } else if (lead < p->lead0 - 60)
            p->corr -= p->lead0 - 60 - lead;
        else if (lead > p->lead0 + 60)
            p->corr += lead - p->lead0 - 60;
    }
    t = muldiv(t + p->corr, v->framerate, 1000000) - p->shown;
    E->r[0] = t > 1000 ? 1000 : t < -1000 ? -1000 : t;
}

/* ---- Mischen ------------------------------------------------------------ */
static short ry[256], rv[256], gu[256], gv[256], bu[256];
static unsigned short r5[1024], g6[1024], b5[1024], pal[256];
static unsigned short vx[640], gx[640], vl[640];
static unsigned char gl[2048], plx[256][8];
static int fmt;

static void tables(void)
{
    int i;
    int c;
    fmt = E->fmt;
    for (i = 0; i < 256; i++) {
        ry[i] = (short)(((i - 16) * 298) >> 8);
        rv[i] = (short)(((i - 128) * 409) >> 8);
        gu[i] = (short)(((i - 128) * 100) >> 8);
        gv[i] = (short)(((i - 128) * 208) >> 8);
        bu[i] = (short)(((i - 128) * 516) >> 8);
        for (c = 0; c < 8; c++)
            plx[i][c] = (unsigned char)((i >> (7 - c)) & 1);
    }
    for (i = 0; i < 1024; i++) {
        c = i < 384 ? 0 : i > 639 ? 255 : i - 384;
        r5[i] = (unsigned short)((c >> 3) << (fmt == 15 ? 10 : 11));
        g6[i] = (unsigned short)((c >> (fmt == 15 ? 3 : 2)) << 5);
        b5[i] = (unsigned short)(c >> 3);
    }
}

/* Register des Schattens: Misc, SEQ 0-4, CRTC 0-24, GC 0-8, ATC 0-20 */
#define R_SEQ   1
#define R_CRTC  6
#define R_GC    31
#define R_ATC   40
static const unsigned char *vga, *reg;
static unsigned gw, gh, gstart, gpitch;
static int gmode;                       /* 1 linear, 2 Mode X, 3 16 Farben */

static void vga_setup(void)
{
    const unsigned char *d;
    unsigned i;
    vga = (const unsigned char *)RW_VGA;
    reg = vga + 0x40000;
    gmode = 0;
    gw = 320;
    gh = 200;
    d = reg + 64;
    for (i = 0; i < 256; i++, d += 3)
        pal[i] = fmt == 15
            ? (unsigned short)(((d[0] & 62) << 9) | ((d[1] & 62) << 4) | ((d[2] & 63) >> 1))
            : (unsigned short)(((d[0] & 62) << 10) | ((d[1] & 63) << 5) | ((d[2] & 63) >> 1));
    if (E->kind == 1) {
        gmode = 1;
    } else if (E->kind == 2) {
        gmode = reg[R_GC + 5] & 0x40 ? 2 : 3;
        gw = (reg[R_CRTC + 1] + 1) * (gmode == 2 ? 4 : 8);
        i = reg[R_CRTC + 7];
        gh = (reg[R_CRTC + 0x12] | ((i & 2) << 7) | ((i & 0x40) << 3)) + 1;
        if (reg[R_CRTC + 9] & 0x80)
            gh >>= 1;
        gh /= (reg[R_CRTC + 9] & 31) + 1;
        gstart = (reg[R_CRTC + 0x0C] << 8) | reg[R_CRTC + 0x0D];
        gpitch = reg[R_CRTC + 0x13] * 2;
        if (gw < 16 || gw > 640 || gh < 16 || gh > 480)
            gmode = 0, gw = 320, gh = 200;
    }
}

static const unsigned char *vga_line(unsigned y)
{
    unsigned o, x, k;
    const unsigned char *a, *b, *c, *d, *p0, *p1, *p2, *p3;
    unsigned char *q = gl;
    if (gmode == 1)
        return vga + 0x41000 + y * 320;
    o = gstart + y * gpitch;
    if (gmode == 2) {
        for (x = 0; x < gw; x += 4, o++) {
            k = o & 0xFFFF;
            *q++ = vga[k];
            *q++ = vga[k + 0x10000];
            *q++ = vga[k + 0x20000];
            *q++ = vga[k + 0x30000];
        }
        return gl;
    }
    for (x = 0; x < gw; x += 8, o++) {  /* 16 Farben ueber die ATC        */
        k = o & 0xFFFF;
        p0 = plx[vga[k]];
        p1 = plx[vga[k + 0x10000]];
        p2 = plx[vga[k + 0x20000]];
        p3 = plx[vga[k + 0x30000]];
        for (k = 0; k < 8; k++)
            *q++ = reg[R_ATC + (p0[k] | (p1[k] << 1) | (p2[k] << 2) | (p3[k] << 3))] & 63;
    }
    return gl;
}

/* Bildzeile y des Films in die Spalten x0..x1-1 von vl umrechnen */
static void film_line(const plm_frame_t *p, unsigned y, int x0, int x1)
{
    const unsigned char *yy = p->y.data + y * p->y.width;
    const unsigned char *cb = p->cb.data + (y >> 1) * p->cb.width;
    const unsigned char *cr = p->cr.data + (y >> 1) * p->cr.width;
    const unsigned short *r = r5, *g = g6, *b = b5;
    int x, k, l, u, v, last = -1;
    for (x = x0; x < x1; x++) {
        k = vx[x];
        if ((k >> 1) != last) {
            last = k >> 1;
            u = cb[last];
            v = cr[last];
            r = r5 + 384 + rv[v];
            g = g6 + 384 - gu[u] - gv[v];
            b = b5 + 384 + bu[u];
        }
        l = ry[yy[k]];
        vl[x] = (unsigned short)(r[l] | g[l] | b[l]);
    }
}

static void mix(int c)
{
    unsigned short *d = (unsigned short *)RW_OUT;
    const plm_frame_t *p = c >= 0 && f[c].pic && E->zorder != 1 ? f[c].pic : NULL;
    const unsigned char *g = 0;
    int ow = E->ow, oh = E->oh, x, y, x0 = 0, y0 = 0, x1, y1, xe, ye, top = 0, h = oh;
    int gy, py, lastg = -1, lastp = -1, over;
    if (E->fmt != fmt)
        tables();
    vga_setup();
    if (oh == 480 && gh * 2 == 400) {   /* 200 Zeilen verdoppelt, Rand     */
        top = 40;
        h = 400;
    }
    x1 = xe = ow;                       /* xe, ye: Ende ohne Beschnitt    */
    y1 = ye = h;
    if (p && E->dw && E->dh) {          /* Lage in Punkten des VGA-Bilds   */
        x0 = E->dx * ow / (int)gw;
        y0 = E->dy * h / (int)gh;
        x1 = xe = (E->dx + E->dw) * ow / (int)gw;
        y1 = ye = (E->dy + E->dh) * h / (int)gh;
        if (x1 > ow)
            x1 = ow;
        if (y1 > h)
            y1 = h;
        if (x0 >= x1 || y0 >= y1)
            p = NULL;
    }
    for (x = 0; x < ow; x++)
        gx[x] = (unsigned short)(x * gw / ow);
    if (p)
        for (x = x0; x < x1; x++)
            vx[x] = (unsigned short)((x - x0) * p->width / (xe - x0));
    over = E->zorder != 4 || !gmode;    /* Film deckt das VGA-Bild        */
    if (top) {
        memset(d, 0, ow * 2 * top);
        memset(d + ow * (oh - top), 0, ow * 2 * top);
        d += ow * top;
    }
    for (y = 0; y < h; y++, d += ow) {
        gy = y * gh / h;
        py = p && y >= y0 && y < y1 ? (int)((y - y0) * p->height / (ye - y0)) : -1;
        if (y && gy == lastg && py == lastp) {
            memcpy(d, d - ow, ow * 2);
            continue;
        }
        if (py >= 0 && py != lastp)
            film_line(p, py, x0, x1);
        lastg = gy;
        lastp = py;
        if (py >= 0 && over && x0 == 0 && x1 == ow) {
            memcpy(d, vl, ow * 2);
            continue;
        }
        if (gmode)
            g = vga_line(gy);
        if (!g)
            memset(d, 0, ow * 2);
        else if ((int)gw == ow)
            for (x = 0; x < ow; x++)
                d[x] = pal[g[x]];
        else
            for (x = 0; x < ow; x++)
                d[x] = pal[g[gx[x]]];
        if (py < 0)
            continue;
        if (over)
            memcpy(d + x0, vl + x0, (x1 - x0) * 2);
        else
            for (x = x0; x < x1; x++)
                if (g[gx[x]] == E->alpha)
                    d[x] = vl[x];
    }
}

void rm_main(void)
{
    int c = E->c;
    struct film *p = c >= 0 && c < NC ? &f[c] : f;
    cur = (int)(p - f);
    switch (E->fn) {
    case RX_OPEN:
        film_open(c);
        break;
    case RX_FEED:
        plm_buffer_write(p->src, (uint8_t *)E->a, E->b);
        break;
    case RX_END:
        plm_buffer_signal_end(p->src);
        break;
    case RX_PROBE:
        probe(c);
        break;
    case RX_FLUSH:
        flush(p);
        break;
    case RX_VIDEO:
        video(c);
        break;
    case RX_AUDIO:
        audio(c);
        break;
    case RX_START:
        p->shown = 0;
        p->corr = p->lead0 = 0;
        break;
    case RX_CLOCK:
        clock(c);
        break;
    case RX_MIX:
        mix(c);
        break;
    case RX_NOAUDIO:
        if (!p->plm)
            break;
        if (!E->a)
            p->plm->audio_packet_type = 0;
        else if (!p->plm->audio_packet_type && p->plm->audio_decoder) {
            plm_audio_rewind(p->plm->audio_decoder);    /* Rest von damals */
            p->plm->audio_packet_type = PLM_DEMUX_PACKET_AUDIO_1 + p->plm->audio_stream_index;
        }
        break;
    case RX_ROOM:
        E->r[0] = RW_FEED - (long)plm_buffer_get_remaining(p->src);
        break;
    }
}
