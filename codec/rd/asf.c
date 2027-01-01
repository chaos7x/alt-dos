/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * asf.c - Dateileser ASF.RDR (codec/reader.h 1.2, docs/MEDIEN.md): WMV- und
 * ASF-Filme. Nach "Advanced Systems Format Specification" Revision 01.20.
 * WMA-Dateien ohne Bild liest weiter AUDIO.RDR; hier landen davon nur die
 * neueren Tonformate (WMA Pro, Lossless, Voice).
 *
 * Eine ASF-Datei besteht aus gleich grossen Paketen mit Teilen der Bilder und
 * Tonbloecke, die Zeiten stehen in Millisekunden bei jedem Teil. Gesprungen
 * wird durch Halbieren nach der Zeit, dann rueckwaerts bis zum I-Bild; steht
 * hinten eine Liste (Simple Index), sagt sie, wo es liegt.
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
#include "tags.h"

#define NONE    0xFFFFFFFFUL
#define NEG(x)  ((x) & 0x80000000UL)
#define NTRK    8
#define ABUF    8192U                   /* ein Tonblock, der ganz sein muss  */

struct trk {
    u8  kind, sn, pack, bmih;           /* RK_*; Stream Number; RT_PACKET, neue Art */
    u32 format, fpos, flen;
    u32 rate, bitrate;
    u16 chans, bits;
    u16 span, vp, vc;                   /* Ton verschraenkt                  */
    u32 w, h, anum, aden;
    u32 per;                            /* Bilddauer in 100 ns, 0 = unbekannt */
    u32 fnum, fden;
    u32 got;                            /* so viel vom Objekt ist da, NONE = kaputt */
};
#include "rdfile.h"
struct st {
    u32 end, data, psize, lead, dur;    /* Pakete von data bis end; ms       */
    u16 ntrk;
    u8  vt, cur;                        /* erste Bildspur, 0xFF = keine      */
    struct trk t[NTRK];
    u32 t0, last;                       /* Zeit von Bild 0; des letzten (ms) */
    u32 idx, idxn, idxt;                /* Simple Index: Stelle, Anzahl, Abstand ms */
    /* Paket */
    u32 gpos, ppos, pp, pe;             /* naechstes; dieses, Teil, Ende     */
    u32 cp, ce;                         /* kleine Objekte in einem Teil      */
    u16 nl;
    u8  pr, lt, multi, sn, key, dt;
    u32 ooff, osize, otime, dpos, dlen; /* dieser Teil                       */
    /* Ausgabe */
    u32 left;
    u8  cflags, wait;                   /* wait = Bildspur + 1: bis zum I-Bild
                                           nichts davon                      */
    u16 an, ao;                         /* Tonblock in a                     */
    u8  b[48];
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
static unsigned le2(const u8 RD_FAR *p) { return p[0] | (unsigned)p[1] << 8; }
/* die ersten 8 Byte einer GUID reichen zum Unterscheiden */
#define GUID(p, a, b) (le4(p) == (a) && le4((p) + 4) == (b))

static u32 fld(const u8 RD_FAR *t, unsigned RD_FAR *i, unsigned art)
{
    const u8 RD_FAR *p = t + *i;
    art &= 3;
    *i += art == 3 ? 4 : art;
    return art == 3 ? le4(p) : art == 2 ? le2(p) : art ? p[0] : 0;
}
/* naechster Teil irgendeines Stroms -> sn, key, ooff, osize, otime, dpos,
   dlen; 0 = Ende */
static int part(S *s)
{
    BUF *t = s->b;
    unsigned i, k, fl;
    u32 n, pad, rep;
    for (;;) {
        if (s->cp < s->ce) {            /* kleine Objekte, je mit Laenge     */
            if (rdf(s, s->cp, t, 1) < 1)
                return 0;
            s->dpos = s->cp + 1;
            s->osize = s->dlen = t[0];
            s->ooff = 0;
            s->cp = s->dpos + s->dlen;
            if (s->cp > s->ce || !s->dlen) {
                s->cp = s->ce = 0;
                continue;
            }
            s->otime += s->dt;
            return 1;
        }
        if (!s->nl) {                   /* neues Paket                       */
            if (s->gpos >= s->end || rdf(s, s->gpos, t, 40) < 12)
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
            s->ppos = s->gpos;
            s->pp = s->gpos + i;
            s->pe = pad < n ? s->gpos + n - pad : 0;
            s->gpos += s->psize;
        }
        if (s->pp >= s->pe || !s->nl || (k = rdf(s, s->pp, t, 40)) < 8) {
            s->nl = 0;
            continue;
        }
        s->nl--;
        i = 1;
        s->sn = t[0] & 127;
        s->key = t[0] >> 7;
        fld(t, &i, s->pr >> 4);
        s->ooff = fld(t, &i, s->pr >> 2);
        rep = fld(t, &i, s->pr);
        s->osize = 0;
        if (rep >= 8) {
            s->osize = le4(t + i);
            s->otime = le4(t + i + 4);
        }
        s->dt = t[i];
        if (rep > s->pe - s->pp || i > s->pe - s->pp - rep) {
            s->nl = 0;
            continue;
        }
        s->pp += i + rep;
        n = s->pe - s->pp;
        if (s->multi) {
            if (rdf(s, s->pp, t, 4) < 4) {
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
        if (!n)
            continue;
        if (rep == 1) {                 /* ooff ist hier die Zeit            */
            s->otime = s->ooff - s->dt;
            s->cp = s->dpos;
            s->ce = s->pp;
            continue;
        }
        return 1;
    }
}
static void at(S *s, u32 pos)
{
    unsigned i;
    s->gpos = pos;
    s->nl = 0;
    s->cp = s->ce = s->left = 0;
    s->an = s->ao = s->wait = 0;
    for (i = 0; i < s->ntrk; i++)
        s->t[i].got = NONE;
}
static u32 pkt(S *s, u32 n) { return s->data + muldiv(n, s->psize, 1); }

/* ---- Kopf ----------------------------------------------------------------- */
static void gcd(u32 RD_FAR *a, u32 RD_FAR *b)
{
    u32 x = *a, y = *b, z;
    while (y) {
        z = x - muldiv(muldiv(x, 1, y), y, 1);
        x = y;
        y = z;
    }
    if (x > 1) {
        *a = muldiv(*a, 1, x);
        *b = muldiv(*b, 1, x);
    }
}
/* Stream Properties bei p (hinter Kennung und Laenge), n Byte */
static void stream(S *s, u32 p, u32 n, BUF *b)
{
    struct trk RD_FAR *t = &s->t[s->ntrk];
    u32 len;
    unsigned i, k;
    if (s->ntrk == NTRK || n < 54 || rdf(s, p, b, 54) < 54 || b[49] & 0x80)
        return;                         /* 0x80 = verschluesselt             */
    len = le4(b + 40);
    if (len > n - 54)
        return;
    t->sn = b[48] & 127;
    for (i = 0; i < s->ntrk; i++)
        if (s->t[i].sn == t->sn)
            return;
    t->got = NONE;
    p += 54;
    if (GUID(b, 0xF8699E40UL, 0x11CF5B4DUL) && len >= 16) {
        k = GUID(b + 16, 0xBFC3CD50UL, 0x11CF618FUL) && le4(b + 44) >= 5 &&
            rdf(s, p + len, b, 5) == 5;
        if (k) {                        /* Verschraenkung                    */
            t->span = b[0];
            t->vp = (u16)le2(b + 1);
            t->vc = (u16)le2(b + 3);
            if (!t->vc || t->vc > t->vp || t->vp % t->vc)
                t->span = 0;
        }
        i = len > 256 ? 256 : (unsigned)len;
        if (rdf(s, p, b, i) < i)
            return;
        k = le2(b);
        if (k == 0xFFFE && i >= 40)
            k = le2(b + 24);
        t->kind = RK_AUDIO;
        t->format = wtag(k);
        t->chans = b[3] ? 0 : b[2];
        t->rate = le4(b + 4);
        t->bitrate = muldiv(le4(b + 8), 8, 1);
        t->bits = (u16)le2(b + 14);
        t->fpos = p;
        t->flen = i;
        if (!t->chans || !t->rate || !t->format)
            return;
        t->pack = t->format == ID('a','a','c',' ') || t->format == ID('f','l','a','c') ||
                  t->format == ID('s','p','x',' ');
        if (t->format == ID('a','a','c',' ')) {
            t->fpos += 18;
            t->flen = i > 18 ? i - 18 : 0;
            if (k == 0x1610)            /* HEAACWAVEINFO                     */
                t->fpos += 12, t->flen = i > 30 ? i - 30 : 0;
        }
    } else if (GUID(b, 0xBC19EFC0UL, 0x11CF5B4DUL) && len >= 51) {
        if (rdf(s, p + 11, b, 40) < 40)
            return;
        t->kind = RK_VIDEO;
        t->w = le4(b + 4);
        t->h = le4(b + 8);
        if (NEG(t->h))
            t->h = 0UL - t->h;
        if (!t->w || !t->h || t->w > 16384 || t->h > 16384)
            return;
        t->format = vfour(le4(b + 16));
        t->fpos = p + 11;
        t->flen = len - 11;
        t->pack = 1;
        t->bmih = 1;                    /* welche Module die Angaben wie bekommen,
                                           steht bei vformat() in avi.c      */
        if (t->format == ID('d','i','v','3') || t->format == ID('m','p','4','2') ||
            t->format == ID('c','v','i','d') || t->format == ID('m','p','g','1')) {
            t->fpos += 40;
            t->flen -= 40;
            t->bmih = 0;
        } else if (t->format == ID('m','r','l','e') || t->format == ID('c','r','a','m') ||
                   t->format == ID('d','i','b',' '))
            t->bmih = 0;
        if (t->flen > 0xE00)
            t->flen = 0xE00;
        t->anum = t->aden = 1;
    } else
        return;
    s->ntrk++;
}
static int is(const u8 RD_FAR *a, unsigned n, const char RD_FAR *b)     /* UTF-16 */
{
    for (; n && *b; a += 2, b++, n--)
        if (a[0] != (u8)*b || a[1])
            return 0;
    return !*b && (!n || (!a[0] && !a[1]));
}
/* Objekte von p bis e; deep = im Header Extension Object. Zwei Durchgaenge:
   erst die Stroeme, dann was sich auf sie bezieht. 0 = verschluesselt */
static int objects(S *s, u32 p, u32 e, int second, int deep, BUF *b)
{
    BUF *g = s->b;
    struct trk RD_FAR *t;
    u32 n, q, x;
    unsigned i, k, m, num = 0;
    while (p < e && e - p >= 24 && num++ < 200 && rdf(s, p, g, 24) == 24) {
        n = le4(g + 16);
        if (n < 24 || le4(g + 20) || n > e - p)
            break;
        q = p + 24;
        if (GUID(g, 0x2211B3FBUL, 0x11D2BD23UL) || GUID(g, 0x298AE614UL, 0x4C172622UL))
            return 0;
        if (GUID(g, 0xB7DC0791UL, 0x11CFA9B7UL)) {
            if (!second)
                stream(s, q, n - 24, b);
        } else if (GUID(g, 0x5FBF03B5UL, 0x11CFA92EUL) && !deep && n > 46) {
            if (rdf(s, q + 18, b, 4) == 4) {    /* Header Extension          */
                x = le4(b);
                if (x > n - 46)
                    x = n - 46;
                if (!objects(s, q + 22, q + 22 + x, second, 1, b))
                    return 0;
            }
        } else if (GUID(g, 0x14E6A5CBUL, 0x4332C672UL) && n >= 88 && rdf(s, q, b, 64) == 64) {
            k = b[48] & 127;            /* Extended Stream Properties        */
            x = le4(b + 52);
            if (!le4(b + 56))
                for (i = 0; second && i < s->ntrk; i++)
                    if (s->t[i].sn == k)
                        s->t[i].per = x;
            k = le2(b + 60);            /* Namen, Erweiterungen, dann evtl. der
                                           Strom selbst                      */
            m = le2(b + 62);
            q += 64;
            x = p + n;
            for (; k && k < 64 && q + 4 <= x && rdf(s, q, b, 4) == 4; k--)
                q += 4 + le2(b + 2);
            for (; m && m < 64 && q + 22 <= x && rdf(s, q, b, 22) == 22; m--)
                if (le4(b + 18) > n)
                    q = x;
                else
                    q += 22 + le4(b + 18);
            if (!k && !m && q < x && x - q >= 24 && !second && rdf(s, q, b, 24) == 24 &&
                GUID(b, 0xB7DC0791UL, 0x11CFA9B7UL))
                stream(s, q + 24, x - q - 24, b);
        } else if (GUID(g, 0xC5F8CBEAUL, 0x48775BAFUL) && second && n > 26 && rdf(s, q, b, 2) == 2) {
            m = le2(b);                 /* Metadata                          */
            for (q += 2; m && q + 12 <= p + n && rdf(s, q, b, 44) >= 12; m--) {
                k = le2(b + 4);
                x = le4(b + 8);
                if (x > n)
                    break;
                if (k <= 32 && x <= 8 && rdf(s, q + 12 + k, g, 8) >= 2)
                    for (i = 0; i < s->ntrk; i++) {
                        t = &s->t[i];
                        if (t->kind != RK_VIDEO || (le2(b + 2) && le2(b + 2) != t->sn))
                            continue;
                        if (is(b + 12, k >> 1, "AspectRatioX"))
                            t->anum = x < 4 ? le2(g) : le4(g);
                        else if (is(b + 12, k >> 1, "AspectRatioY"))
                            t->aden = x < 4 ? le2(g) : le4(g);
                    }
                q += 12 + k + x;
            }
        } else if (GUID(g, 0x7BF875CEUL, 0x11D1468DUL) && second && n > 26 && rdf(s, q, b, 2) == 2) {
            m = le2(b);                 /* Bitraten                          */
            for (q += 2; m && q + 6 <= p + n && rdf(s, q, b, 6) == 6; m--, q += 6)
                for (i = 0; i < s->ntrk; i++)
                    if (s->t[i].sn == (b[0] & 127))
                        s->t[i].bitrate = le4(b + 2);
        }
        p += n;
    }
    return 1;
}
static unsigned track(S *s)             /* Spur zum Teil, 0xFF = keine       */
{
    unsigned i;
    for (i = 0; i < s->ntrk; i++)
        if (s->t[i].sn == s->sn)
            return i;
    return 0xFF;
}
/* Bilddauer der Spur v aus den Zeiten der ersten Bilder, s->t0 */
static void rate(S *s, unsigned v, BUF *b)
{
    struct trk RD_FAR *t = &s->t[v];
    u32 RD_FAR *a = (u32 RD_FAR *)b;
    unsigned n = 0, i, j, m = 0;
    u32 x, d = 0, lim = s->data + 0x400000UL;
    at(s, s->data);
    while (n < 60 && part(s) && s->ppos < lim)
        if (s->sn == t->sn && !s->ooff) {
            x = s->otime;
            for (j = n++; j && NEG(x - a[j - 1]); j--)
                a[j] = a[j - 1];
            a[j] = x;
        }
    if (v == s->vt)
        s->t0 = n ? a[0] : s->lead;
    for (i = 1; i < n; i++)             /* Abstaende ordnen                  */
        a[i - 1] = a[i] - a[i - 1];
    for (i = 1; i + 1 < n; i++) {
        x = a[i];
        for (j = i; j && x < a[j - 1]; j--)
            a[j] = a[j - 1];
        a[j] = x;
    }
    if (n > 1) {                        /* die um den mittleren herum mitteln */
        x = a[n - 1 >> 1];
        for (i = 0; i + 1 < n; i++)
            if (a[i] + 2 >= x && a[i] <= x + 2) {
                d += a[i];
                m++;
            }
        d = x > 10000 ? 0 : muldiv(d, 10000, m);
    }
    x = t->per;
    if (x >= 80000UL && x < 100000000UL && (!d || (x > d ? x - d : d - x) < muldiv(d, 1, 8) + 5000))
        d = x;
    vsnap(d ? d : 400000UL, &t->fnum, &t->fden);
}
static int r_open(S *s, struct rdr_req RD_FAR *r)
{
    BUF *b = r->buf;
    struct trk RD_FAR *t;
    u32 e, n, x;
    unsigned i, k, v;
    s->f.h = r->file;
    s->end = NONE;
    s->end = fsize(s);
    s->vt = 0xFF;
    if (r->size < sizeof(struct rdr_req) || r->bufsize < RD_MINBUF)
        return RDR_NOTMINE;
    if (rdf(s, 0, b, 30) < 30 || !GUID(b, 0x75B22630UL, 0x11CF668EUL))
        return RDR_NOTMINE;
    e = le4(b + 16);
    if (e < 30 || le4(b + 20) || e > s->end)
        return RDR_ERR;
    for (x = 30, i = 0; x + 104 <= e && i < 100 && rdf(s, x, b, 104) == 104; i++) {
        n = le4(b + 16);                /* File Properties                   */
        if (GUID(b, 0x8CABDCA1UL, 0x11CFA947UL)) {
            s->dur = muldiv(le4(b + 68), 0xFFFFFFFFUL, 10000) + muldiv(le4(b + 64), 1, 10000);
            s->lead = le4(b + 80);
            s->psize = le4(b + 92);
            break;
        }
        if (n < 24 || n > e - x)
            break;
        x += n;
    }
    if (!objects(s, 30, e, 0, 0, b) || !objects(s, 30, e, 1, 0, b))
        return RDR_EMPTY;               /* verschluesselt                    */
    if (!s->ntrk)
        return RDR_EMPTY;
    for (i = 0; i < s->ntrk; i++)       /* bestes Bild nach vorn             */
        if (s->t[i].kind == RK_VIDEO &&
            (s->vt == 0xFF || s->t[i].bitrate > s->t[s->vt].bitrate))
            s->vt = (u8)i;
    if (s->vt == 0xFF) {
        x = s->t[0].format;             /* das liest AUDIO.RDR               */
        if (x == ID('w','m','a','1') || x == ID('w','m','a','2') || x == ID('p','c','m',' ') ||
            x == ID('m','s','a','d') || x == ID('i','m','a','w') || x == ID('a','l','a','w') ||
            x == ID('u','l','a','w'))
            return RDR_NOTMINE;
    } else if (s->vt) {
        rdcopy(b, &s->t[s->vt], sizeof(*t));
        rdcopy(&s->t[s->vt], &s->t[0], sizeof(*t));
        rdcopy(&s->t[0], b, sizeof(*t));
        s->vt = 0;
    }
    if (rdf(s, e, b, 50) < 50 || !GUID(b, 0x75B22636UL, 0x11CF668EUL) ||
        s->psize < 32 || s->psize > 0x100000UL)
        return RDR_ERR;
    n = le4(b + 16);
    s->data = e + 50;
    if (!le4(b + 20) && n > 50 && n < s->end - e) {
        x = e + n;                      /* dahinter die Listen               */
        for (i = 0; i < 20 && x < s->end && rdf(s, x, b, 56) == 56; i++) {
            n = le4(b + 16);
            if (n < 24 || le4(b + 20))
                break;
            if (GUID(b, 0x33000890UL, 0x11CFE5B1UL) && n >= 56 && !s->idxn) {
                s->idxt = le4(b + 44) ? 0 : muldiv(le4(b + 40), 1, 10000);
                s->idxn = muldiv(n - 56, 1, 6);
                if (le4(b + 52) < s->idxn)
                    s->idxn = le4(b + 52);
                s->idx = x + 56;
                if (!s->idxt)
                    s->idxn = 0;
            }
            if (n > s->end - x)
                break;
            x += n;
        }
        s->end = NONE;                  /* die Listen gehoeren nicht dazu, FEND
                                           muss sie aber lesen lassen        */
        s->end = fsize(s);
        if (!s->idxn)
            s->end = e + le4((rdf(s, e + 16, b, 4), b));
    }
    v = s->vt == 0xFF ? 0 : s->vt;
    for (i = s->ntrk; i--; )
        if (s->t[i].kind == RK_VIDEO)
            rate(s, i, b);
    if (s->vt == 0xFF)
        s->t0 = s->lead;
    t = &s->t[v];
    if (t->kind == RK_VIDEO)
        for (i = 0; i < s->ntrk; i++)
            gcd(&s->t[i].anum, &s->t[i].aden);
    /* Laenge: die letzten Pakete */
    n = muldiv((s->idxn ? s->idx - 56 : s->end) - s->data, 1, s->psize);
    s->last = s->t0;
    for (x = 16; ; x <<= 2) {
        if (x > n)
            x = n;
        at(s, pkt(s, n - x));
        k = 0;
        while (part(s) && s->ppos < pkt(s, n))
            if (s->sn == t->sn && !s->ooff) {
                k = 1;
                if (!NEG(s->otime - s->last))
                    s->last = s->otime;
            }
        if (k || x >= n || x > 2000)
            break;
    }
    if (s->last == s->t0 && !k && s->dur > s->lead)
        s->last = s->dur;
    at(s, s->data);
    r->ntracks = s->ntrk;
    r->off = r->len = 0;
    r->flags = RF_SEEK;
    r->format = 0;
    return RDR_OK;
}

/* ms -> Bildnummer bzw. Werte */
static u32 stamp(S *s, unsigned t, u32 ms)
{
    if (s->t[t].kind == RK_VIDEO)
        return muldiv(ms, s->t[t].fnum << 1, muldiv(s->t[t].fden, 1000, 1)) + 1 >> 1;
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
    struct trk RD_FAR *t;
    unsigned i;
    if (r->track >= s->ntrk || r->bufsize < sizeof(*q) + 0x2000)
        return RDR_ERR;
    t = &s->t[r->track];
    for (i = 0; i < sizeof(*q); i++)
        r->buf[i] = 0;
    q->size = sizeof(*q);
    q->kind = t->kind;
    q->id = t->sn;
    q->format = t->format;
    q->bitrate = t->bitrate;
    q->flags = t->pack ? RT_PACKET : 0;
    r->off = sizeof(*q);
    r->len = (u16)rdf(s, t->fpos, r->buf + sizeof(*q), (unsigned)t->flen);
    if (s->last - s->t0 && !NEG(s->last - s->t0))
        q->total.lo = stamp(s, r->track, s->last - s->t0);
    if (t->kind == RK_AUDIO) {
        q->tnum = 1;
        q->tden = q->rate = t->rate;
        q->chans = t->chans;
        q->bits = t->bits;
        return RDR_OK;
    }
    q->total.lo++;
    q->tnum = q->fden = t->fden;
    q->tden = q->fnum = t->fnum;
    q->width = t->w;
    q->height = t->h;
    q->anum = t->anum && t->aden ? t->anum : 1;
    q->aden = t->anum && t->aden ? t->aden : 1;
    q->dur = 1;
    q->flags |= RT_VFR | (t->bmih ? RT_BMIH | RT_DTS : 0);
    return RDR_OK;
}

/* Tonblock ganz in s->a holen, dabei entschraenken; 1 = fertig */
static int whole(S *s, struct trk RD_FAR *t)
{
    unsigned o = (unsigned)s->ooff, n = (unsigned)s->dlen, k, i, c, rows;
    if (t->span < 2 || s->osize != muldiv(t->vp, t->span, 1)) {
        if (rdf(s, s->dpos, s->a + o, n) < n)
            return 0;
    } else {
        rows = t->vp / t->vc;
        for (; n; n -= k, o += k, s->dpos += k) {
            i = o / t->vc;
            c = o % t->vc;
            k = t->vc - c;
            if (k > n)
                k = n;
            if (rdf(s, s->dpos, s->a + (i % rows * t->span + i / rows) * t->vc + c, k) < k)
                return 0;
        }
    }
    return s->ooff + s->dlen == s->osize;
}
static void r_next(S *s, struct rdr_req RD_FAR *r)
{
    struct trk RD_FAR *t;
    unsigned n, k;
    u32 lim = s->idxn ? s->idx - 56 : s->end;
    r->len = r->pflags = 0;
    while (!s->left && s->ao >= s->an) {
        s->an = s->ao = 0;
        do {
            if (!part(s) || s->ppos >= lim) {
                s->nl = 0;
                s->gpos = lim;
                s->cp = s->ce = 0;
                r->pflags = CP_LAST;
                return;
            }
            k = track(s);
            if (k == 0xFF || !r->mask || r->mask >> k & 1)
                continue;
            if (s->t[k].kind == RK_VIDEO)       /* Bilder fehlen: weiter mit   */
                s->wait = (u8)(k + 1);          /* einem I-Bild                */
            k = 0xFF;
        } while (k == 0xFF);
        t = &s->t[k];
        if (!s->osize)
            s->osize = s->ooff + s->dlen;
        if (s->wait == k + 1) {
            if (s->ooff || !s->key)
                continue;
            s->wait = 0;
        }
        if (!s->ooff)
            t->got = 0;
        if (t->got != s->ooff || s->dlen > s->osize - s->ooff) {
            t->got = NONE;              /* Teile fehlen                      */
            continue;
        }
        t->got += s->dlen;
        s->cur = (u8)k;
        s->cflags = 0;
        if (t->kind == RK_AUDIO && (t->pack || t->span > 1) && s->osize <= ABUF) {
            if (!whole(s, t))
                continue;
            s->an = (u16)s->osize;
            s->ooff = 0;
            s->cflags = CP_END;
        } else {
            s->left = s->dlen;
            if (t->got == s->osize)
                s->cflags = CP_END;
        }
        if (!s->ooff) {
            r->pflags = CP_START | CP_PTS | (s->key || t->kind != RK_VIDEO ? CP_KEY : 0);
            setpts(s, r, k, s->otime);
        }
    }
    r->track = s->cur;
    n = r->bufsize > 0x7000 ? 0x7000 : r->bufsize;
    if (s->an) {
        if (s->an - s->ao < n)
            n = s->an - s->ao;
        rdcopy(r->buf, s->a + s->ao, n);
        s->ao += n;
        r->len = (u16)n;
        if (s->ao >= s->an)
            r->pflags |= s->cflags;
        return;
    }
    if (s->left < n)
        n = (unsigned)s->left;
    n = rdf(s, s->dpos, r->buf, n);
    s->dpos += n;
    s->left = n ? s->left - n : 0;
    r->len = (u16)n;
    if (!n)
        r->pflags = CP_LAST;
    else if (!s->left)
        r->pflags |= s->cflags;
}

/* letzter Anfang (Bild: I-Bild) bis ms in den Paketen a..b-1; Paket in *f,
   Zeit in *tm */
static int find(S *s, unsigned v, u32 a, u32 b, u32 ms, u32 RD_FAR *f, u32 RD_FAR *tm)
{
    int ok = 0;
    u32 e = pkt(s, b);
    at(s, pkt(s, a));
    while (part(s) && s->ppos < e)
        if (s->sn == s->t[v].sn && !s->ooff && (s->key || s->t[v].kind != RK_VIDEO) &&
            !NEG(ms - s->otime)) {
            *f = s->ppos;
            *tm = s->otime;
            ok = 1;
        }
    return ok;
}
static int r_seek(S *s, struct rdr_req RD_FAR *r)
{
    u32 ms, lo, hi, mid, w, e, pos, tm;
    unsigned v = r->track, k;
    if (v >= s->ntrk)
        return RDR_ERR;
    ms = NEG(r->pts.hi) ? 0 : r->pts.lo;
    if (s->t[v].kind == RK_VIDEO)       /* halbes Bild Spielraum             */
        ms = muldiv(ms + ms + 1, muldiv(s->t[v].fden, 500, 1), s->t[v].fnum);
    else
        ms = muldiv(ms, 1000, s->t[v].rate);
    if (ms > 0x7FFFFFFFUL)
        ms = 0x7FFFFFFFUL;
    ms += s->t0;
    lo = 0;
    hi = muldiv((s->idxn ? s->idx - 56 : s->end) - s->data + s->psize - 1, 1, s->psize);
    while (hi - lo > 1) {
        mid = lo + ((hi - lo) >> 1);
        at(s, pkt(s, mid));
        e = pkt(s, hi);
        k = 0;
        while (part(s) && s->ppos < e)
            if (s->sn == s->t[v].sn && !s->ooff) {
                k = 1;
                break;
            }
        if (k && !NEG(ms - s->otime))
            lo = muldiv(s->ppos - s->data, 1, s->psize);
        else
            hi = mid;
    }
    pos = s->data;
    tm = s->t0;
    e = lo + 1;
    if (s->idxn) {                      /* die Liste nennt das I-Bild        */
        w = muldiv(ms - s->lead, 1, s->idxt);
        if (w >= s->idxn)
            w = s->idxn - 1;
        if (!NEG(ms - s->lead) && rdf(s, s->idx + muldiv(w, 6, 1), s->b, 6) == 6) {
            w = le4(s->b);
            if (w < e && find(s, v, w, e, ms, &pos, &tm))
                e = 0;
        }
    }
    for (w = 32; e; w <<= 1) {
        lo = e > w ? e - w : 0;
        if (find(s, v, lo, e, ms, &pos, &tm))
            break;
        e = lo;
    }
    at(s, pos);
    if (s->t[v].kind == RK_VIDEO)
        s->wait = (u8)(v + 1);
    setpts(s, r, v, tm);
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
        scpy(q->name, "AT-DOS Windows Media");
        scpy(q->exts, "WMV ASF WM WMA");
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
        at(s, s->data);
        r->pos = 0;
        return RDR_OK;
    }
    return RDR_ERR;
}
