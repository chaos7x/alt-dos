/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * flv.c - Dateileser FLV.RDR (codec/reader.h 1.2, docs/MEDIEN.md): Filme fuer
 * den Flash-Spieler, auch mit den Kennungen des erweiterten FLV (HEVC, VP9 ...).
 * Nach "Video File Format Specification" Version 10.1.
 *
 * Die Zeiten stehen in Millisekunden da, ein Bild zaehlt nach seiner Zeit. Zum
 * Springen dient die Liste "keyframes" aus onMetaData; fehlt sie, laeuft der
 * Leser die Datei ab und merkt sich unterwegs bis zu 64 I-Bilder.
 *
 * Keine Variablen ausser struct st, keine Bibliothek (wie audio.c).
 */
#include "../reader.h"
#include "../muldiv.h"
typedef unsigned char u8;
typedef cod_u32 u32;
typedef unsigned short u16;
#define ID CODEC_ID
#include "vseq.h"

#define NONE    0xFFFFFFFFUL
#define NEG(x)  ((x) & 0x80000000UL)
#define NKEY    64

struct trk {
    u8  kind, code, pack;               /* RK_*; Zahl im Behaelter           */
    u32 format, fpos, flen;
    u32 rate;
    u16 chans, bits;
};
#include "rdfile.h"
struct st {
    u32 end, first;
    u16 ntrk;
    u8  vt, at;                         /* Spur, 0xFF = keine                */
    struct trk t[2];
    struct vseq v;
    u32 t0, last;                       /* Zeit von Bild 0; des letzten (ms) */
    u32 kpos, kn, ktim, ktn;            /* keyframes: Listen, Anzahl         */
    u32 dur, mrate;                     /* aus onMetaData: ms, Bilder / 1000 s */
    /* ein Stueck der Datei */
    u32 pos;                            /* naechstes                         */
    u32 tpos, pay, left, time;          /* Kopf, Inhalt; Zeit in ms          */
    u8  type, key, cfg, cur;            /* Spur                              */
    u32 fmt;                            /* Format laut Stueck                */
    u8  code, start;
    /* Merkpunkte */
    u16 nk;
    u32 step, kp[NKEY], kt[NKEY];
    u8  b[32];
    struct rdfile f;
};
#define S struct st RD_FAR
#define BUF u8 RD_FAR
#define FEND s->end
#include "rdfile.h"

static u32 b3(const u8 RD_FAR *p) { return (u32)p[0] << 16 | (unsigned)p[1] << 8 | p[2]; }
static u32 b4(const u8 RD_FAR *p) { return b3(p) << 8 | p[3]; }

static u32 four(const u8 RD_FAR *p)     /* Kennung im erweiterten FLV        */
{
    switch (b4(p)) {
    case 0x61766331UL: return ID('h','2','6','4');      /* avc1              */
    case 0x68766331UL: return ID('h','e','v','c');      /* hvc1              */
    case 0x76766331UL: return ID('v','v','c',' ');      /* vvc1              */
    case 0x76703038UL: return ID('v','p','8',' ');      /* vp08              */
    case 0x76703039UL: return ID('v','p','9',' ');      /* vp09              */
    case 0x61763031UL: return ID('a','v','0','1');      /* av01              */
    case 0x6D703461UL: return ID('a','a','c',' ');      /* mp4a              */
    case 0x4F707573UL: return ID('o','p','u','s');
    case 0x664C6143UL: return ID('f','l','a','c');
    case 0x61632D33UL: return ID('a','c','3',' ');
    case 0x65632D33UL: return ID('e','a','c','3');
    case 0x2E6D7033UL: return ID('m','p','3',' ');
    }
    return 0;
}
/* naechstes Stueck mit Bild oder Ton: type, fmt, key, cfg (Angaben fuer den
   Dekoder), time, pay, left. 0 = Ende */
static int tag(S *s)
{
    BUF *b = s->b;
    u32 n, cts;
    unsigned k, h, x;
    for (;;) {
        s->tpos = s->pos;
        if (s->pos >= s->end || rdf(s, s->pos, b, 20) < 12)
            return 0;
        n = b3(b + 1);
        s->type = b[0] & 31;
        if (b[0] & 0xC0 || (s->type != 8 && s->type != 9 && s->type != 18) || b3(b + 8)) {
            if (s->type != 15 && b[0] & 0xC0)
                return 0;               /* kaputt                            */
        }
        s->time = b3(b + 4) | (u32)b[7] << 24;
        s->pay = s->pos + 11;
        s->pos = s->pay + n + 4;
        if (s->pos < s->pay)
            return 0;
        s->left = n;
        if (n > s->end - s->pay)        /* abgeschnitten                     */
            s->left = n = s->end - s->pay;
        s->cfg = 0;
        s->key = 1;
        if (s->type == 18)
            return 1;
        if (b[0] & 0x20 || n < 2)
            continue;
        x = b[11];
        cts = 0;
        if (s->type == 8) {
            s->code = (u8)(x >> 4);
            h = 1;
            switch (s->code) {
            case 0: case 3: s->fmt = ID('p','c','m',' '); break;
            case 1:  s->fmt = ID('a','s','w','f'); break;
            case 2: case 14: s->fmt = ID('m','p','3',' '); break;
            case 4: case 5: case 6: s->fmt = ID('n','e','l','l'); break;
            case 7:  s->fmt = ID('a','l','a','w'); break;
            case 8:  s->fmt = ID('u','l','a','w'); break;
            case 10:
                s->fmt = ID('a','a','c',' ');
                s->cfg = !b[12];
                h = 2;
                break;
            case 11: s->fmt = ID('s','p','x',' '); break;
            case 9:                     /* erweitert                         */
                if (n < 5 || (x & 15) > 1)
                    continue;
                s->fmt = four(b + 12);
                s->cfg = !(x & 15);
                h = 5;
                break;
            default:
                continue;
            }
        } else if (s->type == 9) {
            k = x >> 4 & 7;
            if (k == 5)
                continue;               /* nur ein Befehl                    */
            s->key = k == 1 || k == 4;
            h = 1;
            if (x & 0x80) {
                k = x & 15;
                if (n < 5 || (k != 0 && k != 1 && k != 3))
                    continue;
                s->code = 0x80;
                s->fmt = four(b + 12);
                s->cfg = !k;
                h = 5;
                if (k == 1 && (s->fmt == ID('h','2','6','4') || s->fmt == ID('h','e','v','c') ||
                               s->fmt == ID('v','v','c',' '))) {
                    cts = b3(b + 16);
                    h = 8;
                }
            } else {
                s->code = (u8)(x & 15);
                switch (s->code) {
                case 2:  s->fmt = ID('f','l','v','1'); break;
                case 3:  s->fmt = ID('f','s','v','1'); break;
                case 4:  s->fmt = ID('v','p','6','f'); h = 2; break;
                case 5:  s->fmt = ID('v','p','6','a'); h = 2; break;
                case 6:  s->fmt = ID('f','s','v','2'); break;
                case 9:  s->fmt = ID('m','p','4','v'); break;
                case 7: case 12:
                    s->fmt = s->code == 7 ? ID('h','2','6','4') : ID('h','e','v','c');
                    if (b[12] > 1)
                        continue;       /* Ende der Folge                    */
                    s->cfg = !b[12];
                    cts = b3(b + 13);
                    h = 5;
                    break;
                default:
                    continue;
                }
            }
            if (cts & 0x800000UL)
                cts |= 0xFF000000UL;
            if (!s->cfg)
                s->time += cts;
        } else
            continue;
        if (n <= h || !s->fmt)
            continue;
        s->pay += h;
        s->left -= h;
        return 1;
    }
}

/* Gleitkommazahl (8 Byte) mal 1000 */
static u32 dbl(const u8 RD_FAR *p)
{
    u32 a = b4(p), m = b4(p + 4);
    unsigned e = (unsigned)(a >> 20) & 0x7FF;
    if (NEG(a) || e < 1023 - 20 || e > 1023 + 31)
        return 0;
    m = (a & 0xFFFFFUL) << 11 | m >> 21 | 0x80000000UL;
    if (e < 1023)
        return muldiv(m >> (1023 - e), 1000, 0x80000000UL);
    return muldiv(m, 1000, 0x80000000UL >> (e - 1023));
}
static int is(const u8 RD_FAR *a, unsigned n, const char RD_FAR *b)
{
    while (n && *b && *a == (u8)*b)
        a++, b++, n--;
    return !n && !*b;
}
/* onMetaData: verschachtelte Objekte flach lesen */
static void meta(S *s, BUF *b)
{
    u32 p = s->pay, e = s->pay + s->left, n;
    unsigned k, t, i;
    if (rdf(s, p, b, 14) < 14 || b[0] != 2 || !is(b + 3, 10, "onMetaData"))
        return;
    t = b[13];
    p += t == 8 ? 18 : 14;
    if (t != 8 && t != 3)
        return;
    for (i = 0; i < 2000 && p + 3 <= e; i++) {
        k = rdf(s, p, b, 64);
        n = (unsigned)b[0] << 8 | b[1];
        if (k < 3)
            return;
        if (!n && b[2] == 9) {          /* Ende eines Objekts                */
            p += 3;
            continue;
        }
        p += 2 + n;
        if (n > 40 || k < 2 + (unsigned)n) {
            b[2] = 0;                   /* keiner von unseren                */
            n = 1;
        }
        if (p >= e || rdf(s, p, b + 48, 14) < 1)
            return;
        t = b[48];
        p++;
        switch (t) {
        case 0:
            if (is(b + 2, (unsigned)n, "duration"))
                s->dur = dbl(b + 49);
            else if (is(b + 2, (unsigned)n, "framerate") || is(b + 2, (unsigned)n, "videoframerate"))
                s->mrate = dbl(b + 49);
            else if (is(b + 2, (unsigned)n, "width"))
                s->v.w = muldiv(dbl(b + 49), 1, 1000);
            else if (is(b + 2, (unsigned)n, "height"))
                s->v.h = muldiv(dbl(b + 49), 1, 1000);
            p += 8;
            break;
        case 1:  p++; break;
        case 2:  p += 2 + ((unsigned)b[49] << 8 | b[50]); break;
        case 3: case 5: case 6: break;
        case 8:  p += 4; break;
        case 10:
            t = is(b + 2, (unsigned)n, "filepositions") ? 1 : is(b + 2, (unsigned)n, "times") ? 2 : 0;
            n = b4(b + 49);
            p += 4;
            if (n > 0x100000UL || (n && b[53]))
                return;                 /* nur Listen von Zahlen             */
            if (t == 1)
                s->kpos = p, s->kn = n;
            else if (t == 2)
                s->ktim = p, s->ktn = n;
            p += (n << 3) + n;
            break;
        case 11: p += 10; break;
        case 12: p += 4 + b4(b + 49); break;
        default: return;
        }
    }
}

/* ms -> Bildnummer bzw. Werte */
static u32 stamp(S *s, unsigned t, u32 ms)
{
    if (s->t[t].kind == RK_VIDEO)
        return muldiv(ms, s->v.fnum << 1, muldiv(s->v.fden, 1000, 1)) + 1 >> 1;
    return muldiv(ms, s->t[t].rate, 1000);
}
static void setpts(S *s, struct rdr_req RD_FAR *r, unsigned t, u32 ms)
{
    ms -= s->t0;
    r->pts.hi = 0;
    if (NEG(ms)) {
        r->pts.lo = 0UL - stamp(s, t, 0UL - ms);
        if (r->pts.lo)
            r->pts.hi = NONE;
    } else
        r->pts.lo = stamp(s, t, ms);
}

/* Bildgroesse alter Dekoder aus dem ersten I-Bild */
static void oldsize(S *s, BUF *b)
{
    static const u16 RD_FAR sz[] = { 352, 288, 176, 144, 128, 96, 320, 240, 160, 120 };
    struct vbits k;
    unsigned n = rdf(s, s->pay, b, 32), i;
    u32 w = 0, h = 0;
    if (n < 16)
        return;
    if (s->fmt == ID('f','l','v','1')) {
        vinit(&k, b, n);
        for (i = 0; i < 30; i++) {      /* ohne die 00 00 03 von H.264       */
            k.z = 0;
            vbit(&k);
        }
        for (i = 0, w = 0; i < 3; i++)
            k.z = 0, w = w << 1 | vbit(&k);
        if (w < 2) {
            n = w ? 16 : 8;
            for (i = 0, w = 0; i < n; i++)
                k.z = 0, w = w << 1 | vbit(&k);
            for (i = 0; i < n; i++)
                k.z = 0, h = h << 1 | vbit(&k);
        } else if (w < 7) {
            i = (unsigned)w - 2 << 1;
            w = sz[i];
            h = sz[i + 1];
        }
    } else if (s->fmt == ID('f','s','v','1') || s->fmt == ID('f','s','v','2')) {
        w = (unsigned)(b[0] & 15) << 8 | b[1];
        h = (unsigned)(b[2] & 15) << 8 | b[3];
    } else if (s->fmt == ID('v','p','6','f') || s->fmt == ID('v','p','6','a')) {
        i = s->fmt == ID('v','p','6','a') ? 3 : 0;
        i += b[i] & 1 || !(b[i + 1] & 6) ? 4 : 2;       /* Lage der Teile    */
        h = (u32)b[i] << 4;
        w = (u32)b[i + 1] << 4;
    }
    if (w && h) {
        /* die Angabe in onMetaData darf Raender abschneiden, mehr nicht     */
        if (s->fmt == ID('v','p','6','f') || s->fmt == ID('v','p','6','a'))
            if (w - s->v.w < 16 && h - s->v.h < 16)
                return;
        s->v.w = w;
        s->v.h = h;
    }
}
static int r_open(S *s, struct rdr_req RD_FAR *r)
{
    BUF *b = r->buf;
    struct trk RD_FAR *t;
    unsigned n = 0, nv = 0, k;
    u32 lo = NONE, hi = 0, p, x;
    s->f.h = r->file;
    s->end = NONE;
    s->end = fsize(s);
    s->vt = s->at = 0xFF;
    if (r->size < sizeof(struct rdr_req) || r->bufsize < RD_MINBUF)
        return RDR_NOTMINE;
    if (rdf(s, 0, b, 13) < 13 || b[0] != 'F' || b[1] != 'L' || b[2] != 'V' || b4(b + 5) < 9)
        return RDR_NOTMINE;
    s->first = s->pos = b4(b + 5) + 4;
    /* Spuren: was bis zum 40. Bild bzw. in den ersten 4 MB vorkommt */
    while (n < 4000 && s->pos < 0x400000UL && tag(s)) {
        n++;
        if (s->type == 18) {
            meta(s, b);
            continue;
        }
        k = s->type == 9 ? s->vt : s->at;
        if (k == 0xFF) {
            k = s->ntrk++;
            if (s->type == 9)
                s->vt = (u8)k;
            else
                s->at = (u8)k;
            t = &s->t[k];
            t->kind = s->type == 9 ? RK_VIDEO : RK_AUDIO;
            t->format = s->fmt;
            t->code = s->code;
            t->pack = 1;
            if (s->type == 8) {
                k = s->b[11];
                t->rate = muldiv(44100UL, 1, 8U >> (k >> 2 & 3));
                t->chans = (k & 1) + 1;
                t->bits = k & 2 ? 16 : 8;
                switch (s->code) {
                case 2:  t->pack = 0; break;
                case 14: t->pack = 0; t->rate = 8000; break;
                case 4:  t->rate = 16000; t->chans = 1; break;
                case 5: case 7: case 8:
                    t->rate = 8000;
                    if (s->code != 5) {
                        t->bits = 8;
                        t->pack = 0;
                    }
                    break;
                case 11: t->rate = 16000; t->chans = 1; break;
                case 0: case 3: t->pack = 0; break;
                case 9:                 /* wahre Rate siehe unten            */
                    t->rate = 48000UL;
                    t->chans = 2;
                    t->pack = s->fmt != ID('a','c','3',' ') && s->fmt != ID('m','p','3',' ');
                }
            }
            k = s->type == 9 ? s->vt : s->at;
        }
        t = &s->t[k];
        if (s->cfg) {
            if (!t->flen && t->format == s->fmt) {
                t->fpos = s->pay;
                t->flen = s->left;
                k = rdf(s, s->pay, b, s->left > 2048 ? 2048 : (unsigned)s->left);
                if (s->fmt == ID('a','a','c',' ') && k >= 2) {
                    static const u16 RD_FAR ar[] = { 48000U, 44100U, 32000, 24000, 22050, 16000,
                                                     12000, 11025, 8000, 7350 };
                    k = (b[0] & 7) << 1 | b[1] >> 7;
                    t->rate = k == 0 ? 96000UL : k == 1 ? 88200UL : k == 2 ? 64000UL :
                              k < 13 ? ar[k - 3] : 44100UL;
                    t->chans = b[1] >> 3 & 15;
                    if (!t->chans || t->chans > 8)
                        t->chans = 2;
                } else if (s->fmt == ID('h','2','6','4') && k > 9 && b[5] & 31)
                    vsps264(&s->v, b + 9, k - 9);
                else if (s->fmt == ID('h','e','v','c') && k > 23) {
                    unsigned a, c = b[22], i = 23, m, l;
                    for (a = 0; a < c && i + 3 <= k; a++) {
                        n = b[i] & 63;
                        for (m = (unsigned)b[i + 1] << 8 | b[i + 2], i += 3; m && i + 2 <= k; m--) {
                            l = (unsigned)b[i] << 8 | b[i + 1];
                            i += 2;
                            if (n == 33 && l > 2 && l <= k - i)
                                vsps265(&s->v, b + i + 2, l - 2);
                            if (l > k - i)
                                l = k - i;
                            i += l;
                        }
                    }
                    n = 1;
                } else if (s->fmt == ID('f','l','a','c') && k >= 38 && b[0] == 'f') {
                    t->fpos += 8;       /* nur STREAMINFO                    */
                    t->flen = 34;
                    t->rate = b3(b + 18) >> 4;
                    t->chans = (b[20] >> 1 & 7) + 1;
                }
            }
            continue;
        }
        if (s->type == 9) {
            if (!nv && s->key)
                oldsize(s, b);
            if (!t->flen && s->code == 4 || s->code == 5) {     /* Raender   */
                t->fpos = s->tpos + 12;
                t->flen = 1;
            }
            if (nv && s->time < lo)
                lo = s->time;
            if (!nv)
                lo = hi = s->time;
            if (s->time > hi)
                hi = s->time;
            if (++nv >= 40 && s->at != 0xFF)
                break;
        } else if (nv >= 40)
            break;
    }
    if (!s->ntrk)
        return RDR_EMPTY;
    s->t0 = s->vt == 0xFF ? 0 : lo;
    if (s->vt != 0xFF) {                /* Bildrate                          */
        x = nv > 1 ? muldiv(hi - lo, 10000, nv - 1) : 0;
        if (s->mrate >= 1000 && s->mrate < 1000000UL) {
            p = muldiv(1000000000UL, 10, s->mrate);
            if (!x || (p > x ? p - x : x - p) < muldiv(x, 1, 8))
                x = p;
        }
        if (s->v.fnum) {                /* H.264 nennt sie genau             */
            p = muldiv(10000000UL, s->v.fden, s->v.fnum);
            if (x && (p > x ? p - x : x - p) > muldiv(x, 1, 8))
                s->v.fnum = 0;
        }
        if (!s->v.fnum)
            vsnap(x ? x : 400000UL, &s->v.fnum, &s->v.fden);
    }
    /* Laenge: das letzte Stueck, von hinten */
    for (p = s->end, k = 0; k < 200 && p > s->first && rdf(s, p - 4, b, 4) == 4; k++) {
        x = b4(b) + 4;
        if (x < 15 || x > p - s->first)
            break;
        p -= x;
        s->pos = p;
        if (!tag(s) || s->tpos != p)
            continue;
        if (s->type == (s->vt == 0xFF ? 8 : 9) && !s->cfg && s->time > s->last)
            s->last = s->time;
        if (s->last && k > 8)
            break;
    }
    if (!s->last && s->dur)
        s->last = s->dur + s->t0;
    s->pos = s->first;
    s->left = 0;
    s->nk = 1;
    s->kp[0] = s->first;
    s->step = 2000;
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
    struct trk RD_FAR *t;
    unsigned i;
    if (r->track >= s->ntrk || r->bufsize < sizeof(*q) + 0x2000)
        return RDR_ERR;
    t = &s->t[r->track];
    for (i = 0; i < sizeof(*q) + 64; i++)
        r->buf[i] = 0;
    q->size = sizeof(*q);
    q->kind = t->kind;
    q->id = t->code;
    q->format = t->format;
    q->flags = t->pack ? RT_PACKET : 0;
    r->off = sizeof(*q);
    r->len = 0;
    if (s->last > s->t0)
        q->total.lo = stamp(s, r->track, s->last - s->t0);
    i = t->flen > 0x1F00 ? 0x1F00 : (unsigned)t->flen;
    if (t->kind == RK_AUDIO) {
        q->tnum = 1;
        q->tden = q->rate = t->rate;
        q->chans = t->chans;
        q->bits = t->bits;
        if (t->format == ID('p','c','m',' ') || t->format == ID('a','l','a','w') ||
            t->format == ID('u','l','a','w')) {
            le(x, t->format == ID('p','c','m',' ') ? 1 : t->code - 1, 2);
            le(x + 2, t->chans, 2);
            le(x + 4, t->rate, 4);
            i = t->chans * (t->bits >> 3);
            le(x + 8, muldiv(t->rate, i, 1), 4);
            le(x + 12, i, 2);
            le(x + 14, t->bits, 2);
            r->len = 18;
        } else
            r->len = (u16)rdf(s, t->fpos, x, i);
        return RDR_OK;
    }
    q->total.lo++;
    q->tnum = q->fden = s->v.fden;
    q->tden = q->fnum = s->v.fnum;
    q->width = s->v.w;
    q->height = s->v.h;
    q->anum = s->v.anum ? s->v.anum : 1;
    q->aden = s->v.aden ? s->v.aden : 1;
    q->dur = 1;
    q->flags |= RT_VFR | RT_BMIH;
    le(x, 40, 4);
    le(x + 4, s->v.w, 4);
    le(x + 8, s->v.h, 4);
    le(x + 12, 1, 2);
    le(x + 14, 24, 2);
    le(x + 16, t->format, 4);
    r->len = (u16)(40 + rdf(s, t->fpos, x + 40, i));
    return RDR_OK;
}

static void r_next(S *s, struct rdr_req RD_FAR *r)
{
    unsigned n;
    r->len = r->pflags = 0;
    while (!s->left) {
        if (!tag(s)) {
            s->left = 0;
            r->pflags = CP_LAST;
            return;
        }
        s->cur = s->type == 9 ? s->vt : s->type == 8 ? s->at : 0xFF;
        if (s->cfg || s->cur == 0xFF || s->fmt != s->t[s->cur].format ||
            (r->mask && !(r->mask >> s->cur & 1))) {
            s->left = 0;
            continue;
        }
        s->start = 1;
    }
    r->track = s->cur;
    if (s->start) {
        r->pflags = CP_START | CP_PTS | (s->key ? CP_KEY : 0);
        setpts(s, r, s->cur, s->time);
        s->start = 0;
    }
    n = r->bufsize > 0x7000 ? 0x7000 : r->bufsize;
    if (s->left < n)
        n = (unsigned)s->left;
    n = rdf(s, s->pay, r->buf, n);
    s->pay += n;
    s->left = n ? s->left - n : 0;
    r->len = (u16)n;
    if (!n)
        r->pflags = CP_LAST;
    else if (!s->left)
        r->pflags |= CP_END;
}

/* letztes I-Bild bis ms (Zeit der Datei) ab dem naechsten Merkpunkt */
static u32 walk(S *s, u32 ms, u32 RD_FAR *at)
{
    unsigned i, k;
    u32 good;
    for (i = s->nk - 1; i && s->kt[i] > ms; i--)
        ;
    good = s->kp[i];
    *at = i ? s->kt[i] : s->t0;
    s->pos = good;
    while (tag(s)) {
        if (s->type != 9 || !s->key || s->cfg)
            continue;
        if (s->time > ms && s->time != s->t0)
            break;
        good = s->tpos;
        *at = s->time;
        if (s->time < s->kt[s->nk - 1] + s->step || s->tpos <= s->kp[s->nk - 1])
            continue;
        if (s->nk == NKEY) {
            for (i = k = 0; i < NKEY; i += 2, k++) {
                s->kp[k] = s->kp[i];
                s->kt[k] = s->kt[i];
            }
            s->nk = (u16)k;
            s->step <<= 1;
        }
        s->kp[s->nk] = s->tpos;
        s->kt[s->nk++] = s->time;
    }
    return good;
}
static int r_seek(S *s, struct rdr_req RD_FAR *r)
{
    u32 ms, i, t, p, good = 0, at = 0;
    if (r->track >= s->ntrk)
        return RDR_ERR;
    ms = NEG(r->pts.hi) ? 0 : r->pts.lo;
    if (s->t[r->track].kind == RK_VIDEO)        /* halbes Bild Spielraum     */
        ms = muldiv(ms + ms + 1, muldiv(s->v.fden, 500, 1), s->v.fnum);
    else
        ms = muldiv(ms, 1000, s->t[r->track].rate);
    ms += s->t0;
    s->left = 0;
    if (s->vt == 0xFF) {                /* nur Ton                           */
        good = s->first;
        s->pos = s->nk ? s->kp[0] : s->first;
        while (tag(s) && s->time <= ms)
            if (s->type == 8 && !s->cfg) {
                good = s->tpos;
                at = s->time;
            }
        s->left = 0;
        s->pos = good;
        setpts(s, r, r->track, at);
        return RDR_OK;
    }
    if (s->kn && s->kn == s->ktn) {
        for (i = 0; i < s->kn; i++) {
            if (rdf(s, s->ktim + (i << 3) + i, s->b, 9) < 9 || s->b[0] || dbl(s->b + 1) > ms)
                break;
        }
        for (; i && !good; i--) {       /* nur glauben, was stimmt           */
            t = s->kpos + (i - 1 << 3) + i - 1;
            if (rdf(s, t, s->b, 9) < 9)
                break;
            /* Zahl ohne die Tausend */
            p = b4(s->b + 1);
            t = p >> 20;
            if (t < 1023 || t > 1023 + 31)
                continue;
            p = ((p & 0xFFFFFUL) << 11 | b4(s->b + 5) >> 21 | 0x80000000UL) >> (unsigned)(1023 + 31 - t);
            s->pos = p;
            if (p < s->first || !tag(s) || s->tpos != p || s->type != 9)
                break;
            if (s->cfg || !s->key || s->time > ms)
                continue;
            good = p;
            at = s->time;
        }
    }
    if (!good)
        good = walk(s, ms, &at);
    s->pos = good;
    s->left = 0;
    setpts(s, r, r->track, at);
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
        scpy(q->name, "AT-DOS Flash-Video");
        scpy(q->exts, "FLV");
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
        s->pos = s->first;
        s->left = 0;
        r->pos = 0;
        return RDR_OK;
    }
    return RDR_ERR;
}
