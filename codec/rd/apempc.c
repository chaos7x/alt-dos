/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * apempc.c - Dateileser APEMPC.RDR (codec/reader.h, docs/CODEC-AVV.md):
 * Monkey's Audio (APE ab 3.20) und Musepack (MPC, Stromfassung 7 und 8), mit
 * Laenge und Springen. Eigener Code; Aufbau der Dateien und der Pakete fuer
 * die Dekoder nachgelesen in FFmpeg (libavformat/ape.c, mpc.c, mpc8.c).
 *
 * APE: Rahmen von 0,2 bis 7 Sekunden, jeder fuer sich; die Tabelle steht vorn.
 * SV7: Rahmen zu 1152 Werten, bitweise aneinander, jeder nennt nur seine Laenge.
 * Wer springt, geht von Merkpunkt zu Merkpunkt weiter (kp, entsteht beim Lesen)
 * und beginnt 32 Rahmen frueher, die Skalenfaktoren beziehen sich aufeinander.
 * SV8: Pakete mit eigenem Anfang; eines frueher, fuer das Filter.
 */
#include "../reader.h"
#include "../muldiv.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef cod_u32 u32;
#define ID CODEC_ID

#define K_APE   1
#define K_MPC7  2
#define K_MPC8  3
#define NKEY    512

#define RDSLOTS 2                       /* Tabelle und Daten                 */
#define RD_BIG
#include "rdfile.h"
struct st {
    u32 end;
    u32 base;                           /* Anfang hinter ID3v2               */
    u8  kind, ex[16], exn;              /* Angaben fuer den Dekoder          */
    u16 chans, bits;
    u32 rate, total;
    u32 n, i;                           /* Rahmen bzw. Pakete, naechster     */
    u32 per;                            /* Werte je Rahmen bzw. Paket        */
    /* laufendes Paket: hn Byte aus hd, dann left Byte ab pay */
    u8  hd[8], hn, start;
    u32 pay, left;
    /* APE */
    u32 tab, bit, last;                 /* Tabellen; Werte im letzten Rahmen */
    u32 first;
    /* MPC */
    u32 data, pos;                      /* Anfang, naechster Rahmen          */
    u8  cb, kb[NKEY];                   /* SV7: Bit darin                    */
    u32 lead;                           /* SV8: Stille am Anfang             */
    u32 step;
    u16 nk;
    u32 kp[NKEY];
    u8  b[32];
    struct rdfile f;
};
#define S struct st RD_FAR
#define BUF u8 RD_FAR
#define FEND s->end
#include "rdfile.h"

static unsigned l2(const u8 RD_FAR *p) { return p[0] | (unsigned)p[1] << 8; }
static u32 l4(const u8 RD_FAR *p) { return l2(p) | (u32)l2(p + 2) << 16; }
static u32 g4(S *s, u32 p) { return rdf(s, p, s->b, 4) == 4 ? l4(s->b) : 0; }
static void p4(BUF *p, u32 v, unsigned n)
{
    for (; n; n--, v >>= 8)
        *p++ = (u8)v;
}

/* ---- Monkey's Audio ------------------------------------------------------ */
static int ape(S *s)
{
    BUF *b = s->b;
    u32 p = s->base, q, seek, whead, tail = 0;
    unsigned ver, comp, fl;
    if (rdf(s, p, b, 32) < 32)
        return RDR_ERR;
    ver = l2(b + 4);
    if (ver < 3200 || ver > 3990)
        return RDR_EMPTY;
    if (ver >= 3980) {
        q = l4(b + 8);                  /* Laenge dieser Angaben             */
        seek = l4(b + 16);
        whead = l4(b + 20);
        if (q < 52 || q > 0x10000UL)
            return RDR_ERR;
        tail = g4(s, p + 32);
        s->first = p + q + l4(b + 12);  /* noch ohne Tabelle und WAV-Kopf    */
        if (rdf(s, p + q, b, 24) < 24)
            return RDR_ERR;
        comp = l2(b);
        fl = l2(b + 2);
        s->per = l4(b + 4);
        s->last = l4(b + 8);
        s->n = l4(b + 12);
        s->bits = (u16)l2(b + 16);
        s->chans = (u16)l2(b + 18);
        s->rate = l4(b + 20);
        s->tab = p + q + 24;
        s->first += seek + whead;
    } else {
        comp = l2(b + 6);
        fl = l2(b + 8);
        s->chans = (u16)l2(b + 10);
        s->rate = l4(b + 12);
        whead = l4(b + 16);
        tail = l4(b + 20);
        s->n = l4(b + 24);
        s->last = l4(b + 28);
        q = p + 32;
        if (fl & 4)                     /* Spitzenwert                       */
            q += 4;
        if (fl & 16) {
            seek = g4(s, q);
            q += 4;
            if (seek > 0x3FFFFFFFUL)
                return RDR_ERR;
            seek <<= 2;
        } else
            seek = s->n << 2;
        s->bits = fl & 1 ? 8 : fl & 8 ? 24 : 16;
        s->per = ver >= 3950 ? 294912UL : ver >= 3900 || (ver >= 3800 && comp >= 4000) ? 73728UL : 9216;
        s->first = q + seek + whead;
        s->tab = fl & 32 ? q : q + whead;
    }
    if (!s->n || s->n > 0x1000000UL || s->n > seek >> 2 || !s->per || s->per > 0x400000UL ||
        s->last > s->per || s->rate < 1000 || !s->chans)
        return RDR_ERR;
    if (ver < 3810) {                   /* dahinter je Rahmen ein Byte       */
        s->bit = s->tab + seek;
        s->first += s->n;
    }
    /* hinter den Daten: Rest der WAV-Datei, APE-Angaben (mit Bildern), ID3v1 */
    if (s->end > 160) {
        if (rdf(s, s->end - 128, b, 3) == 3 && b[0] == 'T' && b[1] == 'A' && b[2] == 'G')
            s->end -= 128;
        if (rdf(s, s->end - 32, b, 24) == 24 && l4(b) == ID('A','P','E','T')) {
            q = l4(b + 12) + (b[23] & 0x80 ? 32 : 0);
            if (q < s->end - s->first)
                s->end -= q;
        }
    }
    if (s->first >= s->end)
        return RDR_ERR;
    if (tail < s->end - s->first)
        s->end -= tail;
    s->total = muldiv(s->n - 1, s->per, 1);
    if (s->total < 0xF0000000UL)
        s->total += s->last;
    p4(s->ex, ver, 2);
    p4(s->ex + 2, comp, 2);
    p4(s->ex + 4, fl, 2);
    s->exn = 6;
    return RDR_OK;
}
static u32 apos(S *s, u32 i)            /* dort beginnt Rahmen i             */
{
    return i ? s->base + g4(s, s->tab + (i << 2)) : s->first;
}
static int ape_next(S *s)
{
    u32 p, e, skip, l;
    while (s->i < s->n) {
        p = apos(s, s->i);
        e = s->i + 1 < s->n ? apos(s, s->i + 1) : p + (s->end - p & ~3UL);
        skip = p - s->first & 3;
        l = s->i + 1 < s->n ? s->per : s->last;
        s->i++;
        if (p < s->first || p >= s->end || e <= p || e - p > 0x1000000UL)
            continue;                   /* Tabelle kaputt                    */
        if (e > s->end)
            e = s->end;
        p -= skip;
        s->pay = p;
        s->left = e - p + 3 & ~3UL;
        if (s->bit) {
            skip <<= 3;
            if (rdf(s, s->bit + s->i - 1, s->b, 2) >= 1) {
                skip += s->b[0];
                if (s->i < s->n && s->b[1])
                    s->left += 4;
            }
        }
        if (s->left > s->end - p)       /* die Datei darf mitten im Wort enden */
            s->left = s->end - p;
        p4(s->hd, l, 4);
        p4(s->hd + 4, skip, 4);
        s->hn = 8;
        return 1;
    }
    return 0;
}

/* ---- Musepack ------------------------------------------------------------ */
static unsigned mrate(unsigned i) { return i == 0 ? 44100U : i == 1 ? 48000U : i == 2 ? 37800U : 32000; }
static void mark(S *s)                  /* vor dem Rahmen i                  */
{
    if (s->nk < NKEY && s->i == muldiv(s->nk, s->step, 1)) {
        s->kb[s->nk] = s->cb;
        s->kp[s->nk++] = s->pos;
    }
}
static int mpc7(S *s)
{
    unsigned i;
    if (rdf(s, s->base, s->b, 24) < 24)
        return RDR_ERR;
    if ((s->b[3] & 15) != 7)            /* vor SV7: andere Dekoder           */
        return RDR_EMPTY;
    s->n = l4(s->b + 4);
    if (s->n > 0x200000UL)
        return RDR_ERR;
    for (i = 0; i < 16; i++)
        s->ex[i] = s->b[8 + i];
    s->exn = 16;
    s->rate = mrate(s->ex[2] & 3);
    s->chans = 2;
    s->per = 1152;
    s->data = s->base + 24;
    s->total = s->n ? muldiv(s->n - 1, 1152, 1) + (l4(s->ex + 12) >> 20 & 0x7FF) : 0;
    return RDR_OK;
}
static int mpc7_next(S *s)
{
    u32 w, l;
    unsigned c = s->cb;
    if (s->n && s->i >= s->n)
        return 0;
    mark(s);
    if (rdf(s, s->pos, s->b, 8) < 4)
        return 0;
    w = l4(s->b);
    if (c <= 12)
        w >>= 12 - c;
    else
        w = w << (c - 12) | l4(s->b + 4) >> (44 - c);
    w &= 0xFFFFFUL;
    c += 20;
    l = (w + c + 31 & ~31UL) >> 3;
    s->i++;
    s->hd[0] = (u8)c;
    s->hd[1] = s->n && s->i == s->n;
    s->hd[2] = s->hd[3] = 0;
    s->hn = 4;
    s->pay = s->pos;
    s->left = l;
    if (l > s->end - s->pos)
        s->left = s->end - s->pos & ~3UL;
    s->pos += l;
    s->cb = (u8)(c + (unsigned)(w & 31) & 31);
    if (s->cb)
        s->pos -= 4;
    return s->left != 0;
}
/* Zahl in Gruppen zu 7 Bit ab p -> gelesene Byte, 0 = kaputt */
static unsigned vlen(const u8 RD_FAR *p, u32 RD_FAR *v)
{
    unsigned n = 0;
    *v = 0;
    do {
        if (n > 8 || *v >> 25)
            return 0;
        *v = *v << 7 | (p[n] & 0x7F);
    } while (p[n++] & 0x80);
    return n;
}
/* Abschnitt bei pos: Kennung, pay, left; pos dahinter. 0 = Ende */
static unsigned chunk(S *s)
{
    unsigned n, t;
    u32 v;
    n = rdf(s, s->pos, s->b, 12);
    for (t = n; t < 12; t++)
        s->b[t] = 0;
    if (n < 3 || s->b[0] < 'A' || s->b[0] > 'Z' || s->b[1] < 'A' || s->b[1] > 'Z')
        return 0;
    t = (unsigned)s->b[0] << 8 | s->b[1];
    n = vlen(s->b + 2, &v);
    if (!n || v < n + 2)
        return 0;
    s->pay = s->pos + n + 2;
    if (v > s->end - s->pos)
        v = s->end - s->pos;
    s->left = v - n - 2;
    s->pos += v;
    return t;
}
static int mpc8(S *s)
{
    unsigned t, n;
    u32 v;
    s->pos = s->base + 4;
    while ((t = chunk(s)) != 0x5348)    /* SH                                */
        if (!t || t == 0x4150 || t == 0x5345)
            return RDR_ERR;
    n = rdf(s, s->pay, s->b, 24);
    for (; n < 32; n++)
        s->b[n] = 0;
    if (s->b[4] != 8)
        return RDR_EMPTY;
    n = vlen(s->b + 5, &s->total);
    if (!n)
        return RDR_ERR;
    t = vlen(s->b + 5 + n, &v);
    if (!t || v > 0x100000UL)
        return RDR_ERR;
    n += 5 + t;
    s->ex[0] = s->b[n];
    s->ex[1] = s->b[n + 1];
    s->exn = 2;
    if (s->ex[0] >> 5 > 3)
        return RDR_EMPTY;
    s->rate = mrate(s->ex[0] >> 5);
    s->chans = (u16)((s->ex[1] >> 4) + 1);
    s->per = 1152UL << (s->ex[1] & 3) * 2;
    s->lead = v;
    s->total = s->total > v ? s->total - v : 0;
    s->n = 0;
    s->data = s->pos;
    return RDR_OK;
}
static int mpc8_next(S *s)
{
    unsigned t;
    mark(s);
    while ((t = chunk(s)) != 0 && t != 0x5345)  /* SE: Ende                  */
        if (t == 0x4150) {              /* AP                                */
            s->i++;
            s->hn = 0;
            return 1;
        }
    return 0;
}

/* ---- Auftraege ----------------------------------------------------------- */
static void rewind_(S *s)
{
    s->i = s->left = 0;
    s->hn = s->start = 0;
    s->pos = s->data;
    s->cb = s->kind == K_MPC7 ? 8 : 0;
}
static int next(S *s)
{
    return s->kind == K_APE ? ape_next(s) : s->kind == K_MPC7 ? mpc7_next(s) : mpc8_next(s);
}
static u32 bitrate(S *s)
{
    return s->total ? muldiv(s->end - s->base, muldiv(s->rate, 8, 1), s->total) : 0;
}
static int r_open(S *s, struct rdr_req RD_FAR *r)
{
    BUF *b = s->b;
    unsigned i;
    int rc;
    s->f.h = r->file;
    s->end = 0xFFFFFFFFUL;
    s->end = fsize(s);
    r->off = r->len = r->chans = r->flags = 0;
    r->format = r->rate = r->total = r->pos = r->bitrate = 0;
    if (r->bufsize < RD_MINBUF || r->size < sizeof(*r))
        return RDR_ERR;
    for (;;) {                          /* ID3v2 am Anfang, auch mehrere     */
        if (rdf(s, s->base, b, 10) < 10)
            return RDR_NOTMINE;
        if (b[0] != 'I' || b[1] != 'D' || b[2] != '3')
            break;
        s->base += ((u32)(b[6] & 0x7F) << 21 | (u32)(b[7] & 0x7F) << 14 |
                    (unsigned)(b[8] & 0x7F) << 7 | (b[9] & 0x7F)) + (b[5] & 0x10 ? 20 : 10);
    }
    if (l4(b) == ID('M','A','C',' ')) {
        s->kind = K_APE;
        rc = ape(s);
    } else if (b[0] == 'M' && b[1] == 'P' && b[2] == '+') {
        s->kind = K_MPC7;
        rc = mpc7(s);
    } else if (l4(b) == ID('M','P','C','K')) {
        s->kind = K_MPC8;
        rc = mpc8(s);
    } else
        return RDR_NOTMINE;
    if (rc)
        return rc;
    i = s->n ? (unsigned)(s->n / NKEY) + 1 : 1;
    s->step = i;
    rewind_(s);
    r->format = s->kind == K_APE ? ID('a','p','e',' ') : s->kind == K_MPC7 ? ID('m','p','c','7') :
                ID('m','p','c','8');
    r->rate = s->rate;
    r->chans = s->chans;
    r->total = s->total;
    r->bitrate = bitrate(s);
    r->flags = RF_PACKET | RF_SEEK;
    r->ntracks = 1;
    return RDR_OK;
}
static int r_track(S *s, struct rdr_req RD_FAR *r)
{
    struct rdr_track RD_FAR *q = (struct rdr_track RD_FAR *)r->buf;
    unsigned i;
    if (r->track)
        return RDR_ERR;
    for (i = 0; i < sizeof(*q); i++)
        r->buf[i] = 0;
    q->size = sizeof(*q);
    q->kind = RK_AUDIO;
    q->format = r->format = s->kind == K_APE ? ID('a','p','e',' ') : s->kind == K_MPC7 ?
                ID('m','p','c','7') : ID('m','p','c','8');
    q->tnum = 1;
    q->tden = q->rate = s->rate;
    q->total.lo = s->total;
    q->chans = s->chans;
    q->bits = s->bits;
    q->bitrate = bitrate(s);
    q->flags = RT_PACKET;
    r->off = sizeof(*q);
    if (s->kind == K_APE) {             /* WAVEFORMATEX: wegen der Bit je Wert */
        p4(r->buf + sizeof(*q), 0, 18);
        p4(r->buf + sizeof(*q) + 2, s->chans, 2);
        p4(r->buf + sizeof(*q) + 4, s->rate, 4);
        p4(r->buf + sizeof(*q) + 14, s->bits, 2);
        r->len = 18;
    } else
        r->len = 0;
    for (i = 0; i < s->exn; i++)
        r->buf[sizeof(*q) + r->len + i] = s->ex[i];
    r->len += s->exn;
    return RDR_OK;
}
static void setpts(S *s, struct rdr_req RD_FAR *r, u32 i)
{
    r->pts.lo = muldiv(i, s->per, 1) - s->lead;
    r->pts.hi = (long)r->pts.lo < 0 && !i ? 0xFFFFFFFFUL : 0;
}
static void r_next(S *s, struct rdr_req RD_FAR *r)
{
    unsigned n = 0, k;
    r->len = r->pflags = r->track = 0;
    if (!s->left) {
        if (!next(s)) {
            s->left = 0;
            r->pflags = CP_LAST;
            return;
        }
        r->pflags = CP_START | CP_PTS | CP_KEY;
        setpts(s, r, s->i - 1);
        for (; n < s->hn; n++)
            r->buf[n] = s->hd[n];
        s->hn = 0;
    }
    k = 0x7000 - n;
    if (s->left < k)
        k = (unsigned)s->left;
    k = rdf(s, s->pay, r->buf + n, k);
    s->pay += k;
    s->left = k ? s->left - k : 0;
    r->len = (u16)(n + k);
    if (!s->left)
        r->pflags |= CP_END;
    if (!r->len)
        r->pflags = CP_LAST;
}
static int r_seek(S *s, struct rdr_req RD_FAR *r)
{
    u32 i, k;
    if (r->track)
        return RDR_ERR;
    i = r->pts.hi & 0x80000000UL ? 0 : muldiv(r->pts.lo + s->lead, 1, s->per);
    if (s->n && i >= s->n)
        i = s->n - 1;
    k = s->kind == K_MPC7 ? 32 : s->kind == K_MPC8;
    i = i > k ? i - k : 0;
    if (s->kind == K_APE) {
        rewind_(s);
        s->i = i;
    } else if (i) {
        k = muldiv(i, 1, s->step);      /* Merkpunkt davor                   */
        if (k >= s->nk)
            k = s->nk ? s->nk - 1 : 0;
        if (s->i > i || s->i <= muldiv(k, s->step, 1)) {
            rewind_(s);
            if (s->nk) {
                s->i = muldiv(k, s->step, 1);
                s->pos = s->kp[(unsigned)k];
                s->cb = s->kb[(unsigned)k];
            }
        }
        while (s->i < i && next(s))
            ;
    } else
        rewind_(s);
    s->left = 0;
    s->hn = 0;
    setpts(s, r, s->i);
    return RDR_OK;
}

/* ---- Einsprung ----------------------------------------------------------- */
static void scpy(char RD_FAR *d, const char RD_FAR *t)
{
    while ((*d++ = *t++) != 0)
        ;
}
#ifndef __linux__
short __far __pascal __export RDRENTRY(struct rdr_req __far *r)
#else
short RDRENTRY(struct rdr_req *r)
#endif
{
    S *s = (S *)r->state;
    if (r->fn != RD_INFO)
        s->f.pace = r->size >= sizeof(*r) ? r->pace : 0;
    switch (r->fn) {
    case RD_INFO: {
        struct rdr_info RD_FAR *q = (struct rdr_info RD_FAR *)r->buf;
        q->abi = RDR_ABI;
        q->state = sizeof(struct st);
        scpy(q->name, "AT-DOS APE, Musepack");
        scpy(q->exts, "APE APL MAC MPC MP+ MPP");
        return RDR_OK; }
    case RD_OPEN:
        return (short)r_open(s, r);
    case RD_TRACK:
        return (short)r_track(s, r);
    case RD_NEXT:
        r_next(s, r);
        return RDR_OK;
    case RD_SEEKT:
        return (short)r_seek(s, r);
    case RD_SEEK:                       /* an den Anfang                     */
        rewind_(s);
        r->pos = 0;
        return RDR_OK;
    }
    return RDR_ERR;
}
