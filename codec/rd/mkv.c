/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * mkv.c - Dateileser MKV.RDR (codec/reader.h 1.2, docs/MEDIEN.md): Matroska
 * und WebM (MKV, WEBM, MKA). Nach RFC 8794 (EBML) und RFC 9559 (Matroska).
 *
 * Gelesen wird der Reihe nach, wie die Datei liegt. Gesprungen wird ueber die
 * Liste Cues; fehlt sie, laeuft der Leser die Cluster ab. Zeiten rechnet er in
 * Zehntel-Millisekunden, ein Bild zaehlt nach seiner Zeit.
 *
 * Keine Variablen ausser struct st, keine Bibliothek (wie audio.c).
 */
#include "../reader.h"
#include "../muldiv.h"
typedef unsigned char u8;
typedef cod_u32 u32;
typedef unsigned short u16;
#ifdef __linux__
typedef int s32;
#else
typedef long s32;
#endif

#define NTRK    12
#define NONE    0xFFFFFFFFUL
#define ID CODEC_ID
#include "tags.h"

struct trk {
    u8  kind, pack, vfr, nstrip;        /* RK_*; einzelne Pakete; ...; so viele
                                           Byte fehlen vorn in jedem Paket   */
    u32 no, format, fpos, flen, dd;     /* Nummer; Angaben; Dauer in 100 ns  */
    u32 num, den;                       /* Bilddauer num/den Sekunden        */
    s32 ph;                             /* so viel (0,1 ms) liegt Bild n hinter
                                           n * Dauer, hoechstens eine halbe  */
    u32 rate, w, h, dw, dh;
    u16 chans, bits;
    u8  mkhdr;                          /* Kopf selbst bauen: HD_*           */
    u8  mkflt;                          /* PCM als Gleitkomma                */
    u8  strip[16];
};
enum { HD_NONE, HD_BMIH, HD_WFX, HD_AAC };
#define RD_BIG
#include "rdfile.h"
struct st {
    u32 end, seg, segend;               /* Inhalt des Segments; seg, first und
                                           fpos ab Dateianfang, sonst alles ab
                                           der Grundstelle (rdbase)          */
    u32 seglen;                         /* NONE = bis zum Dateiende          */
    u16 ntrk, vt;
    u32 scale;                          /* ns je Takt                        */
    u32 dur;                            /* in 0,1 ms                         */
    u32 cues, cuesh, cuelen, first;     /* Cues: Stelle (64 Bit), Laenge; erster
                                           Cluster                           */
    /* Lesen */
    u32 pos, clend, ct;                 /* naechstes Element, Ende des
                                           Clusters, seine Zeit in Takten    */
    u32 grend;                          /* Ende der BlockGroup               */
    u32 pay, left;                      /* Rest des Pakets                   */
    u32 bpts;                           /* Zeit des Blocks                   */
    u32 bend;                           /* Ende des Blocks                   */
    u16 lace, li;                       /* Pakete darin, das naechste        */
    u16 size[256];                      /* Laengen der Pakete                */
    u8  cur, cflags, head, wait;        /* head = so viel von strip fehlt noch */
    u8  bkey;
    struct trk t[NTRK];
    u8  b[32];
    struct rdfile f;
};
#define S struct st RD_FAR
#define T struct trk RD_FAR
#define BUF u8 RD_FAR
#define FEND s->end
#include "rdfile.h"

/* Element bei *p: Kennung; *n = Laenge (NONE = unbekannt), *p = Inhalt */
static u32 elem(S *s, u32 RD_FAR *p, u32 RD_FAR *n)
{
    BUF *b = s->b;
    u32 id, v;
    unsigned k = rdf(s, *p, b, 12), i, l, m;
    if (k < 2)
        return 0;
    for (l = 1, m = 0x80; l <= 4 && !(b[0] & m); l++, m >>= 1)
        ;
    if (l > 4 || k <= l)
        return 0;
    for (id = 0, i = 0; i < l; i++)
        id = id << 8 | b[i];
    b += l;
    k -= l;
    for (i = 1, m = 0x80; i <= 8 && !(b[0] & m); i++, m >>= 1)
        ;
    if (i > 8 || k < i)
        return 0;
    v = b[0] & (m - 1);
    m = v == m - 1;                     /* lauter Einsen: unbekannt          */
    for (l = 1; l < i; l++) {
        if (b[l] != 0xFF)
            m = 0;
        if (v >> 24)
            v = 0xFFFFFFFEUL;           /* ueber 4 GB                        */
        else
            v = v << 8 | b[l];
    }
    *p += (b - s->b) + i;
    *n = m ? NONE : v;
    return id;
}
/* Grundstelle geaendert: Ende des Segments von dort aus */
static void segs(S *s)
{
    s->segend = s->seglen == NONE || s->f.bh || s->f.bl > s->seg + s->seglen ? s->end :
                s->seg + s->seglen - s->f.bl;
}
/* weiter bei hi:lo der Datei */
static void go(S *s, u32 lo, u32 hi)
{
    s->pos = rdgo(s, lo, hi);
    segs(s);
    s->clend = s->grend = 0;
    s->lace = s->li = 0;
}
/* ganze Zahl mit n Byte (die unteren 32 Bit) */
static u32 num(S *s, u32 p, u32 n)
{
    u32 v = 0;
    unsigned i;
    if (n > 8 || rdf(s, p, s->b, (unsigned)n) < n)
        return 0;
    for (i = 0; i < n; i++)
        v = v << 8 | s->b[i];
    return v;
}
/* ebenso plus a mit 64 Bit, *hi = obere Haelfte */
static u32 num64(S *s, u32 p, u32 n, u32 a, u32 RD_FAR *hi)
{
    u32 v = num(s, p, n);
    a += v;
    *hi = (n > 4 ? num(s, p, n - 4) : 0) + (a < v);
    return a;
}
/* Gleitkommazahl -> ganze */
static u32 flt(S *s, u32 p, u32 n)
{
    u32 a, m;
    s32 e;
    a = num(s, p, n > 4 ? 4 : n);
    if (n == 4) {
        e = (s32)(a >> 23 & 255) - 127;
        m = (a & 0x7FFFFFUL) << 8 | 0x80000000UL;
    } else if (n == 8) {
        m = num(s, p + 4, 4);
        e = (s32)(a >> 20 & 0x7FF) - 1023;
        m = (a & 0xFFFFFUL) << 11 | m >> 21 | 0x80000000UL;
    } else
        return 0;
    if (e < 0)
        return 0;
    return e > 31 ? NONE : m >> (unsigned)(31 - e);
}
static u32 mul(u32 a, u32 b, u32 c) { return c ? muldiv(a, b, c) : 0; }
/* Takte -> 0,1 ms */
static u32 t10(S *s, u32 v) { return muldiv(v, s->scale, 100000UL); }

/* 0,1 ms -> Bildnummer bzw. Werte */
static u32 stamp(T *t, u32 v)
{
    if (t->kind == RK_VIDEO)
        return (muldiv(t->ph > 0 && v < (u32)t->ph ? 0 : v - (u32)t->ph, t->den * 2, muldiv(t->num, 10000, 1)) + 1) >> 1;
    return muldiv(v, t->rate, 10000);
}

static int is(const u8 RD_FAR *a, const char RD_FAR *b)
{
    while (*b)
        if (*a++ != (u8)*b++)
            return 0;
    return 1;
}
/* CodecID -> Format */
static void codec(S *s, T *t, const u8 RD_FAR *c, BUF *b)
{
    unsigned n;
    t->pack = 1;
    t->mkhdr = t->kind == RK_VIDEO ? HD_BMIH : HD_NONE;
    if (is(c, "V_MPEG4/ISO/AVC")) t->format = ID('h','2','6','4');
    else if (is(c, "V_DIRAC")) t->format = ID('d','r','a','c');
    else if (is(c, "V_MPEGH/ISO/HEVC")) t->format = ID('h','e','v','c');
    else if (is(c, "V_MPEGI/ISO/VVC")) t->format = ID('v','v','c',' ');
    else if (is(c, "V_MPEG4/MS/V3")) t->format = ID('d','i','v','3'), t->mkhdr = HD_NONE;
    else if (is(c, "V_MPEG4/ISO")) t->format = ID('m','p','4','v');
    else if (is(c, "V_MPEG1")) t->format = ID('m','p','g','2'); /* kann beides */
    else if (is(c, "V_MPEG2")) t->format = ID('m','p','g','2');
    else if (is(c, "V_VP8")) t->format = ID('v','p','8',' ');
    else if (is(c, "V_VP9")) t->format = ID('v','p','9',' '), t->flen = 0;
    else if (is(c, "V_AV1")) t->format = ID('a','v','0','1');
    else if (is(c, "V_THEORA")) t->format = ID('t','h','e','o');
    else if (is(c, "V_PRORES")) t->format = ID('p','r','o','r'), t->flen = 0;
    else if (is(c, "V_FFV1")) t->format = ID('f','f','v','1');
    else if (is(c, "V_MJPEG")) t->format = ID('m','j','p','g');
    else if (is(c, "V_REAL/RV10")) t->format = ID('r','v','1','0');
    else if (is(c, "V_REAL/RV20")) t->format = ID('r','v','2','0');
    else if (is(c, "V_REAL/RV30")) t->format = ID('r','v','3','0');
    else if (is(c, "V_REAL/RV40")) t->format = ID('r','v','4','0');
    else if (is(c, "V_MS/VFW/FOURCC") && rdf(s, t->fpos, b, 40) == 40) {
        t->format = vfour((u32)b[16] | (u32)b[17] << 8 | (u32)b[18] << 16 | (u32)b[19] << 24);
        t->mkhdr = HD_NONE;             /* steht schon da                    */
        t->vfr |= 2;                    /* RT_DTS                            */
        if (t->format == ID('d','i','v','3') || t->format == ID('m','p','4','2')) {
            t->fpos += 40;              /* wie AVI.RDR                       */
            t->flen -= 40;
            t->vfr &= 1;
        }
    } else if (is(c, "V_QUICKTIME") && rdf(s, t->fpos, b, 12) == 12) {
        t->format = vfour((u32)b[4] | (u32)b[5] << 8 | (u32)b[6] << 16 | (u32)b[7] << 24);
    } else if (is(c, "A_AAC")) {
        t->format = ID('a','a','c',' ');
        if (!t->flen)
            t->mkhdr = HD_AAC;
    } else if (is(c, "A_AC3")) t->format = ID('a','c','3',' '), t->pack = 0;
    else if (is(c, "A_EAC3")) t->format = ID('e','a','c','3');
    else if (is(c, "A_DTS")) t->format = ID('d','t','s',' ');
    else if (is(c, "A_TRUEHD")) t->format = ID('t','r','h','d');
    else if (is(c, "A_MLP")) t->format = ID('m','l','p',' ');
    else if (is(c, "A_MPEG/L3")) t->format = ID('m','p','3',' '), t->pack = 0;
    else if (is(c, "A_MPEG/L")) t->format = ID('m','p','2',' '), t->pack = 0;
    else if (is(c, "A_VORBIS")) t->format = ID('v','o','r','b');
    else if (is(c, "A_OPUS")) t->format = ID('o','p','u','s'), t->rate = 48000UL;
    else if (is(c, "A_FLAC")) {
        t->format = ID('f','l','a','c');
        if (t->flen >= 42)              /* "fLaC", Kopf, STREAMINFO          */
            t->fpos += 8, t->flen = 34;
    } else if (is(c, "A_ALAC")) t->format = ID('a','l','a','c'), t->mkhdr = HD_NONE;
    else if (is(c, "A_TTA")) t->format = ID('t','t','a','1'), t->mkhdr = HD_WFX;
    else if (is(c, "A_WAVPACK")) t->format = ID('w','v','p','k'), t->mkhdr = HD_WFX;
    else if (is(c, "A_REAL/COOK")) t->format = ID('c','o','o','k'), t->mkhdr = HD_WFX;
    else if (is(c, "A_REAL/SIPR")) t->format = ID('s','i','p','r'), t->mkhdr = HD_WFX;
    else if (is(c, "A_REAL/ATRC")) t->format = ID('a','t','r','3'), t->mkhdr = HD_WFX;
    else if (is(c, "A_REAL/14_4")) t->format = ID('r','a','1','4'), t->mkhdr = HD_WFX;
    else if (is(c, "A_REAL/28_8")) t->format = ID('r','a','2','8'), t->mkhdr = HD_WFX;
    else if (is(c, "A_PCM/INT/BIG")) t->format = ID('p','c','m','b'), t->mkhdr = HD_WFX, t->pack = 0;
    else if (is(c, "A_PCM/FLOAT")) t->format = ID('p','c','m',' '), t->mkhdr = HD_WFX, t->pack = 0,
        t->mkflt = 1;
    else if (is(c, "A_PCM")) t->format = ID('p','c','m',' '), t->mkhdr = HD_WFX, t->pack = 0;
    else if (is(c, "A_MS/ACM") && rdf(s, t->fpos, b, 18) >= 16) {
        n = b[0] | (unsigned)b[1] << 8;
        t->format = wtag(n);
        t->pack = t->format == ID('w','m','a','1') || t->format == ID('w','m','a','2') || n > 0x161;
        if (t->format == ID('a','a','c',' ') && t->flen > 18)
            t->fpos += 18, t->flen -= 18;
        if (t->format == ID('a','c','3',' '))
            t->pack = 0;
    }
    if (t->kind == RK_VIDEO && t->mkhdr == HD_BMIH && t->flen > 0xE00)
        t->flen = 0;
}

static void track(S *s, u32 p, u32 end, BUF *b)
{
    T *t = &s->t[s->ntrk];
    u32 id, n, q, e, cid = 0, ncid = 0;
    unsigned i, algo = 0xFF;
    if (s->ntrk == NTRK)
        return;
    for (i = 0; i < sizeof(*t); i++)
        ((BUF *)t)[i] = 0;
    t->chans = 1;
    t->rate = 8000;
    while (p < end && (id = elem(s, &p, &n)) != 0) {
        if (n > end - p)
            return;
        switch (id) {
        case 0xD7: t->no = num(s, p, n); break;
        case 0x83: i = (unsigned)num(s, p, n);
                   t->kind = i == 1 ? RK_VIDEO : i == 2 ? RK_AUDIO : 0; break;
        case 0x86: cid = p; ncid = n; break;
        case 0x63A2: t->fpos = p; t->flen = n; break;
        case 0x23E383UL:                /* DefaultDuration in ns             */
            t->dd = n > 4 && num(s, p, n - 4) ? 0 : muldiv(num(s, p, n), 1, 100);
            break;
        case 0xE0: case 0xE1:           /* Video, Audio: hinein              */
            for (q = p, e = p + n; q < e && (id = elem(s, &q, &n)) != 0; q += n)
                switch (id) {
                case 0xB0: t->w = num(s, q, n); break;
                case 0xBA: t->h = num(s, q, n); break;
                case 0x54B0: t->dw = num(s, q, n); break;
                case 0x54BA: t->dh = num(s, q, n); break;
                case 0xB5: t->rate = flt(s, q, n); break;
                case 0x9F: t->chans = (u16)num(s, q, n); break;
                case 0x6264: t->bits = (u16)num(s, q, n); break;
                }
            p = e;
            continue;
        case 0x6D80:                    /* ContentEncodings: nur weggelassene
                                           Anfaenge                          */
            for (q = p, e = p + n; q < e && (id = elem(s, &q, &n)) != 0; ) {
                if (id == 0x6240 || id == 0x5034) {
                    algo = 0;           /* Vorgabe: zlib                     */
                    continue;           /* hinein                            */
                }
                if (id == 0x4254)
                    algo = (unsigned)num(s, q, n);
                else if (id == 0x5035)
                    algo = 0;           /* verschluesselt                    */
                else if (id == 0x4255) {
                    if (n > sizeof(t->strip))
                        return;
                    t->nstrip = (u8)rdf(s, q, t->strip, (unsigned)n);
                }
                q += n;
            }
            p = e;
            continue;
        }
        p += n;
    }
    if (algo == 3)
        algo = 0xFF;
    else
        t->nstrip = 0;
    if (!t->kind || !cid || !t->no || algo != 0xFF)
        return;
    for (i = 0; i < 40; i++)
        b[i + 64] = 0;
    rdf(s, cid, b + 64, ncid > 39 ? 39 : (unsigned)ncid);
    codec(s, t, b + 64, b);
    if (t->kind == RK_AUDIO && (!t->rate || !t->chans))
        return;
    if (t->kind == RK_VIDEO && (!t->w || !t->h))
        return;
    if (t->kind == RK_VIDEO && s->vt == 0xFFFF)
        s->vt = s->ntrk;
    s->ntrk++;
}

/* Bilddauer: bekannte Raten genau, sonst in 10-us-Schritten. dd in 100 ns */
static void rate(T *t)
{
    static const u16 RD_FAR known[] = { 24, 25, 30, 50, 60, 48, 15, 12, 100, 120, 10 };
    unsigned i, k;
    u32 v, a;
    for (k = 0; k < 2; k++)
        for (i = 0; i < sizeof(known) / sizeof(known[0]); i++) {
            /* k = 0: n/1, k = 1: n * 1000 / 1001 */
            v = k ? muldiv(10010000UL, 1, known[i]) : muldiv(10000000UL, 1, known[i]);
            a = v > t->dd ? v - t->dd : t->dd - v;
            if (a <= muldiv(v, 1, 3000)) {
                t->num = k ? 1001 : 1;
                t->den = k ? muldiv(known[i], 1000, 1) : known[i];
                return;
            }
        }
    t->num = muldiv(t->dd, 1, 100);
    t->den = 100000UL;
    if (t->num > 400000UL)
        t->num = 400000UL;
    if (!t->num)
        t->num = 4000;
}

/* ---- Bloecke ------------------------------------------------------------- */
/* beschaedigte Stelle: beim naechsten Cluster weiter, 0 = keiner */
static int resync(S *s)
{
    u32 p = s->pos, end;
    unsigned i, k;
    if (p < s->clend && s->clend < s->segend) {
        s->pos = s->clend;
        s->clend = 0;
        return 1;
    }
    s->clend = 0;
    for (p++, end = s->segend - p > 0x1000000UL ? p + 0x1000000UL : s->segend; p < end; p += k - 3) {
        k = rdf(s, p, s->b, sizeof(s->b));
        if (k < 4)
            return 0;
        for (i = 0; i + 4 <= k; i++)
            if (s->b[i] == 0x1F && s->b[i + 1] == 0x43 && s->b[i + 2] == 0xB6 && s->b[i + 3] == 0x75) {
                s->pos = p + i;
                return 1;
            }
    }
    return 0;
}
/* naechsten Block suchen und auswerten: 1 = da (cur, lace, size, pay), 0 = Ende */
static int block(S *s, u32 mask)
{
    u32 p, n, id, q, k;
    unsigned i, j, v, fl, l;
    s32 d;
    for (;;) {
        if (s->pos >= s->clend && (k = rdroll(s, s->pos)) != 0) {
            s->pos -= k;
            s->clend = s->grend = 0;
            segs(s);
        }
        if (s->pos >= s->segend)
            return 0;
        p = s->pos;
        id = elem(s, &p, &n);
        if (!id || (id != 0x1F43B675UL && (n == NONE || n > s->segend - p ||
                    (s->pos < s->clend && n > s->clend - p)))) {
            if (id == 0xA3 && n != NONE && s->clend == s->segend)
                return 0;               /* letzter Block abgeschnitten       */
            if (!resync(s))
                return 0;
            continue;
        }
        if (s->pos >= s->clend && id != 0x1F43B675UL && id != 0xA3 && id != 0xA0 && id != 0xE7) {
            s->pos = p + n;             /* zwischen den Clustern             */
            continue;
        }
        if (id == 0x1F43B675UL) {       /* Cluster                           */
            s->clend = n == NONE || n > s->segend - p ? s->segend : p + n;
            s->pos = p;
            s->grend = 0;
            continue;
        }
        if (id == 0xE7) {
            s->ct = num(s, p, n);
            s->pos = p + n;
            continue;
        }
        if (id == 0xA0) {               /* BlockGroup: hinein                */
            s->grend = p + n;
            s->pos = p;
            continue;
        }
        s->pos = p + n;
        if (id != 0xA3 && id != 0xA1)
            continue;
        if (n < 5 || rdf(s, p, s->b, 12) < 5)
            continue;
        k = s->b[0] & 0x80 ? s->b[0] & 0x7F : (u32)(s->b[0] & 0x3F) << 8 | s->b[1];
        i = s->b[0] & 0x80 ? 1 : 2;
        for (j = 0; j < s->ntrk && s->t[j].no != k; j++)
            ;
        if (j == s->ntrk)
            continue;
        if (mask && !(mask >> j & 1)) {
            if (j == s->vt)             /* Bilder fehlen: weiter mit einem I-Bild */
                s->wait = 1;
            continue;
        }
        d = (s32)(short)(s->b[i] << 8 | s->b[i + 1]);
        fl = s->b[i + 2];
        s->cur = (u8)j;
        s->bend = p + n;
        q = p + i + 3;
        k = d < 0 && s->ct < (u32)-d ? 0 : s->ct + (u32)d;
        s->bpts = t10(s, k);
        s->bkey = (u8)(id == 0xA3 ? fl >> 7 : 1);
        if (id == 0xA1 && j == s->vt)   /* ein Bezug macht es abhaengig      */
            for (k = s->pos; k < s->grend && (id = elem(s, &k, &n)) != 0 && n != NONE; k += n)
                if (id == 0xFB)
                    s->bkey = 0;
        s->li = 0;
        s->lace = 1;
        fl &= 6;
        if (!fl) {
            s->pay = q;
            return 1;
        }
        rdf(s, q++, s->b, 1);
        s->lace = s->b[0] + 1;
        k = 0;                          /* Summe                             */
        if (fl == 4) {                  /* gleich lang                       */
            v = (unsigned)muldiv(s->bend - q, 1, s->lace);
            for (i = 0; i < s->lace; i++)
                s->size[i] = (u16)v;
        } else if (fl == 2) {           /* Xiph                              */
            for (i = 0; i + 1 < s->lace; i++) {
                v = 0;
                do {
                    if (rdf(s, q++, s->b, 1) < 1)
                        return 0;
                    v += s->b[0];
                } while (s->b[0] == 255);
                s->size[i] = (u16)v;
                k += v;
            }
        } else                          /* EBML: Unterschiede                */
            for (i = 0; i + 1 < s->lace; i++) {
                if (rdf(s, q, s->b, 4) < 4)
                    return 0;
                l = s->b[0] & 0x80 ? 1 : s->b[0] & 0x40 ? 2 : s->b[0] & 0x20 ? 3 : 4;
                v = s->b[0] & ((0x80 >> (l - 1)) - 1);
                for (j = 1; j < l; j++)
                    v = v << 8 | s->b[j];
                q += l;
                if (i)
                    v = s->size[i - 1] + v - ((1U << (7 * l - 1)) - 1);
                s->size[i] = (u16)v;
                k += s->size[i];
            }
        s->pay = q;
        if (k > s->bend - q)
            continue;
        if (fl != 4)
            s->size[s->lace - 1] = (u16)(s->bend - q - k);
        return 1;
    }
}

/* Laenge, wo sie nicht in der Datei steht: Zeiten in den letzten Clustern */
static void last_time(S *s)
{
    u32 back, from, first, k;
    if (s->f.zh) {                      /* die letzten 256 MB                */
        k = s->f.zl - 0x10000000UL;
        go(s, k, s->f.zh - (k > s->f.zl));
    }
    first = s->f.zh ? 0 : s->first;
    for (back = 0x100000UL; !s->dur && back <= 0x1000000UL; back <<= 2) {
        from = s->segend - first > back ? s->segend - back : first;
        s->pos = from;
        s->clend = 0;
        if (from != first && !resync(s))
            continue;
        while (block(s, 0))
            if (s->bpts > s->dur)
                s->dur = s->bpts;
        if (from == first)
            break;
    }
    go(s, s->first, 0);
}
static int r_open(S *s, struct rdr_req RD_FAR *r)
{
    BUF *b = r->buf;
    static const u16 RD_FAR fr[] = { 23976, 25000, 29970, 50000U, 59940U };
    u32 p, n, id, q, e, k, lo, hi, x;
    unsigned i, m;
    T *t;
    s->f.h = r->file;
    s->end = NONE;
    s->end = fsize(s);
    s->vt = 0xFFFF;
    s->scale = 1000000UL;
    if (r->size < sizeof(struct rdr_req) || r->bufsize < RD_MINBUF)
        return RDR_NOTMINE;
    p = 0;
    if (elem(s, &p, &n) != 0x1A45DFA3UL || n == NONE)
        return RDR_NOTMINE;
    p += n;
    while ((id = elem(s, &p, &n)) != 0 && id != 0x18538067UL) {
        if (n > s->end - p)
            return RDR_ERR;
        p += n;
    }
    if (!id)
        return RDR_ERR;
    s->seg = p;
    s->seglen = n == NONE || n > s->end - p ? NONE : n;
    segs(s);
    while (p < s->segend) {
        q = p;
        id = elem(s, &p, &n);
        if (!id)
            break;
        if (id == 0x1F43B675UL) {
            s->first = q;
            break;
        }
        if (n > s->segend - p)
            break;
        e = p + n;
        if (id == 0x1549A966UL) {       /* Info                              */
            u32 dp = 0, dn = 0;
            for (q = p; q < e && (id = elem(s, &q, &n)) != 0; q += n)
                if (id == 0x2AD7B1UL)
                    s->scale = num(s, q, n);
                else if (id == 0x4489)
                    dp = q, dn = n;
            if (!s->scale)
                s->scale = 1000000UL;
            if (dp)
                s->dur = t10(s, flt(s, dp, dn));
        } else if (id == 0x1654AE6BUL) {        /* Tracks                    */
            for (q = p; q < e && (id = elem(s, &q, &n)) != 0; q += n)
                if (id == 0xAE)
                    track(s, q, q + n, b);
        } else if (id == 0x1C53BB6BUL)
            s->cues = p, s->cuelen = n;
        else if (id == 0x114D9B74UL && !s->cues) {     /* SeekHead          */
            k = 0;
            for (q = p; q < e && (id = elem(s, &q, &n)) != 0; ) {
                if (id == 0x4DBB)
                    continue;           /* Seek: hinein                      */
                if (id == 0x53AB)
                    k = num(s, q, n);
                else if (id == 0x53AC && k == 0x1C53BB6BUL)
                    s->cues = num64(s, q, n, s->seg, &s->cuesh);
                q += n;
            }
        }
        p = e;
    }
    if (s->cues && !s->cuelen) {        /* aus dem SeekHead                  */
        q = p = rdgo(s, s->cues, s->cuesh);
        if (elem(s, &p, &n) == 0x1C53BB6BUL && n <= s->end - p) {
            s->cues += p - q;
            s->cuesh += s->cues < p - q;
            s->cuelen = n;
        }
        rdgo(s, 0, 0);
    }
    if (!s->ntrk || !s->first)
        return s->ntrk ? RDR_ERR : RDR_EMPTY;
    if (!s->dur)
        last_time(s);
    for (i = 0; i < s->ntrk; i++) {
        t = &s->t[i];
        if (t->kind != RK_VIDEO)
            continue;
        if (!t->dd) {                   /* aus den ersten Bildern schaetzen  */
            go(s, s->first, 0);
            for (m = 0, lo = NONE, hi = 0; m < 120 && block(s, 1UL << i); m++) {
                x = s->bpts;
                if (x < lo) lo = x;
                if (x > hi) hi = x;
            }
            t->dd = m > 1 ? muldiv(hi - lo, 1000, m - 1) : 400000UL;
            t->vfr |= 1;
            /* Millisekunden runden: 41,7 -> 24000/1001 */
            if (m > 20)
                for (m = 0; m < 5; m++) {
                    x = muldiv(1000000000UL, 10, fr[m]);
                    if ((x > t->dd ? x - t->dd : t->dd - x) < muldiv(x, 1, 300))
                        t->dd = x;
                }
        }
        rate(t);
        go(s, s->first, 0);             /* Lage im Bildraster, wegen des Runden */
        if (block(s, 1UL << i) && (x = muldiv(t->num, 10000, t->den)) != 0) {
            t->ph = (s32)(s->bpts - muldiv(muldiv(s->bpts, 1, x), x, 1));
            if ((u32)t->ph > x >> 1)
                t->ph -= (s32)x;
        }
    }
    go(s, s->first, 0);
    s->wait = 0;
    r->ntracks = s->ntrk;
    r->off = r->len = 0;
    r->flags = RF_SEEK;
    r->format = 0;
    return RDR_OK;
}

static void le(BUF *p, u32 v, unsigned n)
{
    while (n--) {
        *p++ = (u8)v;
        v >>= 8;
    }
}
static int r_track(S *s, struct rdr_req RD_FAR *r)
{
    struct rdr_track RD_FAR *q = (struct rdr_track RD_FAR *)r->buf;
    BUF *x = r->buf + sizeof(*q);
    T *t;
    unsigned i, n;
    if (r->track >= s->ntrk || r->bufsize < sizeof(*q) + 0x2000)
        return RDR_ERR;
    t = &s->t[r->track];
    for (i = 0; i < sizeof(*q) + 64; i++)
        r->buf[i] = 0;
    q->size = sizeof(*q);
    q->kind = t->kind;
    q->id = t->no;
    q->format = t->format;
    q->total.lo = s->dur ? stamp(t, s->dur) : 0;
    q->flags = t->pack ? RT_PACKET : 0;
    r->off = sizeof(*q);
    n = t->flen > 0x1F00 ? 0x1F00 : (unsigned)t->flen;
    if (t->kind == RK_AUDIO) {
        q->tnum = 1;
        q->tden = q->rate = t->rate;
        q->chans = t->chans;
        q->bits = t->bits;
        if (t->mkhdr == HD_WFX) {
            le(x, t->mkflt ? 3 : 1, 2);
            le(x + 2, t->chans, 2);
            le(x + 4, t->rate, 4);
            i = (unsigned)muldiv(t->chans, t->bits, 8);
            le(x + 8, muldiv(t->rate, i, 1), 4);
            le(x + 12, i, 2);
            le(x + 14, t->bits, 2);
            le(x + 16, n, 2);
            x += 18;
            r->len = 18;
        } else if (t->mkhdr == HD_AAC) {
            static const u32 RD_FAR ar[] = { 96000UL, 88200UL, 64000UL, 48000UL, 44100UL, 32000,
                                             24000, 22050, 16000, 12000, 11025, 8000 };
            for (i = 0; i < 11 && t->rate < ar[i]; i++)
                ;
            x[0] = (u8)(2 << 3 | i >> 1);
            x[1] = (u8)(i << 7 | t->chans << 3);
            r->len = 2;
            return RDR_OK;
        } else
            r->len = 0;
        r->len += (u16)rdf(s, t->fpos, x, n);
        return RDR_OK;
    }
    q->tnum = q->fden = t->num;
    q->tden = q->fnum = t->den;
    q->width = t->w;
    q->height = t->h;
    q->anum = q->aden = 1;
    if (t->dw && t->dh && (t->dw != t->w || t->dh != t->h) && t->dw < 16384 && t->dh < 16384 &&
        t->w < 16384 && t->h < 16384) {
        q->anum = muldiv(t->dw, t->h, 1);
        q->aden = muldiv(t->dh, t->w, 1);
    }
    q->dur = 1;
    if (t->vfr & 1)
        q->flags |= RT_VFR;
    if (t->vfr & 2)
        q->flags |= RT_DTS;
    r->len = 0;
    if (t->mkhdr == HD_BMIH) {
        le(x, 40, 4);
        le(x + 4, t->w, 4);
        le(x + 8, t->h, 4);
        le(x + 12, 1, 2);
        le(x + 14, 24, 2);
        le(x + 16, t->format, 4);
        r->len = 40;
        x += 40;
    }
    if (t->mkhdr == HD_BMIH || t->vfr & 2)
        q->flags |= RT_BMIH;
    r->len += (u16)rdf(s, t->fpos, x, n);
    return RDR_OK;
}

static void r_next(S *s, struct rdr_req RD_FAR *r)
{
    T *t;
    unsigned n, i;
    r->len = r->pflags = 0;
    while (!s->left) {
        if (s->li >= s->lace) {
            if (!block(s, r->mask)) {
                r->pflags = CP_LAST;
                return;
            }
            if (s->wait && s->cur == s->vt) {   /* nach dem Springen         */
                if (!s->bkey) {
                    s->lace = 0;
                    continue;
                }
                s->wait = 0;
            }
        }
        s->left = s->lace == 1 ? s->bend - s->pay : s->size[s->li];
        s->cflags = CP_START | (s->bkey || s->cur != s->vt ? CP_KEY : 0);
        if (!s->li) {
            s->cflags |= CP_PTS;
            r->pts.lo = stamp(&s->t[s->cur], s->bpts);
            r->pts.hi = 0;
        }
        s->li++;
        s->head = s->t[s->cur].nstrip;
    }
    t = &s->t[s->cur];
    r->track = s->cur;
    i = 0;
    if (s->head) {
        for (; i < s->head; i++)
            r->buf[i] = t->strip[i];
        s->head = 0;
    }
    n = (r->bufsize > 0x7000 ? 0x7000 : r->bufsize) - i;
    if (s->left < n)
        n = (unsigned)s->left;
    n = rdf(s, s->pay, r->buf + i, n);
    s->pay += n;
    s->left = n ? s->left - n : 0;
    if (!n) {
        r->pflags = CP_LAST;
        s->pos = s->segend;
        s->lace = 0;
        return;
    }
    r->len = (u16)(n + i);
    r->pflags = s->cflags;
    s->cflags = 0;
    if (!s->left)
        r->pflags |= CP_END;
}

/* letzten Cluster suchen, der hoechstens bei v (0,1 ms) beginnt und in dem die
   Bildspur mit einem I-Bild anfaengt; *at = dessen Zeit, *hi = obere Haelfte */
static u32 walk(S *s, u32 v, u32 RD_FAR *at, u32 RD_FAR *hi)
{
    u32 p = s->first, q, n, id, good = s->first, c, bl, gl, gh;
    go(s, p, 0);
    *at = 0;
    while (p < s->segend) {
        p -= rdroll(s, p);
        segs(s);
        c = q = p;
        id = elem(s, &q, &n);
        if (!id || n == NONE)
            break;
        p = q + n;
        if (id != 0x1F43B675UL)
            continue;
        s->pos = c;
        s->clend = 0;
        bl = s->f.bl;
        gl = c + bl;
        gh = s->f.bh + (gl < c);
        if (!block(s, s->vt == 0xFFFF ? 0 : 1UL << s->vt) || s->bpts > v)
            break;
        if (s->f.bl != bl)              /* block() hat nachgerueckt          */
            p -= s->f.bl - bl;
        if (s->bkey && s->pos <= p) {
            good = gl;
            *hi = gh;
            *at = s->bpts;
        }
    }
    return good;
}
static int r_seek(S *s, struct rdr_req RD_FAR *r)
{
    T *t;
    u32 v, p, e, q, qe, n, id, tm, no, cp, cph, cuend, good = 0, hi = 0, at = 0;
    unsigned vt = s->vt == 0xFFFF ? 0 : s->vt;
    if (r->track >= s->ntrk)
        return RDR_ERR;
    t = &s->t[r->track];
    v = r->pts.hi & 0x80000000UL ? 0 : r->pts.lo;
    v = t->kind == RK_VIDEO ? mul(v, muldiv(t->num, 10000, 1), t->den) + 5 : mul(v, 10000, t->rate);
    if (t->kind == RK_VIDEO && (t->ph >= 0 || v > (u32)-t->ph))
        v += (u32)t->ph;
    if (s->vt != 0xFFFF && s->t[s->vt].vfr & 2)         /* Reihenfolge der Datei */
        v = v > 1500 ? v - 1500 : 0;
    if (s->cuelen)
        for (p = rdgo(s, s->cues, s->cuesh), cuend = p + s->cuelen; p < cuend && (id = elem(s, &p, &n)) != 0; p = e) {
            e = p + n;
            if (id != 0xBB || n > cuend - p)
                continue;
            tm = no = 0;
            cp = NONE;
            cph = 0;
            for (q = p; q < e && (id = elem(s, &q, &n)) != 0; q += n)
                if (id == 0xB3)
                    tm = t10(s, num(s, q, n));
                else if (id == 0xB7) {
                    for (qe = q + n; q < qe && (id = elem(s, &q, &n)) != 0; q += n)
                        if (id == 0xF7)
                            no = num(s, q, n);
                        else if (id == 0xF1)
                            cp = num64(s, q, n, s->seg, &cph);
                    n = 0;
                    q = qe;
                    if (no == s->t[vt].no)
                        break;
                }
            if (no != s->t[vt].no || (cp == NONE && !cph))
                continue;
            if (tm > v)
                break;
            good = cp;
            hi = cph;
            at = tm;
        }
    if (!(good | hi)) {
        good = s->first;
        if (!s->cuelen)
            good = walk(s, v, &at, &hi);
    }
    go(s, good, hi);
    s->left = 0;
    s->lace = s->li = 0;
    s->wait = s->vt != 0xFFFF;
    r->pts.lo = stamp(t, at);
    r->pts.hi = 0;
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
        scpy(q->name, "AT-DOS Matroska");
        scpy(q->exts, "MKV WEBM MKA MK3D");
        return RDR_OK; }
    case RD_OPEN:
        return (short)r_open(s, r);
    case RD_TRACK: {                    /* die Angaben stehen vorn           */
        u32 lo = s->f.bl, hi = s->f.bh;
        short k;
        rdbase(s, 0, 0);
        k = (short)r_track(s, r);
        rdbase(s, lo, hi);
        return k; }
    case RD_NEXT:
        r_next(s, r);
        return RDR_OK;
    case RD_SEEKT:
        return (short)r_seek(s, r);
    case RD_SEEK:                       /* an den Anfang                     */
        go(s, s->first, 0);
        s->left = 0;
        s->lace = s->li = s->wait = 0;
        r->pos = 0;
        return RDR_OK;
    }
    return RDR_ERR;
}
