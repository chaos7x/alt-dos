/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * audio.c - Dateileser AUDIO.RDR (codec/reader.h, docs/CODEC.md): M4A (AAC,
 * ALAC), Ogg (Vorbis, Opus), FLAC, ADTS (AAC ohne Behaelter), MPEG-Ton
 * (MP1-MP3), WAV, AIFF/AIFC und ASF (WMA 1 und 2),
 * jeweils mit Laenge und Springen. Eigener Code nach den Formatbeschreibungen.
 *
 * Keine Variablen ausser struct st (Zustand je Datei), keine Bibliothek.
 * Uebersetzt auch fuer Linux (tests/codec/avrun.c) und fuer die 7.x.
 */
#include "../reader.h"
#include "../muldiv.h"
typedef unsigned char u8;
typedef cod_u32 u32;

#define ID(a, b, c, d) ((u32)(u8)(a) << 24 | (u32)(u8)(b) << 16 | (u32)(u8)(c) << 8 | (u8)(d))
#define LID(a, b, c, d) ID(d, c, b, a)

#define K_M4A   1
#define K_OGG   2
#define K_ADTS  3
#define K_FLAC  4
#define K_MPEG  5
#define K_WAV   6
#define K_ASF   7

/* Tabelle in der Datei, je 64 Byte auf einmal gelesen; at = Stelle von b[0] */
struct tab { u32 pos, at; u8 b[64]; };
struct st {
    unsigned short h;
    u8  kind;
    u32 fp;                             /* fuer FAPI_SEEK                    */
    u32 end;                            /* Dateilaenge                       */
    u32 data;                           /* dort beginnen die Tondaten        */
    u32 gpos;                           /* Lesestelle                        */
    u32 total, rate;
    u8  t[64];
    /* M4A */
    struct tab tz, tc, to, ts;          /* Groessen, Stuecke, Orte, Zeiten   */
    u32 zn, zfix, zi;                   /* Pakete, feste Groesse, naechstes  */
    u32 cn, ci, cleft, ck, on, opos;    /* stsc: Zeilen, Zeile; Pakete im
                                           Stueck, Stueck, Zahl, Dateistelle */
    u32 tn, scale;                      /* stts: Zeilen; Takte je Sekunde    */
    u8  co64;
    /* Ogg */
    u32 gser, gran;                     /* Strom; Stelle am Ende der Seite   */
    u8  gs[255], gn, gi, gcont;
    /* ADTS, MPEG */
    u32 avg, spf;                       /* Byte je 256 Rahmen; Werte je Rahmen */
    u8  toc[100], vbr;                  /* 0 fest, 1 TOC, 2 nur Mittelwert   */
    u32 hdr;                            /* MPEG: erster Kopf                 */
    /* WAV, WMA */
    u32 align;                          /* Byte je Block (Werte: spf)        */
    /* Opus */
    u32 pre;                            /* Vorlauf in Werten                 */
    /* ASF: Pakete zu psize Byte, darin Teile von Objekten */
    u32 psize, pp, pe;                  /* naechster Teil, Ende im Paket     */
    u32 cp, ce;                         /* verdichteter Teil: Objekte zu je
                                           hoechstens 255 Byte               */
    u32 osize, ooff, otime, dpos, dlen; /* Teil: Objekt, Stelle darin, Zeit
                                           in ms; Daten in der Datei         */
    u32 lead;                           /* so viel liegt die Zeit vorn (ms)  */
    unsigned short vp, vc;              /* verschraenkt: Paket, Stueck       */
    u8  span, sn, nl, multi, lt, pr;    /* ueber so viele Pakete; Strom; Teile
                                           uebrig; Arten der Laengenfelder   */
};
#define S struct st RD_FAR
#define BUF u8 RD_FAR

#if defined(__linux__)
#include <unistd.h>
static unsigned rd(S *s, u32 pos, void *p, unsigned n)
{
    long k = pread(s->h, p, n, pos);
    return k < 0 ? 0 : (unsigned)k;
}
static u32 fsize(S *s) { return (u32)lseek(s->h, 0, SEEK_END); }
#elif defined(FAPI32)                   /* 7.x                               */
static unsigned rd(S *s, u32 pos, void *p, unsigned n)
{
    int k = pos >= s->end ? 0 : nk5(NK_READ, s->h, (u32)p, n, pos, 0);
    return k < 0 ? 0 : (unsigned)k;
}
static u32 fsize(S *s)
{
    struct nk_fileinfo i;
    return nk2(NK_FILEINFO, s->h, &i) ? 0 : i.size_hi ? 0xFFFFFFFFUL : i.size_lo;
}
#else
/* FAPI-Aufruf mit DS = sel: die DLL hat kein eigenes Datensegment */
static unsigned far_(unsigned fn, unsigned sel, unsigned a1, unsigned a2, unsigned a3);
#pragma aux far_ = "push ds" "mov ds,si" \
    0x9A 0x00 0x00 0x23 0x00 "pop ds" \
    __parm [__ax] [__si] [__bx] [__cx] [__dx] __value [__ax] __modify [__bx __cx __dx __si];
#define FP_S(p) ((unsigned)((unsigned long)(void __far *)(p) >> 16))
#define FP_O(p) ((unsigned)(unsigned long)(void __far *)(p))
#define F_READ 0x0F                     /* FAPI_READ, FAPI_SEEK (fapi_abi.h) */
#define F_SEEK 0x2C
static unsigned rd(S *s, u32 pos, void __far *p, unsigned n)
{
    unsigned k, i, got = 0;
    s->fp = pos;
    if (pos >= s->end || far_(F_SEEK, FP_S(&s->fp), s->h, FP_O(&s->fp), 0))
        return 0;
    while (got < n) {
        k = n - got > 0x7000 ? 0x7000 : n - got;
        i = far_(F_READ, FP_S(p), s->h, FP_O(p) + got, k);
        if (i > k)
            break;
        got += i;
        if (i < k)
            break;
    }
    return got;
}
static u32 fsize(S *s)
{
    s->fp = 0;
    return far_(F_SEEK, FP_S(&s->fp), s->h, FP_O(&s->fp), 2) ? 0 : s->fp;
}
#endif

static u32 be(const u8 RD_FAR *p)
{
    return ID(p[0], p[1], p[2], p[3]);
}
static u32 g4(S *s, struct tab RD_FAR *a, u32 i)   /* i-tes 32-Bit-Wort      */
{
    u32 p = a->pos + (i << 2);
    if (!a->at || p < a->at || p - a->at > 60) {
        a->at = p;
        if (rd(s, p, a->b, 64) < 4) {
            a->at = 0;
            return 0;
        }
    }
    return be(a->b + (unsigned)(p - a->at));
}

/* ---- M4A ------------------------------------------------------------- */
/* Atom name in von..bis suchen -> Anfang des Inhalts, *e = Ende */
static u32 atom(S *s, u32 p, u32 end, u32 name, u32 RD_FAR *e)
{
    u32 n;
    u8 RD_FAR *t = s->t;
    while (p + 8 <= end && rd(s, p, t, 16) >= 8) {
        n = be(t);
        if (n == 1)                     /* 64 Bit: obere Haelfte muss 0 sein */
            n = be(t + 8) ? 0 : be(t + 12);
        else if (!n)
            n = end - p;
        if (n < 8 || n > end - p)
            return 0;
        if (be(t + 4) == name) {
            *e = p + n;
            return p + (be(t) == 1 ? 16 : 8);
        }
        p += n;
    }
    return 0;
}
static u32 dlen(S *s, u32 RD_FAR *p)    /* Laenge in esds, 7 Bit je Byte     */
{
    u32 n = 0;
    u8 i, c;
    for (i = 0; i < 4; i++) {
        if (!rd(s, (*p)++, s->t, 1))
            return 0;
        c = s->t[0];
        n = n << 7 | (c & 0x7F);
        if (!(c & 0x80))
            break;
    }
    return n;
}
static u32 mt(S *s, u32 v)              /* Medienzeit -> Werte               */
{
    return s->scale == s->rate || !v ? v : muldiv(v, s->rate, s->scale);
}
static int m4a(S *s, struct rdr_req RD_FAR *r)
{
    u32 e, me, p, q, te, b, be_, a, n, mds, mdl;
    u8 c, k;
    u8 RD_FAR *t = s->t;
    p = atom(s, 0, s->end, ID('m','o','o','v'), &me);
    for (; p; p = te) {
        p = atom(s, p, me, ID('t','r','a','k'), &te);
        if (!p)
            return RDR_EMPTY;
        b = atom(s, p, te, ID('m','d','i','a'), &be_);
        if (!b)
            continue;
        q = atom(s, b, be_, ID('h','d','l','r'), &e);
        if (!q || rd(s, q, t, 12) < 12 || be(t + 8) != ID('s','o','u','n'))
            continue;
        q = atom(s, b, be_, ID('m','d','h','d'), &e);
        mds = mdl = 0;
        if (q && rd(s, q, t, 32) >= 20) {
            if (t[0]) {                 /* Fassung 1: 64 Bit                 */
                mds = be(t + 20);
                mdl = be(t + 24) ? 0 : be(t + 28);
            } else {
                mds = be(t + 12);
                mdl = be(t + 16);
            }
        }
        b = atom(s, b, be_, ID('m','i','n','f'), &be_);
        if (b)
            b = atom(s, b, be_, ID('s','t','b','l'), &be_);
        if (!b)
            continue;
        q = atom(s, b, be_, ID('s','t','s','d'), &e);
        if (!q || rd(s, q + 8, t, 36) < 36)
            continue;
        a = be(t + 4);
        r->chans = (unsigned short)((unsigned)t[24] << 8 | t[25]);
        r->rate = be(t + 32) >> 16;
        n = (unsigned)t[16] << 8 | t[17];       /* QuickTime: Fassung 1 ist laenger */
        q += 8;
        e = q + be(t);
        q += n == 1 ? 52 : 36;
        if (a == ID('m','p','4','a')) {
            r->format = LID('a','a','c',' ');
            q = atom(s, q, e, ID('e','s','d','s'), &e);
            if (!q)
                continue;
            q += 4;                     /* Fassung, Merker                   */
            while (q < e && rd(s, q++, t, 1)) {
                c = t[0];
                n = dlen(s, &q);
                if (c == 3) {           /* ES_Descriptor                     */
                    if (!rd(s, q + 2, t, 1))
                        break;
                    k = t[0];
                    q += 3 + (k & 0x80 ? 2 : 0) + (k & 0x20 ? 2 : 0);
                    if (k & 0x40) {
                        if (!rd(s, q, t, 1))
                            break;
                        q += 1 + (u32)t[0];
                    }
                } else if (c == 4) {    /* DecoderConfig: 40h = MPEG-4 AAC,
                                           66h-68h = MPEG-2 AAC              */
                    if (!rd(s, q, t, 1) || (t[0] != 0x40 && (t[0] < 0x66 || t[0] > 0x68)))
                        break;
                    q += 13;
                } else if (c == 5) {
                    if (n && n <= r->bufsize && n < 0x1000)
                        r->len = (unsigned short)rd(s, q, r->buf, (unsigned)n);
                    break;
                } else
                    q += n;
            }
            if (!r->len)
                continue;
        } else if (a == ID('a','l','a','c')) {
            r->format = LID('a','l','a','c');
            q = atom(s, q, e, ID('a','l','a','c'), &e);
            if (!q || e - q < 28)
                continue;
            r->len = (unsigned short)rd(s, q - 8, r->buf, 36);  /* samt Atomkopf */
            if (r->len < 36)
                continue;
            if (be(r->buf + 32))        /* Raten ueber 65535 stehen nur hier */
                r->rate = be(r->buf + 32);
        } else
            continue;
        q = atom(s, b, be_, ID('s','t','s','z'), &e);
        if (!q || rd(s, q, t, 12) < 12)
            continue;
        s->zfix = be(t + 4);
        s->zn = be(t + 8);
        s->tz.pos = q + 12;
        q = atom(s, b, be_, ID('s','t','s','c'), &e);
        if (!q || rd(s, q, t, 8) < 8)
            continue;
        s->cn = be(t + 4);
        s->tc.pos = q + 8;
        s->co64 = 0;
        q = atom(s, b, be_, ID('s','t','c','o'), &e);
        if (!q) {
            s->co64 = 1;
            q = atom(s, b, be_, ID('c','o','6','4'), &e);
        }
        if (!q || rd(s, q, t, 8) < 8 || !s->cn)
            continue;
        s->on = be(t + 4);
        s->to.pos = q + 8;
        q = atom(s, b, be_, ID('s','t','t','s'), &e);
        s->rate = r->rate;
        if (q && rd(s, q, t, 8) >= 8 && mds && r->rate) {
            s->tn = be(t + 4);
            s->ts.pos = q + 8;
            s->scale = mds;
            r->total = mt(s, mdl);
            r->flags = RF_SEEK;
            if (mdl && mds)
                r->bitrate = muldiv(s->end, muldiv(mds, 8, 1), mdl);
        }
        r->flags |= RF_PACKET;
        return RDR_OK;
    }
    return RDR_EMPTY;
}
static void m4a_chunk(S *s)             /* naechstes Stueck beginnen         */
{
    while (s->ci + 1 < s->cn && g4(s, &s->tc, muldiv(s->ci + 1, 3, 1)) <= s->ck + 1)
        s->ci++;
    s->cleft = g4(s, &s->tc, muldiv(s->ci, 3, 1) + 1);
    s->opos = s->co64 ? g4(s, &s->to, (s->ck << 1) + 1) : g4(s, &s->to, s->ck);
    s->ck++;
}
static unsigned m4a_next(S *s, BUF *buf, unsigned size)
{
    u32 n;
    for (;;) {
        if (s->zi >= s->zn)
            return 0;
        if (!s->cleft) {
            if (s->ck >= s->on)
                return 0;
            m4a_chunk(s);
            if (!s->cleft)
                return 0;
        }
        n = s->zfix ? s->zfix : g4(s, &s->tz, s->zi);
        s->zi++;
        s->cleft--;
        s->opos += n;
        if (n && n <= size)             /* leer oder zu gross: auslassen     */
            return rd(s, s->opos - n, buf, (unsigned)n) == n ? (unsigned)n : 0;
    }
}
static u32 m4a_seek(S *s, u32 want)
{
    u32 i, n, d, acc = 0, pk = 0, w, f, l, per, k;
    w = s->scale == s->rate ? want : muldiv(want, s->scale, s->rate);
    for (i = 0; i < s->tn; i++) {
        n = g4(s, &s->ts, i << 1);
        d = g4(s, &s->ts, (i << 1) + 1);
        if (!n && !d)
            break;                      /* Tabelle abgeschnitten             */
        l = muldiv(n, d, 1);
        if (d && w - acc < l) {
            k = muldiv(w - acc, 1, d);
            pk += k;
            acc += muldiv(k, d, 1);
            break;
        }
        acc += l;
        pk += n;
    }
    if (pk > s->zn)
        pk = s->zn;
    s->zi = s->ci = s->ck = s->cleft = 0;
    w = pk;                             /* noch zu ueberspringende Pakete    */
    for (;;) {                          /* Zeile von stsc                    */
        f = g4(s, &s->tc, muldiv(s->ci, 3, 1));
        per = g4(s, &s->tc, muldiv(s->ci, 3, 1) + 1);
        l = s->ci + 1 < s->cn ? g4(s, &s->tc, muldiv(s->ci + 1, 3, 1)) : s->on + 1;
        if (!per || !f || l < f)
            break;
        k = muldiv(w, 1, per);
        if (k < l - f || s->ci + 1 >= s->cn) {
            s->ck = f - 1 + k;
            w -= muldiv(k, per, 1);
            break;
        }
        w -= muldiv(l - f, per, 1);
        s->ci++;
    }
    s->zi = pk - w;
    if (s->ck < s->on)
        m4a_chunk(s);
    while (w-- && s->cleft) {
        s->opos += s->zfix ? s->zfix : g4(s, &s->tz, s->zi);
        s->zi++;
        s->cleft--;
    }
    return mt(s, acc);
}

/* ---- Ogg ------------------------------------------------------------- */
static int page(S *s)                   /* naechste Seite unseres Stroms     */
{
    u32 l, lim = s->gpos + 0x20000UL;
    unsigned i, k;
    u8 RD_FAR *t = s->t;
    for (;;) {
        k = rd(s, s->gpos, t, 27);
        if (k < 27)
            return 0;
        if (be(t) != ID('O','g','g','S')) {
            for (i = 1; i < 24 && be(t + i) != ID('O','g','g','S'); i++)
                ;
            s->gpos += i;               /* verlorene Stelle: weitersuchen    */
            if (s->gpos > lim)
                return 0;
            continue;
        }
        s->gn = t[26];
        if (rd(s, s->gpos + 27, s->gs, s->gn) < s->gn)
            return 0;
        s->gpos += 27 + (unsigned)s->gn;
        s->gcont = t[5] & 1;
        s->gi = 0;
        s->gran = t[10] | t[11] ? 0xFFFFFFFFUL : (u32)t[6] | (u32)t[7] << 8 |
                  (u32)t[8] << 16 | (u32)t[9] << 24;
        l = be(t + 14);
        if (!s->gser)
            s->gser = l;
        if (l == s->gser)
            return 1;
        for (i = 0; i < s->gn; i++)
            s->gpos += s->gs[i];
        lim = s->gpos + 0x20000UL;
    }
}
static void page_skip(S *s)
{
    while (s->gi < s->gn)
        s->gpos += s->gs[s->gi++];
}
/* ein Paket; zu lange werden gekuerzt (nur Kommentare) */
static unsigned ogg_next(S *s, BUF *buf, unsigned size)
{
    unsigned have, n;
    u8 c, on_;
again:
    have = 0;
    c = 255;
    on_ = 0;
    while (c == 255) {
        if (s->gi >= s->gn) {
            if (!page(s))
                return have;
            if (!on_ && s->gcont)       /* Rest eines Pakets, dessen Anfang fehlt */
                while (s->gi < s->gn) {
                    c = s->gs[s->gi++];
                    s->gpos += c;
                    if (c < 255)
                        break;
                }
            c = 255;
            continue;
        }
        on_ = 1;
        n = c = s->gs[s->gi++];
        if (n > size - have)
            n = size - have;
        if (n && rd(s, s->gpos, buf + have, n) < n)
            return 0;
        have += n;
        s->gpos += c;
    }
    if (!have)
        goto again;
    return have;
}
static int ogg(S *s, struct rdr_req RD_FAR *r)
{
    unsigned a, b, i;
    u32 p, k;
    BUF *buf = r->buf;
    /* drei Koepfe; der mittlere (Kommentar) wird als leer weitergereicht */
    a = ogg_next(s, buf + 8, 300);
    if (a >= 19 && be(buf + 8) == ID('O','p','u','s') && be(buf + 12) == ID('H','e','a','d')) {
        r->chans = buf[8 + 9];
        r->rate = 48000;                /* die Rate im Kopf nennt nur das
                                           Original                          */
        s->pre = buf[8 + 10] | (unsigned)buf[8 + 11] << 8;
        r->off = 8;
        r->len = (unsigned short)a;
        r->format = LID('o','p','u','s');
        ogg_next(s, buf + 8 + a, 16);   /* Kommentar                         */
        goto known;
    }
    if (a != 30 || buf[8] != 1 || buf[9] != 'v')
        return RDR_EMPTY;
    r->chans = buf[8 + 11];
    r->rate = buf[8 + 12] | (u32)buf[8 + 13] << 8 | (u32)buf[8 + 14] << 16;
    ogg_next(s, buf + 8 + a, 16);
    b = ogg_next(s, buf + 8 + a, r->bufsize - 8 - a);
    if (b < 8 || buf[8 + a] != 5)
        return RDR_EMPTY;
    i = 5;
    buf[i] = 2;                         /* zwei Laengen, dann die Koepfe     */
    buf[i + 1] = (u8)a;
    buf[i + 2] = 0;
    r->off = (unsigned short)i;
    r->len = (unsigned short)(3 + a + b);
    r->format = LID('v','o','r','b');
known:
    r->flags = RF_PACKET;
    page_skip(s);                       /* Ton beginnt auf einer neuen Seite */
    s->data = s->gpos;
    /* Laenge: letzte Seite, von hinten in Schritten zu 64 KB gesucht */
    for (k = 0x10000UL; ; k <<= 1) {
        p = s->end - s->data > k ? s->end - k : s->data;
        s->gpos = p;
        while (page(s)) {
            if (s->gran != 0xFFFFFFFFUL)
                r->total = s->gran;
            page_skip(s);
        }
        if (r->total || p == s->data || k > 0x100000UL)
            break;
    }
    r->total = r->total > s->pre ? r->total - s->pre : 0;
    if (r->total && r->rate) {
        r->flags |= RF_SEEK;
        r->bitrate = muldiv(s->end - s->data, muldiv(r->rate, 8, 1), r->total);
    }
    s->gpos = s->data;
    s->gn = s->gi = 0;
    return RDR_OK;
}
static u32 ogg_seek(S *s, u32 want)     /* halbieren nach der Stelle je Seite */
{
    u32 lo = s->data, hi = s->end, mid, got = 0;
    while (want && hi - lo > 0x1000) {
        mid = lo + ((hi - lo) >> 1);
        s->gpos = mid;
        do {
            if (!page(s) || s->gpos >= hi) {
                s->gran = 0xFFFFFFFFUL;
                break;
            }
            page_skip(s);
        } while (s->gran == 0xFFFFFFFFUL);
        if (s->gran == 0xFFFFFFFFUL || s->gran > want)
            hi = mid;
        else {
            lo = s->gpos;
            got = s->gran;
        }
    }
    s->gpos = lo;
    s->gn = s->gi = 0;
    /* die letzten paar Seiten der Reihe nach */
    while (want && page(s)) {
        if (s->gran != 0xFFFFFFFFUL && s->gran > want)
            break;
        page_skip(s);
        lo = s->gpos;
        if (s->gran != 0xFFFFFFFFUL)
            got = s->gran;
    }
    s->gpos = lo;
    s->gn = s->gi = 0;
    return got;
}

/* ---- FLAC -------------------------------------------------------------- */
static int flac(S *s, struct rdr_req RD_FAR *r)
{
    u32 p = s->gpos + 4;
    u8 RD_FAR *t = s->t;
    BUF *b = r->buf;
    do {
        if (rd(s, p, t, 4) < 4)
            return RDR_EMPTY;
        p += 4;
        if (!(t[0] & 0x7F) && !r->len) {                /* STREAMINFO        */
            if (rd(s, p, b, 34) < 34)
                return RDR_EMPTY;
            r->len = 34;
            r->rate = (u32)b[10] << 12 | (u32)b[11] << 4 | b[12] >> 4;
            r->chans = (b[12] >> 1 & 7) + 1;
            if (!(b[13] & 15))
                r->total = be(b + 14);
            s->spf = (u32)b[0] << 8 | b[1];
        }
        p += (u32)t[1] << 16 | (u32)t[2] << 8 | t[3];
    } while (!(t[0] & 0x80));
    r->format = LID('f','l','a','c');
    s->data = s->gpos = p;
    if (r->total && r->rate) {
        r->flags = RF_SEEK;
        r->bitrate = muldiv(s->end - p, muldiv(r->rate, 8, 1), r->total);
    }
    return r->len ? RDR_OK : RDR_EMPTY;
}
/* Rahmenkopf bei p? -> Stelle in Werten, FFFFFFFFh = nein */
static u32 flac_hdr(S *s, const u8 RD_FAR *p)
{
    unsigned n, i, k;
    u8 c = 0;
    u32 v;
    if (p[0] != 0xFF || (p[1] & 0xFE) != 0xF8 || !(p[2] >> 4) || (p[2] & 15) == 15 ||
        p[3] >> 4 > 10 || (p[3] & 1))
        return 0xFFFFFFFFUL;
    v = p[4];
    for (n = 0; n < 7 && v & (0x80 >> n); n++)
        ;
    if (n == 1 || n == 7)
        return 0xFFFFFFFFUL;
    if (n)
        v &= 0x7F >> n;
    for (i = 1; i < n; i++) {
        if ((p[4 + i] & 0xC0) != 0x80)
            return 0xFFFFFFFFUL;
        v = v << 6 | (p[4 + i] & 0x3F);
    }
    n = 4 + (n ? n : 1);
    k = p[2] >> 4;
    n += k == 6 ? 1 : k == 7 ? 2 : 0;
    k = p[2] & 15;
    n += k == 12 ? 1 : k > 12 ? 2 : 0;
    for (i = 0; i < n; i++) {           /* CRC-8, x^8 + x^2 + x + 1          */
        c ^= p[i];
        for (k = 0; k < 8; k++)
            c = (u8)(c & 0x80 ? c << 1 ^ 7 : c << 1);
    }
    if (c != p[n])
        return 0xFFFFFFFFUL;
    return p[1] & 1 ? v : muldiv(v, s->spf, 1);
}
/* ersten Rahmen ab *p suchen (vor lim) */
static u32 flac_find(S *s, u32 RD_FAR *p, u32 lim, BUF *buf, unsigned size)
{
    unsigned n, i;
    u32 v;
    while (*p < lim) {
        n = rd(s, *p, buf, size);
        if (n < 16)
            break;
        for (i = 0; i + 16 <= n; i++)
            if (buf[i] == 0xFF && (v = flac_hdr(s, buf + i)) != 0xFFFFFFFFUL) {
                *p += i;
                return v;
            }
        *p += n - 15;
    }
    return 0xFFFFFFFFUL;
}
static u32 flac_seek(S *s, u32 want, BUF *buf, unsigned size)
{
    u32 lo = s->data, hi = s->end, p, v, at = 0;
    if (size > 0x4000)
        size = 0x4000;
    while (want && hi - lo > 0x800) {
        p = lo + ((hi - lo) >> 1);
        v = flac_find(s, &p, hi, buf, size);
        if (v == 0xFFFFFFFFUL || v > want)
            hi = lo + ((hi - lo) >> 1);
        else {
            lo = p + 1;                 /* dieser Rahmen beginnt frueh genug */
            at = v;
            s->gpos = p;
        }
    }
    if (!at)
        s->gpos = s->data;
    return at;
}

/* ---- ADTS -------------------------------------------------------------- */
static unsigned adts_hdr(S *s, u32 p)   /* Kopf bei p -> Laenge, 0 = keiner  */
{
    u8 RD_FAR *t = s->t;
    if (rd(s, p, t, 7) < 7 || t[0] != 0xFF || (t[1] & 0xF6) != 0xF0)
        return 0;
    p = (unsigned)(t[3] & 3) << 11 | (unsigned)t[4] << 3 | t[5] >> 5;
    return p > 7 ? (unsigned)p : 0;
}
static unsigned adts_next(S *s, BUF *buf, unsigned size)
{
    unsigned n;
    while (!(n = adts_hdr(s, s->gpos)) || n > size) {
        if (++s->gpos >= s->end)        /* nach einem Fehler: weitersuchen   */
            return 0;
    }
    s->gpos += n;
    return rd(s, s->gpos - n, buf, n) == n ? n : 0;
}
static int adts(S *s, struct rdr_req RD_FAR *r)
{
    static const unsigned short sr[13] = { 48000, 44100, 32000, 24000, 22050, 16000,
                                           12000, 11025, 8000, 7350 };
    unsigned n, i, k;
    u32 p = s->gpos, sum = 0;
    n = adts_hdr(s, p);
    if (!n)
        return RDR_NOTMINE;
    k = s->t[2] >> 2 & 15;
    r->rate = k == 0 ? 96000UL : k == 1 ? 88200UL : k == 2 ? 64000UL : k < 13 ? sr[k - 3] : 0;
    r->chans = (unsigned short)((s->t[2] & 1) << 2 | s->t[3] >> 6);
    r->format = LID('a','a','c',' ');
    r->flags = RF_PACKET;
    for (i = 0; i < 256 && (n = adts_hdr(s, p)) != 0; i++) {
        p += n;
        sum += n;
    }
    if (p < s->end && i < 2)
        return RDR_NOTMINE;             /* Zufall, kein Strom                */
    s->avg = muldiv(sum, 256, i);
    s->spf = 1024;
    if (r->rate) {                      /* Laenge geschaetzt                 */
        r->flags |= RF_SEEK;
        r->total = muldiv(muldiv(s->end - s->data, 256, s->avg), 1024, 1);
        r->bitrate = muldiv(s->avg, r->rate, 32768UL);
    }
    return RDR_OK;
}

/* ---- MPEG-Ton (Layer I bis III) ------------------------------------------ */
/* Kopf -> Rahmenlaenge, Rate und Werte je Rahmen; 0 = keiner */
static unsigned mpeg_hdr(u32 h, u32 RD_FAR *rate, u32 RD_FAR *spf)
{
    static const unsigned short br[5][15] = {
        { 0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448 },
        { 0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384 },
        { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 },
        { 0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256 },
        { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 }
    };
    static const unsigned short sr[3] = { 44100, 48000, 32000 };
    unsigned v = (unsigned)(h >> 19) & 3, l = 4 - ((unsigned)(h >> 17) & 3),
             b = (unsigned)(h >> 12) & 15, f = (unsigned)(h >> 10) & 3, pad = (unsigned)(h >> 9) & 1;
    u32 n;
    if ((h >> 21) != 0x7FF || v == 1 || l == 4 || !b || b == 15 || f == 3)
        return 0;
    *rate = sr[f] >> (v == 3 ? 0 : v == 2 ? 1 : 2);
    *spf = l == 1 ? 384 : l == 3 && v != 3 ? 576 : 1152;
    b = br[v == 3 ? l - 1 : l == 1 ? 3 : 4][b];
    if (l == 1) {
        n = muldiv(b, 12000, *rate);
        return ((unsigned)n + pad) << 2;
    }
    n = muldiv(b, muldiv(*spf, 125, 1), *rate);
    return (unsigned)n + pad;
}
/* ersten Rahmen ab p suchen (vor lim), dem ein gleichartiger folgt */
static u32 mpeg_find(S *s, u32 p, u32 lim)
{
    struct tab RD_FAR *w = &s->tz;      /* Fenster, sonst nur fuer M4A       */
    u32 h, rate, spf;
    unsigned n, i, k = 0;
    w->at = p;
    for (i = 0; p < lim; p++, i++) {
        if (i + 4 > k) {
            w->at = p;
            i = 0;
            k = rd(s, p, w->b, 64);
            if (k < 4)
                break;
        }
        if (w->b[i] != 0xFF)
            continue;
        h = be(w->b + i);
        n = mpeg_hdr(h, &rate, &spf);
        if (!n || (s->hdr && ((h ^ s->hdr) & 0xFFFE0C00UL)))
            continue;
        if (rd(s, p + n, s->t, 4) < 4 || !((be(s->t) ^ h) & 0xFFFE0C00UL))
            return p;                   /* auch der letzte Rahmen            */
    }
    return 0xFFFFFFFFUL;
}
static int mpeg(S *s, struct rdr_req RD_FAR *r, int look)
{
    u32 p, h, n, frames = 0, bytes = 0;
    unsigned fl, x, i;
    BUF *b = r->buf;
    p = mpeg_find(s, s->gpos, s->gpos + (look ? 0x4000UL : 1));
    if (p == 0xFFFFFFFFUL || rd(s, p, b, 256) < 8)
        return RDR_NOTMINE;
    s->data = s->gpos = p;
    s->hdr = h = be(b);
    fl = mpeg_hdr(h, &r->rate, &s->spf);
    s->rate = r->rate;
    r->chans = (h >> 6 & 3) == 3 ? 1 : 2;
    r->format = LID('m','p','3',' ');
    n = s->end;                         /* ID3v1 am Ende gehoert nicht dazu  */
    if (n > 128 && rd(s, n - 128, s->t, 3) == 3 &&
        s->t[0] == 'T' && s->t[1] == 'A' && s->t[2] == 'G')
        n -= 128;
    s->end = n;
    n -= p;
    x = 4 + ((h >> 19 & 3) == 3 ? r->chans == 1 ? 17 : 32 : r->chans == 1 ? 9 : 17);
    if (be(b + x) == ID('X','i','n','g') || be(b + x) == ID('I','n','f','o')) {
        i = x + 8;
        if (b[x + 7] & 1) {
            frames = be(b + i);
            i += 4;
        }
        if (b[x + 7] & 2) {
            bytes = be(b + i);
            i += 4;
        }
        s->vbr = 2;
        if (b[x + 7] & 4) {
            for (x = 0; x < 100; x++)
                s->toc[x] = b[i + x];
            s->vbr = 1;
        }
    } else if (be(b + 36) == ID('V','B','R','I')) {
        bytes = be(b + 46);
        frames = be(b + 50);
        s->vbr = 2;
    }
    if (bytes && bytes < n)
        n = bytes;
    s->end = p + n;
    if (frames)
        s->avg = muldiv(n, 256, frames);
    else {                              /* gleiche Bitrate angenommen        */
        s->vbr = 0;
        s->avg = (u32)fl << 8;
        if ((h >> 17 & 3) != 3) {       /* genauer als mit gerundeter Laenge */
            u32 rt, sp;
            fl = mpeg_hdr(h & ~0x200UL, &rt, &sp);
            /* Bitrate = fl * rate / (spf / 8): auf 8 kbit/s gerundet        */
            i = (unsigned)muldiv(muldiv(fl + 1, muldiv(rt, 8, 1), sp), 1, 8000);
            s->avg = muldiv(muldiv(i, 1000, 1), sp << 8, rt);
        }
    }
    if (s->avg) {
        if (!frames)
            frames = muldiv(n, 256, s->avg);
        r->total = muldiv(frames, s->spf, 1);
        r->bitrate = muldiv(s->avg, r->rate, s->spf << 5);
        r->flags = RF_SEEK;
        s->total = r->total;
    }
    return RDR_OK;
}
static u32 mpeg_seek(S *s, u32 want)
{
    u32 len = s->end - s->data, p, a, b, f;
    unsigned i;
    if (!want) {
        s->gpos = s->data;
        return 0;
    }
    if (want >= s->total) {
        s->gpos = s->end;
        return s->total;
    }
    if (s->vbr == 1) {                  /* TOC: 100 Stellen in 1/256         */
        f = muldiv(want, 25600, s->total);
        i = (unsigned)(f >> 8);
        a = s->toc[i];
        b = i < 99 ? s->toc[i + 1] : 256;
        if (b < a)
            b = a;
        a = (a << 8) + muldiv(b - a, f & 255, 1);
        p = muldiv(a, len, 65536UL);
    } else {                            /* zwei Rahmen frueher ist unnoetig  */
        f = muldiv(want, 1, s->spf);
        want = muldiv(f, s->spf, 1);
        p = muldiv(f, s->avg, 256);
    }
    p = mpeg_find(s, s->data + p, s->data + p + 0x2000UL);
    s->gpos = p == 0xFFFFFFFFUL ? s->end : p;
    return want;
}

/* ---- WAV, AIFF ----------------------------------------------------------- */
static u32 le(const u8 RD_FAR *p)
{
    return (u32)(p[2] | (unsigned)p[3] << 8) << 16 | (p[0] | (unsigned)p[1] << 8);
}
/* WAVEFORMATEX in buf (len Byte), Tondaten s->data bis s->end */
static int wfx(S *s, struct rdr_req RD_FAR *r, unsigned len, u32 format, u32 fact)
{
    BUF *b = r->buf;
    unsigned tag = b[0] | (unsigned)b[1] << 8, i;
    if (tag == 0xFFFE)
        tag = len >= 40 ? b[24] | (unsigned)b[25] << 8 : 0;
    r->format = format ? format :
                tag == 1 || tag == 3 ? LID('p','c','m',' ') :
                tag == 2 ? LID('m','s','a','d') : tag == 0x11 ? LID('i','m','a','w') :
                tag == 6 ? LID('a','l','a','w') : tag == 7 ? LID('u','l','a','w') :
                tag == 0x160 ? LID('w','m','a','1') : tag == 0x161 ? LID('w','m','a','2') : 0;
    if (!r->format)
        return RDR_EMPTY;
    r->chans = b[3] ? 0 : b[2];
    r->rate = le(b + 4);
    s->align = b[12] | (unsigned)b[13] << 8;
    if (!r->chans || !s->align || !r->rate)
        return RDR_ERR;
    r->len = (unsigned short)len;
    r->flags = RF_SEEK;
    s->spf = 1;
    if (tag == 0x160 || tag == 0x161) { /* Zeit nur ueber die Bitrate        */
        r->bitrate = muldiv(le(b + 8), 8, 1);
        if (!r->bitrate)
            return RDR_ERR;
        s->spf = muldiv(muldiv(s->align, 8, 1), r->rate, r->bitrate);
        if (!s->spf)
            return RDR_ERR;
        r->total = muldiv(s->end - s->data, s->spf, s->align);
        return RDR_OK;
    }
    if (tag == 6 || tag == 7) {
        s->align = 64U * r->chans;      /* A-law, u-law: Raten je 64 Werte   */
        s->spf = 64;
    }
    if (tag == 2 || tag == 0x11) {
        s->spf = len >= 20 ? b[18] | (unsigned)b[19] << 8 : 0;
        i = (tag == 2 ? 7 : 4) * r->chans;
        if (s->align <= i)
            return RDR_ERR;
        if (!s->spf)
            s->spf = muldiv((unsigned)s->align - i, 2, r->chans) + (tag == 2 ? 2 : 1);
    }
    r->total = muldiv(s->end - s->data, s->spf, s->align);
    if (fact && fact < r->total)
        r->total = fact;
    r->bitrate = muldiv(muldiv(r->rate, s->align, s->spf), 8, 1);
    return RDR_OK;
}

static int wav(S *s, struct rdr_req RD_FAR *r, int look)
{
    u8 RD_FAR *t = s->t;
    BUF *b = r->buf;
    u32 p = s->gpos + 12, n, fact = 0;
    unsigned tag = 0, len = 0;
    if (rd(s, s->gpos, t, 12) < 12 || be(t + 8) != ID('W','A','V','E'))
        return RDR_NOTMINE;
    for (;;) {
        if (p >= s->end || rd(s, p, t, 12) < 8)
            return RDR_NOTMINE;
        n = le(t + 4);
        p += 8;
        if (be(t) == ID('d','a','t','a'))
            break;
        if (be(t) == ID('f','a','c','t') && n >= 4)
            fact = le(t + 8);
        if (be(t) == ID('f','m','t',' ')) {
            len = n > 256 ? 256 : (unsigned)n;
            if (len < 16 || rd(s, p, b, len) < len)
                return RDR_NOTMINE;
            tag = b[0] | (unsigned)b[1] << 8;
        }
        n += n & 1;
        if (n > s->end - p)
            return RDR_NOTMINE;
        p += n;
    }
    if (!len)
        return RDR_NOTMINE;
    if (n < s->end - p && n)
        s->end = p + n;
    s->gpos = s->data = p;
    if (tag == 0x55 || tag == 0x50) {
        s->kind = K_MPEG;
        return mpeg(s, r, look);
    }
    return wfx(s, r, len, 0, fact);
}

static int aiff(S *s, struct rdr_req RD_FAR *r)
{
    u8 RD_FAR *t = s->t;
    BUF *b = r->buf;
    u32 p = s->gpos + 12, n, comp = 0, from = 0, to = 0, frames = 0, rate = 0, f = 0;
    unsigned ch = 0, bits = 0, by, tag = 1, i;
    if (rd(s, s->gpos, t, 12) < 12 || be(t + 8) >> 8 != ID(0,'A','I','F'))
        return RDR_NOTMINE;
    while ((!from || !ch) && p < s->end && rd(s, p, t, 40) >= 8) {
        n = be(t + 4);
        p += 8;
        if (be(t) == ID('C','O','M','M') && n >= 18) {
            ch = (unsigned)t[8] << 8 | t[9];
            frames = be(t + 10);
            bits = (unsigned)t[14] << 8 | t[15];
            i = 16383 + 31 - ((unsigned)(t[16] & 0x7F) << 8 | t[17]);
            if (i < 32)                 /* 80-Bit-Gleitkomma                 */
                rate = be(t + 18) >> i;
            comp = n >= 22 ? be(t + 26) : 0;
        }
        if (n > s->end - p)
            n = s->end - p;
        if (be(t) == ID('S','S','N','D') && n > 8) {
            from = p + 8 + be(t + 8);
            to = p + n;
        }
        p += n + (n & 1);
    }
    if (!ch || !from)
        return RDR_NOTMINE;
    if (from >= to || ch > 255)
        return RDR_ERR;
    s->gpos = s->data = from;
    s->end = to;
    by = (bits + 7) >> 3;
    f = LID('p','c','m','b');
    if (comp == ID('s','o','w','t')) {
        if (by > 1)
            f = LID('p','c','m',' ');
    } else if (comp == ID('r','a','w',' '))
        f = LID('p','c','m',' ');
    else if (comp == ID('f','l','3','2') || comp == ID('F','L','3','2')) {
        tag = 3;
        by = 4;
    } else if (comp == ID('f','l','6','4') || comp == ID('F','L','6','4')) {
        tag = 3;
        by = 8;
    } else if (comp == ID('i','n','2','4'))
        by = 3;
    else if (comp == ID('i','n','3','2'))
        by = 4;
    else if (comp == ID('u','l','a','w') || comp == ID('U','L','A','W')) {
        tag = 7;
        by = 1;
        f = 0;
    } else if (comp == ID('a','l','a','w') || comp == ID('A','L','A','W')) {
        tag = 6;
        by = 1;
        f = 0;
    } else if (comp && comp != ID('N','O','N','E') && comp != ID('t','w','o','s'))
        return RDR_EMPTY;
    if (!by || by > 8)
        return RDR_ERR;
    for (i = 0; i < 18; i++)
        b[i] = 0;
    b[0] = (u8)tag;
    b[2] = (u8)ch;
    for (i = 0; i < 4; i++)
        b[4 + i] = (u8)(rate >> (i << 3));
    i = by * ch;
    b[12] = (u8)i;
    b[13] = (u8)(i >> 8);
    b[14] = (u8)(by << 3);
    return wfx(s, r, 18, f, frames);
}

/* ---- ASF (WMA) ------------------------------------------------------------ */
#define GUID(p, a, b) (be(p) == (a) && be((p) + 4) == (b))
static u32 fld(const u8 RD_FAR *t, unsigned RD_FAR *i, unsigned art)
{
    const u8 RD_FAR *p = t + *i;
    art &= 3;
    *i += art == 3 ? 4 : art;
    return art == 3 ? le(p) : art == 2 ? p[0] | (unsigned)p[1] << 8 : art ? p[0] : 0;
}
/* naechster Teil unseres Stroms -> osize .. dlen; 0 = Ende */
static int asf_pay(S *s)
{
    u8 RD_FAR *t = s->t;
    unsigned i, k, fl;
    u32 n, pad, off, rep;
    for (;;) {
        if (s->cp < s->ce) {            /* kleine Objekte, je mit Laenge     */
            if (rd(s, s->cp, t, 1) < 1)
                return 0;
            s->dpos = s->cp + 1;
            s->osize = s->dlen = t[0];
            s->ooff = 0;
            s->cp = s->dpos + s->dlen;
            if (s->cp > s->ce || !s->dlen) {
                s->cp = s->ce = 0;
                continue;
            }
            return 1;
        }
        if (!s->nl) {                   /* neues Paket                       */
            if (s->gpos >= s->end || rd(s, s->gpos, t, 40) < 12)
                return 0;
            i = t[0] & 0x80 ? 1 + (t[0] & 15) : 0;
            fl = t[i++];
            s->pr = t[i++];
            n = fld(t, &i, fl >> 5);
            fld(t, &i, fl >> 1);
            pad = fld(t, &i, fl >> 3);
            i += 6;                     /* Sendezeit, Dauer                  */
            if (!n || n > s->psize)
                n = s->psize;
            s->multi = fl & 1;
            s->nl = 1;
            if (s->multi) {
                s->nl = t[i] & 63;
                s->lt = t[i++] >> 6;
            }
            s->pp = s->gpos + i;
            s->pe = pad < n ? s->gpos + n - pad : 0;
            s->gpos += s->psize;
        }
        if (s->pp >= s->pe || !s->nl || (k = rd(s, s->pp, t, 40)) < 8) {
            s->nl = 0;
            continue;
        }
        s->nl--;
        i = 1;
        fl = t[0] & 127;
        fld(t, &i, s->pr >> 4);
        off = fld(t, &i, s->pr >> 2);
        rep = fld(t, &i, s->pr);
        s->ooff = off;
        s->osize = 0;
        if (rep >= 8) {
            s->osize = le(t + i);
            s->otime = le(t + i + 4);
        } else if (rep == 1)
            s->otime = off;
        if (rep > s->pe - s->pp || i > s->pe - s->pp - rep) {
            s->nl = 0;
            continue;
        }
        s->pp += i + rep;
        n = s->pe - s->pp;
        if (s->multi) {
            if (rd(s, s->pp, t, 4) < 4) {
                s->nl = 0;
                continue;
            }
            i = 0;
            n = fld(t, &i, s->lt);
            s->pp += i;
        }
        if (s->pp > s->pe || n > s->pe - s->pp) {
            s->nl = 0;
            continue;
        }
        s->dpos = s->pp;
        s->dlen = n;
        s->pp += n;
        if (fl != s->sn || !n)
            continue;
        if (rep == 1) {
            s->cp = s->dpos;
            s->ce = s->pp;
            continue;
        }
        return 1;
    }
}
/* ein ganzes Objekt, entschraenkt, in vollen Bloecken */
static unsigned asf_next(S *s, BUF *buf, unsigned size)
{
    unsigned have = 0, total = 0, n, k, i, o, rows;
    while (asf_pay(s)) {
        if (!s->ooff) {
            have = 0;
            total = s->osize <= size ? (unsigned)s->osize : 0;
        }
        if (!total || s->ooff != have || s->dlen > total - have) {
            total = 0;                  /* Teile fehlen                      */
            continue;
        }
        n = (unsigned)s->dlen;
        if (s->span > 1 && total == muldiv(s->vp, s->span, 1)) {
            rows = s->vp / s->vc;
            for (; n; n -= k, have += k, s->dpos += k) {
                i = have / s->vc;
                o = have % s->vc;
                k = s->vc - o;
                if (k > n)
                    k = n;
                if (rd(s, s->dpos, buf + (i % rows * s->span + i / rows) * s->vc + o, k) < k)
                    return 0;
            }
        } else {
            if (rd(s, s->dpos, buf + have, n) < n)
                return 0;
            have += n;
        }
        if (have == total) {
            n = total - total % (unsigned)s->align;
            if (n)
                return n;
            total = 0;
        }
    }
    return 0;
}
static void asf_at(S *s, u32 pos)
{
    s->gpos = pos;
    s->nl = 0;
    s->cp = s->ce = 0;
}
static u32 asf_seek(S *s, u32 want)     /* halbieren nach der Zeit der Objekte */
{
    u32 lo = 0, hi = muldiv(s->end - s->data, 1, s->psize), mid, t = 0;
    want = muldiv(want, 1000, s->rate) + s->lead;
    while (hi - lo > 1) {
        mid = lo + ((hi - lo) >> 1);
        asf_at(s, s->data + muldiv(mid, s->psize, 1));
        while ((t = asf_pay(s)) != 0 && s->ooff)
            ;
        if (t && s->otime <= want)
            lo = mid;
        else
            hi = mid;
    }
    mid = s->data + muldiv(lo, s->psize, 1);
    asf_at(s, mid);
    while ((t = asf_pay(s)) != 0 && s->ooff)
        ;
    asf_at(s, mid);
    return lo && t && s->otime > s->lead ? muldiv(s->otime - s->lead, s->rate, 1000) : 0;
}
static int asf(S *s, struct rdr_req RD_FAR *r)
{
    u8 RD_FAR *t = s->t;
    BUF *b = r->buf;
    u32 p = s->gpos + 30, e, n, ms = 0, i;
    unsigned len = 0;
    int rc;
    if (rd(s, s->gpos, t, 30) < 30 || !GUID(t, 0x3026B275UL, 0x8E66CF11UL))
        return RDR_NOTMINE;
    e = s->gpos + le(t + 16);
    while (p + 24 <= e && rd(s, p, t, 24) == 24) {
        n = le(t + 16);
        if (n < 24 || le(t + 20) || n > e - p)
            break;
        if (GUID(t, 0xFBB31122UL, 0x23BDD211UL) || GUID(t, 0x14E68A29UL, 0x2226174CUL))
            return RDR_EMPTY;           /* verschluesselt                    */
        if (GUID(t, 0xA1DCAB8CUL, 0x47A9CF11UL) && n >= 104) {
            if (rd(s, p + 64, t, 40) < 40)
                return RDR_ERR;
            ms = muldiv(le(t + 4), 0xFFFFFFFFUL, 10000) + muldiv(le(t), 1, 10000);
            s->lead = le(t + 16);
            s->psize = le(t + 28);
        } else if (GUID(t, 0x9107DCB7UL, 0xB7A9CF11UL) && n > 96 && !len) {
            if (rd(s, p + 24, t, 54) < 54)
                return RDR_ERR;
            if (GUID(t, 0x409E69F8UL, 0x4D5BCF11UL)) {
                i = le(t + 40);         /* WAVEFORMATEX, Verschraenkung      */
                if (i > n - 78)
                    return RDR_ERR;
                if (t[49] & 0x80)
                    return RDR_EMPTY;
                s->sn = t[48] & 127;
                len = i > 256 ? 256 : (unsigned)i;
                if (len < 16 || rd(s, p + 78, b, len) < len)
                    return RDR_ERR;
                if (GUID(t + 16, 0x50CDC3BFUL, 0x8F61CF11UL) && le(t + 44) >= 5 &&
                    rd(s, p + 78 + i, t, 5) == 5) {
                    s->span = t[0];
                    s->vp = (unsigned short)(t[1] | (unsigned)t[2] << 8);
                    s->vc = (unsigned short)(t[3] | (unsigned)t[4] << 8);
                    if (!s->vc || s->vc > s->vp || s->vp % s->vc)
                        s->span = 0;
                }
            }
        }
        p += n;
    }
    if (!len)
        return RDR_EMPTY;
    if (rd(s, e, t, 50) < 50 || !GUID(t, 0x3626B275UL, 0x8E66CF11UL) ||
        s->psize < 32 || s->psize > 0x100000UL)
        return RDR_ERR;
    n = le(t + 16);
    if (!le(t + 20) && n > 50 && n < s->end - e)
        s->end = e + n;
    s->data = e + 50;
    rc = wfx(s, r, len, 0, 0);
    if (rc)
        return rc;
    s->rate = r->rate;
    ms = ms > s->lead ? ms - s->lead : 0;
    if (ms)
        r->total = muldiv(ms, r->rate, 1000);
    asf_at(s, s->data);
    return RDR_OK;
}

/* ---- Einsprung ----------------------------------------------------------- */
static void scpy(char RD_FAR *d, const char RD_FAR *t)
{
    while ((*d++ = *t++) != 0)
        ;
}
static int r_open(S *s, struct rdr_req RD_FAR *r)
{
    u8 RD_FAR *t = s->t;
    int look = r->flags & RO_EXT, rc;
    s->h = r->file;
    s->end = 0xFFFFFFFFUL;
    s->end = fsize(s);
    r->off = r->len = r->chans = r->flags = 0;
    r->format = r->rate = r->total = r->pos = r->bitrate = 0;
    if (r->bufsize < RD_MINBUF)
        return RDR_ERR;
    for (;;) {                          /* ID3v2 am Anfang, auch mehrere     */
        if (rd(s, s->gpos, t, 10) < 10)
            return RDR_NOTMINE;
        if (t[0] != 'I' || t[1] != 'D' || t[2] != '3')
            break;
        s->gpos += ((u32)(t[6] & 0x7F) << 21 | (u32)(t[7] & 0x7F) << 14 |
                    (unsigned)(t[8] & 0x7F) << 7 | (t[9] & 0x7F)) + (t[5] & 0x10 ? 20 : 10);
        look = 1;
    }
    s->data = s->gpos;
    if (be(t) == ID('f','L','a','C')) {
        s->kind = K_FLAC;
        return flac(s, r);
    }
    if (be(t + 4) == ID('f','t','y','p')) {
        s->kind = K_M4A;
        return m4a(s, r);
    }
    if (be(t) == ID('O','g','g','S')) {
        s->kind = K_OGG;
        return ogg(s, r);
    }
    if (be(t) == ID('R','I','F','F')) {
        s->kind = K_WAV;
        return wav(s, r, 1);
    }
    if (be(t) == ID('F','O','R','M')) {
        s->kind = K_WAV;
        rc = aiff(s, r);
        if (rc != RDR_NOTMINE)
            return rc;
        s->gpos = s->data;
        r->flags = 0;
    }
    if (be(t) == 0x3026B275UL) {
        s->kind = K_ASF;
        return asf(s, r);
    }
    s->kind = K_ADTS;
    rc = adts(s, r);
    if (rc == RDR_NOTMINE) {
        s->kind = K_MPEG;
        s->gpos = s->data;
        rc = mpeg(s, r, look);
    }
    return rc;
}
#ifndef __GNUC__
short __far __pascal __export RDRENTRY(struct rdr_req __far *r)
#else
short RDRENTRY(struct rdr_req *r)
#endif
{
    S *s = (S *)r->state;
    unsigned n;
    switch (r->fn) {
    case RD_INFO: {
        struct rdr_info RD_FAR *i = (struct rdr_info RD_FAR *)r->buf;
        i->abi = RDR_ABI;
        i->state = sizeof(struct st);
        scpy(i->name, "AT-DOS Audio");
        scpy(i->exts, r->bufsize < sizeof(*i) ? "MP3 MP2 MPA M4A MP4 AAC FLAC OGG OPUS AIF WMA" :
             "MP3 MP2 MPA M4A M4B MP4 AAC FLAC FLA OGG OGA OPUS OPU AIF AIFF AIFC WMA ASF");
        return RDR_OK;
    }
    case RD_OPEN:
        return (short)r_open(s, r);
    case RD_NEXT:
        switch (s->kind) {
        case K_M4A:
            n = m4a_next(s, r->buf, r->bufsize);
            break;
        case K_OGG:
            n = ogg_next(s, r->buf, r->bufsize);
            break;
        case K_ADTS:
            n = adts_next(s, r->buf, r->bufsize);
            break;
        case K_ASF:
            n = asf_next(s, r->buf, r->bufsize);
            break;
        default:                        /* Strom                             */
            n = r->bufsize;
            if (s->gpos >= s->end)
                n = 0;
            else if (n > s->end - s->gpos)
                n = (unsigned)(s->end - s->gpos);
            n = n ? rd(s, s->gpos, r->buf, n) : 0;
            s->gpos += n;
        }
        r->len = (unsigned short)n;
        return RDR_OK;
    case RD_SEEK:
        switch (s->kind) {
        case K_M4A:
            r->pos = m4a_seek(s, r->pos);
            break;
        case K_OGG:
            /* Opus braucht 80 ms, bis es eingeschwungen ist */
            if (s->pre)
                r->pos = r->pos > 3840 ? r->pos + s->pre - 3840 : 0;
            r->pos = ogg_seek(s, r->pos);
            r->pos = r->pos > s->pre ? r->pos - s->pre : 0;
            break;
        case K_FLAC:
            r->pos = flac_seek(s, r->pos, r->buf, r->bufsize);
            break;
        case K_ADTS:
            r->pos = muldiv(r->pos, 1, s->spf);
            s->gpos = s->data + muldiv(r->pos, s->avg, 256);
            r->pos = muldiv(r->pos, s->spf, 1);
            while (r->pos && s->gpos < s->end &&
                   (!(n = adts_hdr(s, s->gpos)) || (s->gpos + n < s->end && !adts_hdr(s, s->gpos + n))))
                s->gpos++;
            break;
        case K_ASF:
            r->pos = asf_seek(s, r->pos);
            break;
        case K_WAV:
            r->pos = muldiv(r->pos, 1, s->spf);
            s->gpos = s->data + muldiv(r->pos, s->align, 1);
            r->pos = muldiv(r->pos, s->spf, 1);
            break;
        default:
            r->pos = mpeg_seek(s, r->pos);
        }
        return RDR_OK;
    }
    return RDR_ERR;
}
