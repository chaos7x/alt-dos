/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * ogv.c - Dateileser OGV.RDR (codec/reader.h 1.2, docs/MEDIEN.md): Filme im
 * Behaelter Ogg - Theora und VP8 mit Vorbis, Opus, FLAC, Speex - und das alte
 * OGM (MPEG-4 mit MP3, AC-3 oder Vorbis). Nach RFC 3533, der "Theora
 * Specification", Anhang A, und den Beschreibungen der uebrigen Stroeme.
 * Vorbis und Opus ohne Bild liest weiter AUDIO.RDR.
 *
 * Eine Seite nennt nur, welches Bild auf ihr zuletzt fertig wird. Gezaehlt
 * wird darum vorwaerts und am Ende jeder Seite berichtigt; nach einem Sprung
 * beginnt der Leser eine solche Seite frueher und schweigt, bis er weiss, wo er
 * ist.
 *
 * Keine Variablen ausser struct st, keine Bibliothek (wie audio.c).
 */
#include "../reader.h"
#include "../muldiv.h"
typedef unsigned char u8;
typedef cod_u32 u32;
typedef unsigned short u16;
#define ID CODEC_ID
#include "tags.h"

#define NONE    0xFFFFFFFFUL
#define NEG(x)  ((x) & 0x80000000UL)
#define NTRK    8
#define ABUF    12288U                  /* ein Tonpaket muss ganz sein       */
#define HD_XIPH 1                       /* drei Koepfe: Theora, Vorbis       */
#define HD_RAW  2                       /* erster Kopf, ab hoff, hlen Byte   */
#define HD_OGM  3

struct trk {
    u8  kind, pack, bmih, hd;
    u32 ser, format;
    u32 num, den, rate;                 /* Bild: Dauer num/den s             */
    u16 chans, bits, align;
    u32 w, h, anum, aden, bps;
    u16 hoff, hlen;
    u8  nhdr, skip;                     /* so viele Koepfe; noch zu ueberlesen */
    u8  shift;                          /* Theora: Bits hinter dem I-Bild    */
    u8  open;                           /* 1 = Paket geht weiter, 2 = es wird
                                           uebergangen                       */
    u8  known, fresh, cal, hold, held;
    u32 off, next, sync;                /* Nummer des ersten; naechstes; Seite,
                                           ab der next stimmt                */
};
#include "rdfile.h"
struct st {
    u32 end;
    u16 ntrk;
    u8  vt, cur;
    struct trk t[NTRK];
    u32 total;                          /* Bilder bzw. Werte der ersten Spur */
    /* Seite */
    u32 gpos, ppos, ghi, glo;           /* naechstes Byte; Anfang            */
    u16 gn, gi;
    u8  trk, pfl;                       /* 0xFF = fremd; Kennbits            */
    u8  gs[256];
    /* Teil eines Pakets */
    u32 dpos, num;
    unsigned dlen;
    u8  first, last, key, known, fresh;
    /* Ausgabe */
    unsigned left;
    u8  cflags, wait, one, own;         /* own = Spur + 1, deren Paket in a
                                           entsteht                          */
    u16 an, ao;
    u32 wnum, onum;                     /* I-Bild nach dem Sprung; Zeit in a */
    u8  b[96];
    struct rdfile f;
    u8  a[ABUF];
};
#define S struct st RD_FAR
#define BUF u8 RD_FAR
#define FEND s->end
#include "rdfile.h"

static u32 le4(const u8 RD_FAR *p)
{
    return p[0] | (unsigned)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}
static u32 be3(const u8 RD_FAR *p) { return (u32)p[0] << 16 | (unsigned)p[1] << 8 | p[2]; }
static u32 be4(const u8 RD_FAR *p) { return be3(p) << 8 | p[3]; }

/* naechste Seite ab gpos: Kopf lesen, gpos hinter den Kopf. 0 = keine mehr */
static int load(S *s)
{
    BUF *t = s->b;
    u32 lim = s->gpos + 0x40000UL;
    unsigned i, k;
    s->gn = s->gi = 0;
    for (;;) {
        k = rdf(s, s->gpos, t, 27);
        if (k < 27)
            return 0;
        if (be4(t) == 0x4F676753UL && !t[4])
            break;
        for (i = 1; i < 24 && be4(t + i) != 0x4F676753UL; i++)
            ;
        s->gpos += i;
        if (s->gpos > lim)
            return 0;
    }
    s->ppos = s->gpos;
    s->gn = t[26];
    s->pfl = t[5];
    s->glo = le4(t + 6);
    s->ghi = le4(t + 10);
    if (rdf(s, s->gpos + 27, s->gs, s->gn) < s->gn) {
        s->gn = 0;
        return 0;
    }
    s->gpos += 27 + s->gn;
    s->trk = 0xFF;
    for (i = 0; i < s->ntrk; i++)
        if (s->t[i].ser == le4(t + 14))
            s->trk = (u8)i;
    return 1;
}
static void over(S *s)                  /* Rest der Seite auslassen          */
{
    while (s->gi < s->gn)
        s->gpos += s->gs[s->gi++];
}
/* steht auf der Seite, was zuletzt fertig wird: Nummer des naechsten Bilds
   bzw. Werts (ohne off) */
static int gran(S *s, struct trk RD_FAR *t, u32 RD_FAR *n)
{
    if (s->glo == NONE && s->ghi == NONE)
        return 0;
    if (t->kind == RK_AUDIO)
        *n = s->glo;
    else if (t->format == ID('v','p','8',' '))
        *n = s->ghi;
    else if (t->format == ID('t','h','e','o'))
        *n = (s->glo >> t->shift | (t->shift ? s->ghi << (32 - t->shift) : 0)) +
             (s->glo & (1UL << t->shift) - 1) + 1;
    else
        *n = s->glo + 1;
    return !NEG(*n);
}
static void at(S *s, u32 pos)
{
    struct trk RD_FAR *t;
    unsigned i;
    s->gpos = pos;
    s->gn = s->gi = 0;
    s->trk = 0xFF;
    s->left = s->an = s->ao = s->one = 0;
    s->wait = s->own = 0;
    for (i = 0; i < s->ntrk; i++) {
        t = &s->t[i];
        t->skip = pos ? 0 : t->nhdr;
        t->known = t->fresh = !pos;
        t->next = t->sync = 0;
        t->open = t->held = 0;
    }
}
/* naechster Teil eines Pakets irgendeiner Spur; 0 = Ende */
static int part(S *s)
{
    struct trk RD_FAR *t;
    u32 n;
    unsigned i, k, c;
    for (;;) {
        if (s->gi >= s->gn) {           /* Seite zu Ende: Zaehler stellen    */
            if (s->trk != 0xFF) {
                t = &s->t[s->trk];
                if (gran(s, t, &n) && !t->skip) {
                    if (!t->cal && t->known) {
                        t->cal = 1;     /* erste Seite: womit faengt es an?  */
                        if (t->kind == RK_VIDEO && !(s->pfl & 4) && n > t->next)
                            t->off = n - t->next;
                        else if (t->kind == RK_VIDEO && t->hd == HD_OGM && n + 1 == t->next)
                            t->off = NONE;      /* OGM zaehlt mal so, mal so */
                    }
                    n -= t->off;
                    t->next = NEG(n) ? 0 : n;
                    t->known = t->fresh = 1;
                    t->sync = s->ppos;
                }
            }
            s->trk = 0xFF;
            if (!load(s))
                return 0;
            if (s->trk == 0xFF) {
                over(s);
                continue;
            }
            t = &s->t[s->trk];
            if (!(s->pfl & 1))
                t->open = t->held = 0;
            else if (!t->open)
                t->open = 2;            /* der Anfang fehlt                  */
            continue;
        }
        if (s->trk == 0xFF) {
            over(s);
            continue;
        }
        t = &s->t[s->trk];
        s->dpos = s->gpos;
        s->dlen = 0;
        c = 255;
        while (c == 255 && s->gi < s->gn) {
            c = s->gs[s->gi++];
            s->dlen += c;
        }
        s->gpos += s->dlen;
        s->last = c < 255;
        i = t->open;
        t->open = c < 255 ? 0 : i ? i : 1;
        if (i == 2)
            continue;
        s->first = !i;
        if (i)
            return 1;
        /* Anfang eines Pakets: Kopf oder Daten, I-Bild?, Nummer */
        t->held = 0;
        k = s->dlen > 12 ? 12 : s->dlen;
        k = rdf(s, s->dpos, s->b, k);
        for (i = k; i < 12; i++)
            s->b[i] = 0;
        s->key = 1;
        i = 1;                          /* zaehlt                            */
        c = t->skip != 0;               /* Kopf                              */
        if (t->format == ID('t','h','e','o')) {
            c = s->b[0] >> 7;
            s->key = k && !(s->b[0] & 0x40);
        } else if (t->format == ID('v','p','8',' ')) {
            c = be4(s->b) == 0x4F565038UL;
            s->key = !(s->b[0] & 1);
            i = s->b[0] >> 4 & 1;
        } else if (t->hd == HD_OGM) {
            c = s->b[0] & 1;
            s->key = s->b[0] >> 3 & 1;
            i = s->b[0] >> 6 | (s->b[0] & 2) << 1;
            if (!c && s->dlen > i) {
                s->dpos += 1 + i;
                s->dlen -= 1 + i;
            }
            i = 1;
        } else if (t->format == ID('v','o','r','b'))
            c = s->b[0] & 1;
        else if (t->format == ID('f','l','a','c'))
            c = s->b[0] != 0xFF;
        if (c) {
            if (t->skip)
                t->skip--;
            if (t->open)
                t->open = 2;
            continue;
        }
        t->skip = 0;
        s->num = t->next;
        s->known = t->known;
        s->fresh = t->fresh;
        t->fresh = 0;
        if (t->kind == RK_VIDEO)
            t->next += i;
        return 1;
    }
}

/* ---- Oeffnen ------------------------------------------------------------- */
static u32 hex(const u8 RD_FAR *p)
{
    u32 v = 0;
    unsigned i, c;
    for (i = 0; i < 4; i++) {
        c = p[i];
        c = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : 0;
        v = v << 4 | c;
    }
    return v;
}
/* erste Seite eines Stroms: b = Anfang des ersten Pakets, n Byte */
static void stream(S *s, u32 ser, const u8 RD_FAR *b, unsigned n)
{
    struct trk RD_FAR *t = &s->t[s->ntrk];
    unsigned i;
    u32 x;
    if (s->ntrk == NTRK)
        return;
    for (i = 0; i < sizeof(*t); i++)
        ((BUF *)t)[i] = 0;
    t->ser = ser;
    t->pack = 1;
    t->kind = RK_AUDIO;
    t->hd = HD_RAW;
    t->hlen = (u16)n;
    t->anum = t->aden = 1;
    if (n >= 42 && b[0] == 0x80 && be4(b + 1) == 0x7468656FUL) {
        t->kind = RK_VIDEO;             /* Theora                            */
        t->format = ID('t','h','e','o');
        t->hd = HD_XIPH;
        t->nhdr = 3;
        t->w = be3(b + 14);
        t->h = be3(b + 17);
        t->den = be4(b + 22);
        t->num = be4(b + 26);
        t->anum = be3(b + 30);
        t->aden = be3(b + 33);
        t->shift = (b[40] << 3 | b[41] >> 5) & 31;
        t->bmih = 1;
    } else if (n >= 26 && be4(b) == 0x4F565038UL && b[4] == 0x30 && b[5] == 1) {
        t->kind = RK_VIDEO;             /* VP8                               */
        t->format = ID('v','p','8',' ');
        t->hlen = 0;
        t->w = (unsigned)b[8] << 8 | b[9];
        t->h = (unsigned)b[10] << 8 | b[11];
        t->anum = be3(b + 12);
        t->aden = be3(b + 15);
        t->den = be4(b + 18);
        t->num = be4(b + 22);
        t->bmih = 1;
    } else if (n >= 30 && b[0] == 1 && be4(b + 1) == 0x766F7262UL) {
        t->format = ID('v','o','r','b');
        t->hd = HD_XIPH;
        t->nhdr = 3;
        t->chans = b[11];
        t->rate = le4(b + 12);
    } else if (n >= 19 && be4(b) == 0x4F707573UL && be4(b + 4) == 0x48656164UL) {
        t->format = ID('o','p','u','s');
        t->nhdr = 2;
        t->chans = b[9];
        t->rate = 48000UL;
    } else if (n >= 51 && b[0] == 0x7F && be4(b + 1) == 0x464C4143UL) {
        t->format = ID('f','l','a','c');
        t->hoff = 17;
        t->hlen = 34;
        t->rate = be3(b + 27) >> 4;
        t->chans = (b[29] >> 1 & 7) + 1;
    } else if (n >= 80 && be4(b) == 0x53706565UL && be4(b + 4) == 0x78202020UL) {
        t->format = ID('s','p','x',' ');
        t->hlen = 80;
        t->nhdr = (u8)(2 + (b[68] & 15));
        t->rate = le4(b + 36);
        t->chans = b[48];
    } else if (n >= 53 && b[0] == 1 && be4(b + 1) == 0x76696465UL) {
        t->kind = RK_VIDEO;             /* OGM "video"                       */
        t->hd = HD_OGM;
        t->format = vfour(le4(b + 9));
        t->bmih = !(t->format == ID('d','i','v','3') || t->format == ID('m','p','4','2'));
        t->w = le4(b + 45);
        t->h = le4(b + 49);
        t->num = le4(b + 17);
        t->den = muldiv(le4(b + 25), 10000000UL, 1);
    } else if (n >= 53 && b[0] == 1 && be4(b + 1) == 0x61756469UL) {
        t->hd = HD_OGM;                 /* "audio"                           */
        t->format = wtag((unsigned)hex(b + 9));
        t->pack = t->format == ID('a','a','c',' ');
        t->rate = le4(b + 25);
        t->bits = (u16)(b[41] | (unsigned)b[42] << 8);
        t->chans = b[45];
        t->align = (u16)(b[47] | (unsigned)b[48] << 8);
        t->bps = le4(b + 49);
    } else
        return;
    if (t->kind == RK_VIDEO) {
        if (!t->num || !t->den || t->den == NONE || !t->w || !t->h || t->w > 16384 || t->h > 16384)
            return;
        x = t->num;                     /* kuerzen                           */
        for (ser = t->den; x; ) {
            u32 y = ser - muldiv(muldiv(ser, 1, x), x, 1);
            ser = x;
            x = y;
        }
        t->num = muldiv(t->num, 1, ser);
        t->den = muldiv(t->den, 1, ser);
        if (t->num > 1000000UL || t->den > 0x7FFFFFFFUL)
            return;
        if (!t->anum || !t->aden)
            t->anum = t->aden = 1;
        if (s->vt == 0xFF)
            s->vt = (u8)s->ntrk;
    } else if (!t->rate || !t->chans || !t->format || t->rate > 768000UL)
        return;
    s->ntrk++;
}
static int r_open(S *s, struct rdr_req RD_FAR *r)
{
    BUF *b = r->buf;
    struct trk RD_FAR *t;
    u32 n, p, x;
    unsigned i, k;
    s->f.h = r->file;
    s->end = NONE;
    s->end = fsize(s);
    s->vt = 0xFF;
    if (r->size < sizeof(struct rdr_req) || r->bufsize < RD_MINBUF)
        return RDR_NOTMINE;
    if (rdf(s, 0, b, 27) < 27 || be4(b) != 0x4F676753UL)
        return RDR_NOTMINE;
    for (i = 0; i < 40 && load(s) && s->pfl & 2; i++) {     /* BOS-Seiten    */
        if (s->gn) {
            n = le4(s->b + 14);
            for (k = 0, x = 0; k < s->gn && s->gs[k] == 255; k++)
                x += 255;
            if (k < s->gn)
                x += s->gs[k];
            k = x > 400 ? 400 : (unsigned)x;
            stream(s, n, b, rdf(s, s->gpos, b, k));
        }
        over(s);
    }
    if (!s->ntrk)
        return RDR_EMPTY;
    if (s->vt == 0xFF && (s->t[0].format == ID('v','o','r','b') || s->t[0].format == ID('o','p','u','s')) &&
        s->t[0].hd != HD_OGM)
        return RDR_NOTMINE;             /* das liest AUDIO.RDR               */
    at(s, 0);
    k = s->vt == 0xFF ? 0 : s->vt;
    t = &s->t[k];
    while (!t->cal && s->ppos < 0x400000UL && part(s))
        ;
    if (s->vt != 0xFF && t->off && t->off != NONE)      /* mitten aus einer Sendung  */
        for (i = 0; i < s->ntrk; i++) {
            if (s->t[i].kind == RK_AUDIO)
                s->t[i].off = muldiv(t->off, muldiv(t->num, s->t[i].rate, 1), t->den);
            s->t[i].cal = 1;
        }
    for (x = 0x10000UL; ; x <<= 1) {    /* Laenge                            */
        p = s->end > x ? s->end - x : 0;
        at(s, p);
        while (load(s)) {
            if (s->trk == k && gran(s, t, &n) && n - t->off > s->total && !NEG(n - t->off))
                s->total = n - t->off;
            over(s);
        }
        if (s->total || !p || x > 0x2000000UL)
            break;
    }
    at(s, 0);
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
/* die ersten drei Pakete der Spur v nach x (Platz n): 2, zwei Laengen, Koepfe;
   der mittlere (Kommentar) leer */
static unsigned xiph(S *s, unsigned v, BUF *x, unsigned n)
{
    unsigned i = 0, o = 3, l = 0, c;
    u32 lim = 0x100000UL;
    at(s, 0);
    while (i < 3 && load(s) && s->ppos < lim) {
        if (s->trk == v)
            while (s->gi < s->gn && i < 3) {
                c = s->gs[s->gi++];
                if (i != 1) {
                    if (c > n - o - 16 || rdf(s, s->gpos, x + o, c) < c)
                        return 0;
                    o += c;
                }
                s->gpos += c;
                if (c < 255) {
                    if (!i)
                        l = o - 3;
                    if (i == 1 && s->t[v].kind == RK_VIDEO) {
                        for (c = 1; c < 15; c++)
                            x[o + c] = 0;
                        x[o] = 0x81;
                        for (c = 0; c < 6; c++)
                            x[o + 1 + c] = x[4 + c];
                        o += 15;
                    }
                    i++;
                }
            }
        over(s);
    }
    if (i < 3 || l > 254)
        return 0;
    x[0] = 2;
    x[1] = (u8)l;
    x[2] = s->t[v].kind == RK_VIDEO ? 15 : 0;
    return o;
}
static int r_track(S *s, struct rdr_req RD_FAR *r)
{
    struct rdr_track RD_FAR *q = (struct rdr_track RD_FAR *)r->buf;
    BUF *x = r->buf + sizeof(*q);
    struct trk RD_FAR *t;
    unsigned i, n;
    if (r->track >= s->ntrk || r->bufsize < sizeof(*q) + 0x2000)
        return RDR_ERR;
    t = &s->t[r->track];
    for (i = 0; i < sizeof(*q) + 48; i++)
        r->buf[i] = 0;
    q->size = sizeof(*q);
    q->kind = t->kind;
    q->id = t->ser;
    q->format = t->format;
    q->flags = t->pack ? RT_PACKET : 0;
    r->off = sizeof(*q);
    n = r->bufsize - sizeof(*q) - 64;
    if (t->kind == RK_VIDEO) {
        q->tnum = q->fden = t->num;
        q->tden = q->fnum = t->den;
        q->width = t->w;
        q->height = t->h;
        q->anum = t->anum;
        q->aden = t->aden;
        q->dur = 1;
        q->flags |= RT_VFR | (t->bmih ? RT_BMIH : 0) | (t->hd == HD_OGM && t->bmih ? RT_DTS : 0);
        q->total.lo = s->total;
        if (t->bmih) {
            le(x, 40, 4);
            le(x + 4, t->w, 4);
            le(x + 8, t->h, 4);
            le(x + 12, 1, 2);
            le(x + 14, 24, 2);
            le(x + 16, t->format, 4);
            x += 40;
            r->len = 40;
        } else
            r->len = 0;
    } else {
        q->tnum = 1;
        q->tden = q->rate = t->rate;
        q->chans = t->chans;
        q->bits = t->bits;
        q->bitrate = muldiv(t->bps, 8, 1);
        q->total.lo = s->vt == 0xFF ? (r->track ? 0 : s->total) :
                      muldiv(s->total, muldiv(s->t[s->vt].num, t->rate, 1), s->t[s->vt].den);
        r->len = 0;
    }
    if (t->hd == HD_XIPH) {
        i = xiph(s, r->track, x, n);
        at(s, 0);
        if (!i)
            return RDR_ERR;
        r->len += (u16)i;
    } else if (t->hd == HD_OGM) {
        if (t->kind == RK_AUDIO && t->pack == 0) {
            i = t->format == ID('m','p','3',' ') ? 0x55 : t->format == ID('p','c','m',' ') ? 1 : 0;
            le(x, i, 2);
            le(x + 2, t->chans, 2);
            le(x + 4, t->rate, 4);
            le(x + 8, t->bps, 4);
            le(x + 12, t->align, 2);
            le(x + 14, t->bits, 2);
            r->len = 18;
        }
    } else if (t->hlen) {               /* Anfang der ersten Seite suchen    */
        at(s, 0);
        while (load(s) && s->trk != r->track)
            over(s);
        r->len += (u16)rdf(s, s->gpos + t->hoff, x, t->hlen);
        at(s, 0);
    }
    return RDR_OK;
}

static void r_next(S *s, struct rdr_req RD_FAR *r)
{
    struct trk RD_FAR *t;
    unsigned n, k, o;
    r->len = r->pflags = 0;
    while (!s->left && s->ao >= s->an) {
        s->an = s->ao = 0;
        if (!part(s)) {
            r->pflags = CP_LAST;
            return;
        }
        k = s->trk;
        t = &s->t[k];
        if (r->mask && !(r->mask >> k & 1)) {
            if (t->open)
                t->open = 2;
            continue;
        }
        if (s->first && s->wait == k + 1) {
            if (!s->known || !s->key || s->num < s->wnum) {
                if (t->open)
                    t->open = 2;
                continue;
            }
            s->wait = 0;
        }
        if (s->first && !s->dlen) {     /* leeres Paket: Bild bleibt stehen  */
            if (t->open)
                t->open = 2;
            continue;
        }
        s->cur = (u8)k;
        s->cflags = 0;
        if (t->kind == RK_AUDIO) {      /* ganz holen                        */
            if (s->first) {
                s->own = 0;
                if (s->last) {          /* der uebliche Fall                 */
                    s->left = s->dlen;
                    s->cflags = CP_END;
                } else if (t->pack) {
                    s->own = (u8)(k + 1);
                    t->align = 0;
                    t->held = (u8)(s->fresh && s->known);
                    s->onum = s->num;
                } else
                    s->left = s->dlen;
            } else if (!t->pack)
                s->left = s->dlen;
            if (t->pack && !(s->first && s->last)) {
                if (s->own != k + 1 || s->dlen > ABUF - t->align ||
                    rdf(s, s->dpos, s->a + t->align, s->dlen) < s->dlen) {
                    s->own = 0;
                    if (t->open)
                        t->open = 2;
                    continue;
                }
                t->align += (u16)s->dlen;
                if (!s->last)
                    continue;
                s->own = 0;
                s->an = t->align;
                s->cflags = CP_END;
                r->pflags = CP_START | CP_KEY;
                if (t->held) {
                    r->pflags |= CP_PTS;
                    r->pts.lo = s->onum;
                    r->pts.hi = 0;
                }
                t->held = 0;
                if (!s->an)
                    r->pflags = 0;
                continue;
            }
            if (!s->left)
                continue;
            if (s->first) {
                r->pflags = CP_START | CP_KEY;
                if (s->fresh && s->known) {
                    r->pflags |= CP_PTS;
                    r->pts.lo = s->num;
                    r->pts.hi = 0;
                }
            }
            continue;
        }
        /* Bild: das letzte Byte einer Seite, auf der das Paket nicht endet,
           bleibt zurueck - auf der naechsten koennte nichts mehr folgen     */
        s->left = s->dlen;
        s->one = 0;
        if (!s->first && t->held) {
            s->one = 1;
            t->held = 0;
        }
        o = t->hold;
        if (!s->last && s->left) {
            s->left--;
            if (rdf(s, s->dpos + s->left, s->b, 1) < 1) {
                s->left = 0;
                continue;
            }
            t->hold = s->b[0];
            t->held = 1;
        }
        if (s->last)
            s->cflags = CP_END;
        if (s->first) {
            r->pflags = CP_START | (s->key ? CP_KEY : 0);
            if (s->known) {
                r->pflags |= CP_PTS;
                r->pts.lo = s->num;
                r->pts.hi = 0;
            }
        }
        if (s->one) {
            r->buf[0] = (u8)o;
            break;
        }
    }
    r->track = s->cur;
    if (s->an) {
        n = r->bufsize > 0x7000 ? 0x7000 : r->bufsize;
        if (s->an - s->ao < n)
            n = s->an - s->ao;
        rdcopy(r->buf, s->a + s->ao, n);
        s->ao += (u16)n;
        r->len = (u16)n;
        if (s->ao >= s->an)
            r->pflags |= s->cflags;
        return;
    }
    o = s->one;
    s->one = 0;
    n = (r->bufsize > 0x7000 ? 0x7000 : r->bufsize) - o;
    if (s->left < n)
        n = s->left;
    k = rdf(s, s->dpos, r->buf + o, n);
    s->dpos += k;
    s->left = k < n ? 0 : s->left - n;
    r->len = (u16)(k + o);
    if (!r->len)
        r->pflags = CP_LAST;
    else if (!s->left)
        r->pflags |= s->cflags;
}

/* letztes I-Bild bis zur Nummer w im Bereich a..b -> Seite, ab der gelesen
   werden muss, und seine Nummer */
static int find(S *s, unsigned v, u32 a, u32 b, u32 w, u32 RD_FAR *f, u32 RD_FAR *num)
{
    int ok = 0;
    at(s, a);
    while (part(s)) {
        if (s->trk != v || !s->first || !s->known)
            continue;
        if (s->num > w)
            break;
        if (s->key) {
            *f = s->t[v].sync;
            *num = s->num;
            ok = 1;
        } else if (s->ppos >= b)
            break;
    }
    return ok;
}
static int r_seek(S *s, struct rdr_req RD_FAR *r)
{
    struct trk RD_FAR *t;
    u32 want, lo = 0, hi = s->end, mid, n, w, pos = 0, num = 0;
    unsigned v = r->track, k;
    if (v >= s->ntrk)
        return RDR_ERR;
    t = &s->t[v];
    want = NEG(r->pts.hi) ? 0 : r->pts.lo;
    if (NEG(want))
        want = 0x7FFFFFFFUL;
    while (hi - lo > 0x4000) {
        mid = lo + ((hi - lo) >> 1);
        at(s, mid);
        k = 0;
        while (load(s) && s->ppos < hi) {
            if (s->trk == v && gran(s, t, &n)) {
                k = 1;
                break;
            }
            over(s);
        }
        n -= k ? t->off : 0;
        if (k && (NEG(n) || n <= want))
            lo = s->ppos;
        else
            hi = mid;
    }
    if (t->kind == RK_AUDIO) {
        at(s, lo);
        pos = lo;
        while (part(s))
            if (s->trk == v && s->first && s->known) {
                if (s->num > want)
                    break;
                if (s->fresh) {
                    pos = s->t[v].sync;
                    num = s->num;
                }
            }
        at(s, pos);
    } else {
        for (w = 0x10000UL; ; w <<= 1) {
            mid = lo > w ? lo - w : 0;
            if (find(s, v, mid, hi, want, &pos, &num) || !mid)
                break;
            hi = mid;
        }
        at(s, pos);
        s->wait = (u8)(v + 1);
        s->wnum = num;
    }
    r->pts.lo = num;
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
        scpy(q->name, "AT-DOS Ogg-Video");
        scpy(q->exts, "OGV OGM OGX OGG OGA SPX");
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
        at(s, 0);
        r->pos = 0;
        return RDR_OK;
    }
    return RDR_ERR;
}
