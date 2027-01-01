/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * rm.c - Dateileser RM.RDR (codec/reader.h 1.2, docs/MEDIEN.md): RealMedia
 * (RM, RMVB) und RealAudio (RA). Behaelter nach dem RMFF-Entwurf
 * draft-heftagaub-rmff-00; Anordnung der Bild- und Tonpakete nachgelesen in
 * libavformat/rmdec.c (FFmpeg, LGPL).
 *
 * Ein Bild liegt in Scheiben auf mehrere Pakete verteilt, dazwischen der Ton.
 * Der Dekoder will vorn die Liste aller Scheiben, also sucht der Leser sie erst
 * zusammen (vframe) und faehrt danach hinter dem ersten Paket fort; Scheiben
 * eines schon ausgegebenen Bildes uebergeht er. Der Ton ist verschachtelt: Eine
 * Gruppe von h Paketen wird gesammelt und in der Reihenfolge des Dekoders
 * wieder ausgegeben.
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
#define NTRK    4
#define STORE   13824U                  /* so viel Ton im Speicher sammeln   */
#define NH      128

enum { D_RAW, D_INT4, D_GENR, D_SIPR, D_VBR };
struct trk {
    u8  kind, deint, swap, raw;         /* raw: Pakete ohne feste Laenge     */
    u16 id;
    u32 format, fpos, flen, bitrate;
    u32 rate;
    u16 chans, w, h, sps, align, cfs;
};
#include "rdfile.h"
struct st {
    u32 end, first;
    u16 ntrk;
    u8  vt, at, old, wantkey;
    struct trk t[NTRK];
    u32 vw, vh, fnum, fden, t0, dur;
    u32 idx, idxn;                      /* Liste der Einspruenge             */
    /* Paket */
    u32 pos, ppos, pay, plen, ts;
    u8  tr, pfl;
    /* Bild */
    u32 vp, vl, vts, vpos;              /* Rest des Pakets                   */
    u16 pic, ns, si;                    /* Scheiben, die naechste            */
    u32 sp[NH], total, so, fts;         /* Lage; in der Scheibe; Zeit        */
    u16 sl[NH];
    u8  key, ving, big;
    u32 biglen;                         /* ein Bild am Stueck                */
    u32 kdts;                           /* letztes I/P-Bild                  */
    u16 kpts;
    /* Ton */
    u16 y, nos, ak, an, alen;           /* Pakete der Gruppe; Bloecke        */
    u8  astart, atr;
    u32 ats, ap[NH];
    u16 vb[16];
    /* Merkpunkte */
    u16 nk;
    u32 step, kp[NKEY], kt[NKEY];
    u8  b[32], store[STORE];
    struct rdfile f;
};
#define S struct st RD_FAR
#define BUF u8 RD_FAR
#define FEND s->end
#include "rdfile.h"

static unsigned b2(const u8 RD_FAR *p) { return (unsigned)p[0] << 8 | p[1]; }
static u32 b4(const u8 RD_FAR *p) { return (u32)b2(p) << 16 | b2(p + 2); }
static u32 g4(S *s, u32 p) { return rdf(s, p, s->b, 4) == 4 ? b4(s->b) : 0; }

/* naechstes Paket einer bekannten Spur: tr, pfl, ts, pay, plen. 0 = Ende */
static int pkt(S *s)
{
    BUF *b = s->b;
    unsigned i, n;
    u32 lost = 0;
    struct trk RD_FAR *t;
    if (s->old) {
        t = &s->t[0];
        n = t->w;
        if (s->pos >= s->end)
            return 0;
        s->ppos = s->pay = s->pos;
        i = t->deint == D_RAW ? n : (unsigned)muldiv(n, t->h, 1);
        lost = s->pos - s->first;
        s->pfl = lost == muldiv(muldiv(lost, 1, i), i, 1) ? 2 : 0;
        s->ts = muldiv(s->pos - s->first, 8000, t->bitrate);
        s->plen = s->end - s->pos < n ? s->end - s->pos : n;
        s->pos += n;
        s->tr = 0;
        return 1;
    }
    for (;;) {
        if (s->pos + 12 > s->end || rdf(s, s->pos, b, 12) < 12)
            return 0;
        if (b4(b) == 0x494E4458UL)      /* INDX: dahinter kommt nichts mehr  */
            return 0;
        if (b4(b) == 0x44415441UL) {    /* DATA                              */
            s->pos += 18;
            continue;
        }
        n = b2(b + 2);
        for (i = 0; i < s->ntrk && s->t[i].id != b2(b + 4); i++)
            ;
        if (b2(b) || n < 12 || (i == s->ntrk && lost)) {
            if (++lost > 0x40000UL)
                return 0;
            s->pos++;                   /* kaputt: weitersuchen              */
            continue;
        }
        lost = 0;
        s->ppos = s->pos;
        s->pos += n;
        if (i == s->ntrk || b[10] >> 1 > 1 || n == 12)
            continue;                   /* andere Guete, unbekannt           */
        s->ts = b4(b + 6);
        s->pfl = b[11];
        s->tr = (u8)i;
        s->pay = s->ppos + 12;
        s->plen = n - 12;
        if (s->pay >= s->end)
            return 0;
        if (s->plen > s->end - s->pay)
            s->plen = s->end - s->pay;
        return 1;
    }
}

/* Zahl mit 14 oder 30 Bit */
static unsigned num(const u8 RD_FAR *p, u32 RD_FAR *v)
{
    unsigned n = b2(p) & 0x7FFF;
    if (n >= 0x4000) {
        *v = n - 0x4000;
        return 2;
    }
    *v = (u32)n << 16 | b2(p + 2);
    return 4;
}
struct sl {
    unsigned type, seq, pic, h;
    u32 len, pos;
};
/* Kopf einer Scheibe; 0 = kaputt */
static int slice(S *s, u32 p, u32 l, struct sl RD_FAR *q)
{
    BUF *b = s->b;
    unsigned n = rdf(s, p, b, 16), k = 1;
    q->type = b[0] >> 6;
    q->seq = q->pic = 0;
    q->len = q->pos = 0;
    if (n > l)
        n = (unsigned)l;
    if (n < 2)
        return 0;
    if (q->type != 3)
        q->seq = b[k++];
    if (q->type != 1) {
        k += num(b + k, &q->len);
        k += num(b + k, &q->pos);
        q->pic = b[k++];
    }
    q->h = k;
    return k < n;
}
/* Rest des Bildpakets (vp, vl): 1 = ein Bild steht bereit (sp, sl, ns), quick:
   nur Zeit und Art */
static int vframe(S *s, int quick)
{
    struct sl RD_FAR *q = (struct sl RD_FAR *)(s->b + 16);
    u32 save, n, p, l;
    unsigned k, vt = s->vt, i, ty, seq, pic;
    u32 total;
    BUF *b = s->b;
    struct sl h;
    q = (struct sl RD_FAR *)&h;
    if (!slice(s, s->vp, s->vl, q)) {
        s->vl = 0;
        return 0;
    }
    s->vp += h.h;
    s->vl -= h.h;
    s->fts = s->vts;
    s->big = 0;
    s->ns = 0;
    if (h.type & 1) {                   /* ganzes Bild                       */
        n = s->vl;
        if (h.type == 3) {
            n = h.len;
            s->fts = h.pos;
            if (n > s->vl || !n) {
                s->vl = 0;
                return 0;
            }
        }
        s->big = 1;
        s->biglen = n;
        s->sp[0] = s->vp;
        s->ns = 1;
        s->total = n;
        s->vp += n;
        s->vl -= n;
    } else {
        n = h.type == 2 && h.pos < s->vl ? h.pos : s->vl;
        s->sp[0] = s->vp;
        s->sl[0] = (u16)n;
        s->vp += n;
        s->vl -= n;
        if ((h.seq & 0x7F) != 1 || !n)  /* schon ausgegeben oder ohne Anfang */
            return 0;
        s->ns = 1;
        s->total = n;
        if (!quick && h.type == 0 && n != h.len) {
            total = h.len;
            pic = h.pic;
            save = s->pos;
            for (i = 0; i < 800 && s->ns < NH - 1 && s->total < total && pkt(s); i++) {
                if (s->tr != vt)
                    continue;
                p = s->pay;
                l = s->plen;
                if (!slice(s, p, l, q))
                    continue;
                ty = h.type;
                seq = h.seq;
                if (ty & 1 || (seq & 0x7F) == 1 || h.pic != pic)
                    break;
                l -= h.h;
                if (ty == 2 && h.pos < l)
                    l = h.pos;
                if (!l)
                    break;
                s->sp[s->ns] = p + h.h;
                s->sl[s->ns++] = (u16)l;
                s->total += l;
                if (ty == 2)
                    break;
            }
            s->pos = save;
        }
    }
    /* Art und bei RealVideo 3/4 die Zeit aus dem Kopf des Bildes */
    if (rdf(s, s->sp[0], b, 4) < 4)
        return 0;
    p = b4(b);
    n = s->t[vt].format;
    if (n == ID('r','v','1','0'))
        s->key = !(b[0] >> 6 & 1);
    else if (n == ID('r','v','2','0'))
        s->key = b[0] < 0x80;
    else if (n == ID('r','v','3','0') || n == ID('r','v','4','0')) {
        ty = (unsigned)(p >> (n == ID('r','v','3','0') ? 27 : 29)) & 3;
        k = (unsigned)(p >> (n == ID('r','v','3','0') ? 7 : 6)) & 0x1FFF;
        s->key = ty < 2;
        if (ty != 3) {
            s->kdts = s->fts;
            s->kpts = (u16)k;
        } else
            s->fts = s->kdts - ((s->kpts - k) & 0x1FFF);
    } else
        s->key = s->pfl >> 1 & 1;
    return 1;
}
static void vpacket(S *s)
{
    s->vp = s->pay;
    s->vl = s->plen;
    s->vts = s->ts;
    s->vpos = s->ppos;
}

/* Tonpaket aufnehmen; 1 = es gibt etwas auszugeben (an Bloecke zu alen) */
static int apacket(S *s)
{
    struct trk RD_FAR *t = &s->t[s->tr];
    unsigned i, n;
    s->ak = 0;
    s->astart = 1;
    s->atr = s->tr;
    switch (t->deint) {
    case D_RAW:
        s->ap[0] = s->pay;
        s->ats = s->ts;
        s->alen = t->align ? t->align : s->plen > 0x7000 ? 0x7000 : (u16)s->plen;
        s->an = (u16)muldiv(s->plen, 1, s->alen);
        return s->an != 0;
    case D_VBR:
        n = rdf(s, s->pay, s->b, 2) == 2 ? s->b[1] >> 4 : 0;
        for (i = 0; i < n; i++)
            s->vb[i] = rdf(s, s->pay + 2 + i + i, s->b, 2) == 2 ? b2(s->b) : 0;
        s->ap[0] = s->pay + 2 + n + n;
        s->ats = s->ts;
        s->an = (u16)n;
        return n != 0;
    }
    if (s->pfl & 2)
        s->y = s->nos = 0;
    else if (s->nos) {                  /* nach einem Sprung: Anfang abwarten */
        if (++s->nos <= t->h)
            return 0;
        s->y = s->nos = 0;
    }
    if (s->plen < t->w) {
        s->nos = 1;
        return 0;
    }
    if (!s->y)
        s->ats = s->ts;
    s->ap[s->y] = s->pay;
    if (muldiv(t->w, t->h, 1) <= STORE)
        rdf(s, s->pay, s->store + s->y * t->w, t->w);
    if (++s->y < t->h)
        return 0;
    s->y = 0;
    s->alen = t->deint == D_SIPR ? t->align : t->deint == D_INT4 ? t->cfs : t->sps;
    s->an = (u16)muldiv(t->w, t->h, s->alen);
    return 1;
}
static void agrp(S *s, unsigned y, unsigned o, BUF *d, unsigned n)
{
    struct trk RD_FAR *t = &s->t[s->atr];
    if (muldiv(t->w, t->h, 1) <= STORE)
        rdcopy(d, s->store + y * t->w + o, n);
    else
        rdf(s, s->ap[y] + o, d, n);
}
/* Block k der Gruppe */
static void ablock(S *s, unsigned k, BUF *d)
{
    static const u8 RD_FAR sw[38][2] = {
        { 0, 63 }, { 1, 22 }, { 2, 44 }, { 3, 90 }, { 5, 81 }, { 7, 31 }, { 8, 86 }, { 9, 58 },
        { 10, 36 }, { 12, 68 }, { 13, 39 }, { 14, 73 }, { 15, 53 }, { 16, 69 }, { 17, 57 },
        { 19, 88 }, { 20, 34 }, { 21, 71 }, { 24, 46 }, { 25, 94 }, { 26, 54 }, { 28, 75 },
        { 29, 50 }, { 32, 70 }, { 33, 92 }, { 35, 74 }, { 38, 85 }, { 40, 56 }, { 42, 87 },
        { 43, 65 }, { 45, 59 }, { 48, 79 }, { 49, 93 }, { 51, 89 }, { 55, 95 }, { 61, 76 },
        { 67, 83 }, { 77, 80 } };
    struct trk RD_FAR *t = &s->t[s->atr];
    unsigned h = t->h, m, i, c, bs, j;
    u32 x, g;
    if (t->deint == D_INT4) {
        agrp(s, k % h, k / h * t->cfs, d, t->cfs);
        return;
    }
    if (t->deint == D_GENR) {
        m = k % h;
        c = h + 1 >> 1;
        m = m < c ? m << 1 : (m - c << 1) + 1;
        agrp(s, m, k / h * t->sps, d, t->sps);
        return;
    }
    /* SIPR: 96 Teile aus je bs halben Byte, 38 Paare vertauscht */
    g = muldiv(t->w, h, 1);
    bs = (unsigned)muldiv(g, 2, 96);
    x = muldiv(k, t->align, 1) << 1;
    for (j = 0; j < t->align << 1; j++, x++) {
        m = bs ? (unsigned)muldiv(x, 1, bs) : 96;
        c = m < 96 ? (unsigned)(x - muldiv(m, bs, 1)) : 0;
        for (i = 0; m < 96 && i < 38; i++)
            if (sw[i][0] == m || sw[i][1] == m) {
                m = sw[i][sw[i][0] == m];
                break;
            }
        g = m < 96 ? muldiv(m, bs, 1) + c : x;
        i = (unsigned)muldiv(g >> 1, 1, t->w);
        agrp(s, i, (unsigned)((g >> 1) - muldiv(i, t->w, 1)), s->b, 1);
        c = g & 1 ? s->b[0] >> 4 : s->b[0] & 15;
        if (j & 1)
            d[j >> 1] |= (u8)(c << 4);
        else
            d[j >> 1] = (u8)c;
    }
}

/* ---- Oeffnen ------------------------------------------------------------- */
static u32 lower4(const u8 RD_FAR *p)
{
    unsigned i;
    u32 v = 0;
    for (i = 4; i--; )
        v = v << 8 | (p[i] >= 'A' && p[i] <= 'Z' ? p[i] | 32 : p[i]);
    return v;
}
/* Beschreibung einer Tonspur ab p (".ra" 253); 0 = unbekannt */
static int audio(S *s, struct trk RD_FAR *t, u32 p, u32 e, BUF *b)
{
    static const u8 RD_FAR sub[] = { 29, 19, 37, 20 };
    unsigned v, k, fl;
    u32 n, d;
    if (rdf(s, p, b, 128) < 40)
        return 0;
    v = b2(b + 4);
    t->kind = RK_AUDIO;
    t->bitrate = 8000;
    if (v == 3) {
        t->format = ID('r','a','1','4');
        t->rate = 8000;
        t->chans = 1;
        t->align = 20;
        t->w = 1000;
        t->h = 1;
        s->first = p + 8 + b2(b + 6);
        return 1;
    }
    if (v != 4 && v != 5)
        return 0;
    s->first = p + 16 + b4(b + 18);
    fl = b2(b + 22);
    t->cfs = (u16)b4(b + 24);
    n = b4(b + 32);
    t->h = b2(b + 40);
    t->w = b2(b + 42);
    t->sps = b2(b + 44);
    k = v == 5 ? 54 : 48;
    t->rate = b2(b + k);
    t->chans = b2(b + k + 6);
    k += 8;
    if (v == 5) {
        d = lower4(b + k);
        t->format = lower4(b + k + 4);
        k += 8;
    } else {
        d = lower4(b + k + 1);
        k += 1 + b[k];
        if (k > 100)
            return 0;
        t->format = lower4(b + k + 1);
        k += 1 + b[k];
        if (k > 110)
            return 0;
    }
    if (n)
        t->bitrate = muldiv(n, 8, 60);
    if (!t->rate || !t->chans || t->chans > 8 || !t->w || !t->h || t->h > NH)
        return 0;
    t->deint = d == ID('i','n','t','4') ? D_INT4 : d == ID('g','e','n','r') ? D_GENR :
               d == ID('s','i','p','r') ? D_SIPR :
               d == ID('v','b','r','f') || d == ID('v','b','r','s') ? D_VBR : D_RAW;
    k += v == 5 ? 4 : 3;
    t->fpos = p + k + 4;
    t->flen = b4(b + k);
    if (t->flen > 0x1000 || t->fpos + t->flen > e)
        t->flen = 0;
    switch (t->format) {
    case ID('l','p','c','j'):
        t->format = ID('r','a','1','4');
        t->align = 20;
        t->deint = D_RAW;
        t->flen = 0;
        break;
    case ID('2','8','_','8'):
        t->format = ID('r','a','2','8');
        t->align = t->cfs;
        t->flen = 0;
        break;
    case ID('d','n','e','t'):
        t->format = ID('a','c','3',' ');
        t->swap = 1;
        t->align = 2;
        t->flen = 0;
        break;
    case ID('c','o','o','k'):
        t->align = t->sps;
        break;
    case ID('a','t','r','c'):
        t->format = ID('a','t','r','3');
        t->align = t->sps;
        break;
    case ID('s','i','p','r'):
        if (fl > 3)
            return 0;
        t->align = sub[fl];
        break;
    case ID('r','a','a','c'): case ID('r','a','c','p'):
        t->format = ID('a','a','c',' ');
        t->raw = 1;
        if (t->flen) {
            t->fpos++;
            t->flen--;
        }
        t->align = 1;
        if (t->flen >= 2 && rdf(s, t->fpos, b, 2) == 2) {
            k = b[1] >> 3 & 15;
            if (k && k < 7)
                t->chans = k;
        }
        break;
    default:
        return 0;
    }
    if (!t->align || t->align > 0x1000)
        return 0;
    if (t->deint == D_INT4)
        return t->h > 1 && t->cfs && muldiv(t->cfs, t->h, 1) == (u32)t->w << 1;
    if (t->deint == D_GENR)
        return t->sps && t->sps <= t->w && !(t->w % t->sps);
    return 1;
}
/* RealAudio Lossless: eigener Kopf "LSD:", Pakete ohne Umstellung */
static int ralf(S *s, struct trk RD_FAR *t, u32 p, u32 e, BUF *b)
{
    if (e - p < 24 || e - p > 256 || rdf(s, p, b, 24) < 24)
        return 0;
    t->kind = RK_AUDIO;
    t->format = ID('r','a','l','f');
    t->chans = (u16)b2(b + 8);
    t->rate = b4(b + 12);
    t->raw = 1;
    t->deint = D_RAW;
    t->fpos = p;
    t->flen = e - p;
    return t->rate >= 1000 && t->chans && t->chans <= 2;
}
static int video(S *s, struct trk RD_FAR *t, u32 p, u32 e, BUF *b)
{
    u32 f;
    if (rdf(s, p, b, 26) < 26 || b4(b + 4) != 0x5649444FUL)     /* VIDO      */
        return 0;
    f = lower4(b + 8);
    t->format = f == ID('r','v','t','r') ? ID('r','v','2','0') :
                f == ID('r','v','1','3') ? ID('r','v','1','0') : f;
    if ((t->format & 0xFFFF) != ('r' | 'v' << 8))
        return 0;
    t->kind = RK_VIDEO;
    s->vw = b2(b + 12);
    s->vh = b2(b + 14);
    s->fnum = b4(b + 22);               /* 16.16                             */
    t->fpos = p + 26;
    t->flen = e > p + 26 ? e - p - 26 : 0;
    if (t->flen > 256)
        t->flen = 256;
    return s->vw && s->vh;
}
static int r_open(S *s, struct rdr_req RD_FAR *r)
{
    BUF *b = r->buf;
    struct trk RD_FAR *t;
    u32 p, n, q, idx = 0, data = 0, lo = NONE, hi = 0, x, e;
    unsigned i, k, nv = 0, cut = 0;
    s->f.h = r->file;
    s->end = NONE;
    s->end = fsize(s);
    s->vt = s->at = 0xFF;
    if (r->size < sizeof(struct rdr_req) || r->bufsize < RD_MINBUF)
        return RDR_NOTMINE;
    if (rdf(s, 0, b, 16) < 16)
        return RDR_NOTMINE;
    if (b4(b) == 0x2E7261FDUL) {        /* .ra, nur Ton                      */
        s->old = 1;
        if (!audio(s, &s->t[0], 0, s->end, b) || s->first >= s->end || !s->t[0].bitrate ||
            s->t[0].deint == D_VBR)
            return RDR_EMPTY;
        t = &s->t[0];
        if (t->format == ID('r','a','1','4'))
            t->bitrate = 8000;
        else if (t->format == ID('r','a','2','8') && t->cfs)
            t->bitrate = muldiv(t->cfs, t->rate, 20);     /* 160 Werte je Block */
        s->ntrk = 1;
        s->at = 0;
        s->pos = s->first;
        s->dur = muldiv(s->end - s->first, 8000, t->bitrate);
    } else {
        if (b4(b) != 0x2E524D46UL && b4(b) != 0x2E524D50UL)     /* .RMF .RMP */
            return RDR_NOTMINE;
        p = b4(b + 4);
        for (k = 0; k < 64 && p + 10 <= s->end && rdf(s, p, b, 64) >= 10; k++) {
            x = b4(b);
            n = b4(b + 4);
            if (x == 0x44415441UL) {    /* DATA                              */
                data = p + (b2(b + 8) == 2 ? 30 : 18);
                cut = p + n > s->end || p + n < p;
                break;
            }
            if (n < 10 || p + n < p)
                break;
            if (x == 0x50524F50UL) {    /* PROP                              */
                s->dur = b4(b + 30);
                idx = b2(b + 8) ? b4(b + 42) : b4(b + 38);
            } else if (x == 0x4D445052UL && s->ntrk < NTRK) {   /* MDPR      */
                t = &s->t[s->ntrk];
                t->id = b2(b + 10);
                x = b4(b + 16);
                q = p + 40;             /* Beschreibung, MIME, Angaben       */
                rdf(s, q, b, 1);
                q += 1 + b[0];
                rdf(s, q, b, 1);
                q += 1 + b[0];
                e = q + 4 + g4(s, q);
                q += 4;
                if (e > p + n || e < q)
                    e = p + n;
                if (g4(s, q) == 0x4D4C5449UL) {         /* MLTI: erste Guete */
                    i = rdf(s, q + 4, s->b, 2) == 2 ? b2(s->b) : 0;
                    q += 6 + i + i + 2;
                    e = q + 4 + g4(s, q);
                    q += 4;
                }
                i = g4(s, q) == 0x2E7261FDUL ? audio(s, t, q, e, b) :
                    g4(s, q) == 0x4C53443AUL ? ralf(s, t, q, e, b) : video(s, t, q, e, b);
                if (i && (t->kind == RK_VIDEO ? s->vt : s->at) == 0xFF) {
                    t->bitrate = x;
                    if (t->kind == RK_VIDEO)
                        s->vt = (u8)s->ntrk;
                    else
                        s->at = (u8)s->ntrk;
                    s->ntrk++;
                } else {
                    BUF *c = (BUF *)t;
                    for (i = 0; i < sizeof(*t); i++)
                        c[i] = 0;
                }
            }
            p += n;
        }
        if (!data)
            return RDR_NOTMINE;
        if (!s->ntrk)
            return RDR_EMPTY;
        s->first = s->pos = data;
        for (k = 0; idx && k < 8 && rdf(s, idx, b, 20) == 20 && b4(b) == 0x494E4458UL &&
                    !b2(b + 8); k++) {
            if (b2(b + 14) == s->t[s->vt == 0xFF ? s->at : s->vt].id) {
                s->idx = idx + 20;
                s->idxn = b4(b + 10);
                if (s->idxn > 0x100000UL)
                    s->idxn = 0;
                break;
            }
            idx = b4(b + 16);
        }
    }
    if (s->vt != 0xFF) {                /* Bildrate und Zeit des ersten      */
        for (i = 0; i < 4000 && nv < 40 && pkt(s); i++) {
            if (s->tr != s->vt)
                continue;
            vpacket(s);
            while (s->vl && nv < 40) {
                if (!vframe(s, 1))
                    continue;
                if (s->fts < lo && (nv || s->key))
                    lo = s->fts;
                if (s->fts > hi)
                    hi = s->fts;
                nv++;
            }
        }
        s->vl = 0;
        s->t0 = lo == NONE ? 0 : lo;
        x = nv > 1 && hi > lo ? muldiv(hi - lo, 10000, nv - 1) : 0;
        p = s->fnum ? muldiv(10000000UL, 65536UL, s->fnum) : 0;
        if (p && p != NONE && p > 150000UL && (!x || p < x + (x >> 3)))
            x = p;                      /* die Angabe ist die Hoechstrate    */
        vsnap(x ? x : 666667UL, &s->fnum, &s->fden);
    }
    if (cut) {                          /* abgeschnitten: Zeit am Ende       */
        s->pos = s->end - s->first > 0x20000UL ? s->end - 0x20000UL : s->first;
        for (lo = 0; pkt(s); )
            if (s->ts > lo && s->ts <= s->dur)
                lo = s->ts;
        if (lo)
            s->dur = lo;
    }
    s->pos = s->first;
    s->nk = 1;
    s->kp[0] = s->first;
    s->kt[0] = s->t0;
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
/* ms -> Bildnummer bzw. Werte */
static u32 stamp(S *s, unsigned t, u32 ms)
{
    if (s->t[t].kind == RK_VIDEO)
        return muldiv(ms, s->fnum << 1, muldiv(s->fden, 1000, 1)) + 1 >> 1;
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
    q->id = t->id;
    q->format = t->format;
    q->bitrate = t->bitrate;
    q->flags = t->swap ? 0 : RT_PACKET;
    r->off = sizeof(*q);
    if (s->dur > s->t0)
        q->total.lo = stamp(s, r->track, s->dur - s->t0);
    if (t->kind == RK_AUDIO) {
        q->tnum = 1;
        q->tden = q->rate = t->rate;
        q->chans = t->chans;
        q->bits = 16;
        i = 0;
        if (!t->raw && !t->swap) {      /* WAVEFORMATEX                      */
            le(x + 2, t->chans, 2);
            le(x + 4, t->rate, 4);
            le(x + 8, t->bitrate >> 3, 4);
            le(x + 12, t->align, 2);
            le(x + 14, 16, 2);
            le(x + 16, t->flen, 2);
            i = 18;
        }
        r->len = (u16)(i + rdf(s, t->fpos, x + i, (unsigned)t->flen));
        return RDR_OK;
    }
    q->tnum = q->fden = s->fden;
    q->tden = q->fnum = s->fnum;
    q->width = s->vw;
    q->height = s->vh;
    q->anum = q->aden = 1;
    q->dur = 1;
    q->flags |= RT_VFR | RT_BMIH;
    le(x, 40, 4);
    le(x + 4, s->vw, 4);
    le(x + 8, s->vh, 4);
    le(x + 12, 1, 2);
    le(x + 14, 24, 2);
    le(x + 16, t->format, 4);
    r->len = (u16)(40 + rdf(s, t->fpos, x + 40, (unsigned)t->flen));
    return RDR_OK;
}

static void r_next(S *s, struct rdr_req RD_FAR *r)
{
    unsigned n, i, max = r->bufsize > 0x7000 ? 0x7000 : r->bufsize;
    struct trk RD_FAR *t;
    u32 o, l;
    BUF *d = r->buf;
    u8 c;
    r->len = r->pflags = 0;
    for (;;) {
        if (s->ak < s->an) {            /* Ton                               */
            t = &s->t[s->atr];
            r->track = s->atr;
            n = 0;
            if (t->deint == D_VBR) {
                n = s->vb[s->ak++];
                if (n > max)
                    n = max;
                n = rdf(s, s->ap[0], d, n);
                s->ap[0] += s->vb[s->ak - 1];
                r->pflags = CP_START | CP_END;
            } else if (t->deint == D_RAW) {
                n = (unsigned)muldiv(max, 1, s->alen);
                if (n > s->an - s->ak)
                    n = s->an - s->ak;
                s->ak += (u16)n;
                n = rdf(s, s->ap[0], d, n * s->alen);
                s->ap[0] += n;
                for (i = 0; t->swap && i + 1 < n; i += 2) {
                    c = d[i];
                    d[i] = d[i + 1];
                    d[i + 1] = c;
                }
                r->pflags = CP_START | CP_END;
            } else {
                while (s->ak < s->an && n + s->alen <= max) {
                    ablock(s, s->ak++, d + n);
                    n += s->alen;
                }
                r->pflags = CP_START | CP_END;
            }
            if (s->astart) {
                r->pflags |= CP_PTS | CP_KEY;
                setpts(s, r, s->atr, s->ats);
                s->astart = 0;
            }
            if (!n)
                continue;
            r->len = (u16)n;
            return;
        }
        if (s->ving) {                  /* Bild                              */
            r->track = s->vt;
            n = 0;
            if (s->ving == 1) {
                s->ving = 2;
                s->si = 0;
                s->so = 0;
                r->pflags = CP_START | CP_PTS | (s->key ? CP_KEY : 0);
                setpts(s, r, s->vt, s->fts);
                d[n++] = (u8)(s->ns - 1);
                for (i = 0, o = 0; i < s->ns; i++) {
                    le(d + n, 1, 4);
                    le(d + n + 4, o, 4);
                    n += 8;
                    o += s->sl[i];
                }
            }
            while (s->si < s->ns && n < max) {
                l = (s->big ? s->biglen : s->sl[s->si]) - s->so;
                i = l > max - n ? max - n : (unsigned)l;
                if (rdf(s, s->sp[s->si] + s->so, d + n, i) < i) {
                    s->si = s->ns;      /* abgeschnitten                     */
                    break;
                }
                n += i;
                s->so += i;
                if (i == l) {
                    s->si++;
                    s->so = 0;
                }
            }
            if (s->si >= s->ns) {
                s->ving = 0;
                r->pflags |= CP_END;
            }
            r->len = (u16)n;
            if (!n)
                continue;
            return;
        }
        if (s->vl) {
            if (vframe(s, 0)) {
                if (s->wantkey && !s->key)
                    continue;
                s->wantkey = 0;
                s->ving = 1;
            }
            continue;
        }
        if (!pkt(s)) {
            r->pflags = CP_LAST;
            return;
        }
        if (r->mask && !(r->mask >> s->tr & 1))
            continue;
        if (s->tr == s->vt)
            vpacket(s);
        else if (!apacket(s))
            s->ak = s->an = 0;
    }
}

static void clear(S *s, u32 pos)
{
    s->pos = pos;
    s->vl = 0;
    s->ving = 0;
    s->ak = s->an = s->y = 0;
    s->nos = pos != s->first;
    s->wantkey = pos != s->first && s->vt != 0xFF;
}
/* das erste I-Bild (bzw. der erste Ton) ab hier, s->ppos nennt sein Paket;
   NONE = keines */
static u32 keyat(S *s)
{
    for (;;) {
        while (s->vl) {
            if (vframe(s, 1) && s->key) {
                s->ppos = s->vpos;
                return s->fts;
            }
        }
        if (!pkt(s))
            return NONE;
        if (s->vt == 0xFF) {
            if (s->pfl & 2 || s->t[s->tr].deint == D_RAW || s->t[s->tr].deint == D_VBR)
                return s->ts;
        } else if (s->tr == s->vt)
            vpacket(s);
    }
}
/* letztes I-Bild bis ms (Zeit der Datei) ab dem naechsten Merkpunkt */
static u32 walk(S *s, u32 ms, u32 RD_FAR *at)
{
    unsigned i, k;
    u32 good, t, p;
    for (i = s->nk - 1; i && s->kt[i] > ms; i--)
        ;
    good = s->kp[i];
    *at = s->kt[i];
    clear(s, good);
    while ((t = keyat(s)) != NONE) {
        p = s->ppos;
        if (t > ms && t != s->t0)
            break;
        if (p > good && t == *at && s->t[s->tr].format == ID('r','a','l','f'))
            continue;                   /* zweite Haelfte eines Rahmens      */
        good = p;
        *at = t;
        if (t < s->kt[s->nk - 1] + s->step || p <= s->kp[s->nk - 1])
            continue;
        if (s->nk == NKEY) {
            for (i = k = 0; i < NKEY; i += 2, k++) {
                s->kp[k] = s->kp[i];
                s->kt[k] = s->kt[i];
            }
            s->nk = (u16)k;
            s->step <<= 1;
        }
        s->kp[s->nk] = p;
        s->kt[s->nk++] = t;
    }
    return good;
}
static int r_seek(S *s, struct rdr_req RD_FAR *r)
{
    u32 ms, i, lo, hi, p, good = 0, at = 0, t;
    BUF *b = s->b;
    if (r->track >= s->ntrk)
        return RDR_ERR;
    ms = NEG(r->pts.hi) ? 0 : r->pts.lo;
    if (s->t[r->track].kind == RK_VIDEO)        /* halbes Bild Spielraum     */
        ms = muldiv(ms + ms + 1, muldiv(s->fden, 500, 1), s->fnum);
    else
        ms = muldiv(ms, 1000, s->t[r->track].rate);
    ms += s->t0;
    if (s->idxn && ms > s->t0 && s->t[r->track].format != ID('r','a','l','f')) {
        for (lo = 0, hi = s->idxn; lo < hi; ) {
            i = lo + (hi - lo >> 1);
            if (rdf(s, s->idx + muldiv(i, 14, 1), b, 14) == 14 && b4(b + 2) <= ms)
                lo = i + 1;
            else
                hi = i;
        }
        for (i = 0; lo && i < 4 && !good; i++) {        /* nur glauben, was stimmt */
            lo--;
            if (rdf(s, s->idx + muldiv(lo, 14, 1), b, 14) < 14)
                break;
            p = b4(b + 6);
            if (p < s->first || p >= s->end)
                break;
            clear(s, p);
            t = keyat(s);
            if (t != NONE && t <= ms) {
                good = s->ppos;
                at = t;
            }
        }
    }
    if (!good)
        good = walk(s, ms, &at);
    clear(s, good);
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
        scpy(q->name, "AT-DOS RealMedia");
        scpy(q->exts, "RM RMVB RV RA");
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
        clear(s, s->first);
        r->pos = 0;
        return RDR_OK;
    }
    return RDR_ERR;
}
