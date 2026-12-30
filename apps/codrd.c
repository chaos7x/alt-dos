/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/* codrd.c - Dateileser fuer Dekoderbloecke, siehe codrd.h */
#include "codrd.h"
#ifdef __linux__
typedef unsigned int u32;
#else
typedef unsigned long u32;
#endif
typedef unsigned char u8;
#define ID(a, b, c, d) ((u32)(u8)(a) << 24 | (u32)(u8)(b) << 16 | (u32)(u8)(c) << 8 | (u8)(d))
#define LID(a, b, c, d) ID(d, c, b, a)

struct cod_file crd;
static u8 t[64];

/* Tabellen in der Datei nacheinander lesen, je 64 Byte auf einmal */
struct tab { u32 pos, at; u8 b[64]; };  /* at = Stelle von b[0], 0 = leer   */
static struct tab tz, tc, to;           /* Groessen, Stuecke, Orte           */

static u32 be(const u8 *p)
{
    return ID(p[0], p[1], p[2], p[3]);
}
static u32 g4(struct tab *a, u32 i)     /* i-tes 32-Bit-Wort der Tabelle     */
{
    u32 p = a->pos + (i << 2);
    if (!a->at || p < a->at || p - a->at > 60) {
        a->at = p;
        if (crd_read(p, a->b, 64) < 4)
            return 0;
    }
    return be(a->b + (unsigned)(p - a->at));
}

/* ---- M4A ------------------------------------------------------------- */
static u32 zn, zfix, zi;                /* Pakete, feste Groesse, naechstes  */
static u32 cn, ci, cleft, ck, on, opos; /* stsc: Zeilen, Zeile; Pakete im
                                           Stueck, Stueck, Zahl, Dateistelle */
static u8 co64;

/* Atom name in von..bis suchen -> Anfang des Inhalts, *e = Ende */
static u32 atom(u32 p, u32 end, u32 name, u32 *e)
{
    u32 n;
    while (p + 8 <= end && crd_read(p, t, 16) >= 8) {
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
static u32 dlen(u32 *p)                 /* Laenge in esds, 7 Bit je Byte     */
{
    u32 n = 0;
    u8 c, i;
    for (i = 0; i < 4; i++) {
        if (!crd_read((*p)++, &c, 1))
            return 0;
        n = n << 7 | (c & 0x7F);
        if (!(c & 0x80))
            break;
    }
    return n;
}
static int m4a(unsigned char CR_FAR *buf, unsigned size)
{
    u32 e, me, p, q, te, s, se, a, n;
    u8 c, k;
    p = atom(0, 0xFFFFFFF0UL, ID('m','o','o','v'), &me);
    for (; p; p = te) {
        p = atom(p, me, ID('t','r','a','k'), &te);
        if (!p)
            return -1;
        s = atom(p, te, ID('m','d','i','a'), &se);
        if (!s)
            continue;
        q = atom(s, se, ID('h','d','l','r'), &e);
        if (!q || crd_read(q, t, 12) < 12 || be(t + 8) != ID('s','o','u','n'))
            continue;
        s = atom(s, se, ID('m','i','n','f'), &se);
        if (s)
            s = atom(s, se, ID('s','t','b','l'), &se);
        if (!s)
            continue;
        q = atom(s, se, ID('s','t','s','d'), &e);
        if (!q || crd_read(q + 8, t, 36) < 36)
            continue;
        a = be(t + 4);
        crd.chans = (unsigned)t[24] << 8 | t[25];
        crd.rate = be(t + 32) >> 16;
        n = t[16] << 8 | t[17];         /* QuickTime: Fassung 1 ist laenger  */
        q += 8;
        e = q + be(t);
        q += n == 1 ? 52 : 36;
        if (a == ID('m','p','4','a')) {
            crd.format = LID('a','a','c',' ');
            q = atom(q, e, ID('e','s','d','s'), &e);
            if (!q)
                continue;
            q += 4;                     /* Fassung, Merker                   */
            while (q < e && crd_read(q++, &c, 1)) {
                n = dlen(&q);
                if (c == 3) {           /* ES_Descriptor                     */
                    if (!crd_read(q + 2, &k, 1))
                        break;
                    q += 3 + (k & 0x80 ? 2 : 0) + (k & 0x20 ? 2 : 0);
                    if (k & 0x40) {
                        crd_read(q, &k, 1);
                        q += 1 + (u32)k;
                    }
                } else if (c == 4) {    /* DecoderConfig: 40h = MPEG-4 AAC,
                                           66h-68h = MPEG-2 AAC              */
                    if (!crd_read(q, &k, 1) || (k != 0x40 && (k < 0x66 || k > 0x68)))
                        break;
                    q += 13;
                } else if (c == 5) {
                    if (n && n <= size && n < 0x1000)
                        crd.len = crd_read(q, buf, (unsigned)n);
                    break;
                } else
                    q += n;
            }
            if (!crd.len)
                continue;
        } else if (a == ID('a','l','a','c')) {
            crd.format = LID('a','l','a','c');
            q = atom(q, e, ID('a','l','a','c'), &e);
            if (!q || e - q < 28)
                continue;
            crd.len = crd_read(q - 8, buf, 36);         /* samt Atomkopf     */
        } else
            continue;
        q = atom(s, se, ID('s','t','s','z'), &e);
        if (!q || crd_read(q, t, 12) < 12)
            continue;
        zfix = be(t + 4);
        zn = be(t + 8);
        tz.pos = q + 12;
        q = atom(s, se, ID('s','t','s','c'), &e);
        if (!q || crd_read(q, t, 8) < 8)
            continue;
        cn = be(t + 4);
        tc.pos = q + 8;
        co64 = 0;
        q = atom(s, se, ID('s','t','c','o'), &e);
        if (!q) {
            co64 = 1;
            q = atom(s, se, ID('c','o','6','4'), &e);
        }
        if (!q || crd_read(q, t, 8) < 8 || !cn)
            continue;
        on = be(t + 4);
        to.pos = q + 8;
        zi = ci = cleft = ck = 0;
        tz.at = tc.at = to.at = 0;
        crd.packets = 1;
        return 1;
    }
    return -1;
}
static unsigned m4a_next(unsigned char CR_FAR *buf, unsigned size)
{
    u32 n;
    for (;;) {
        if (zi >= zn)
            return 0;
        if (!cleft) {                   /* naechstes Stueck                  */
            if (ck >= on)
                return 0;
            while (ci + 1 < cn && g4(&tc, (ci + 1) * 3) <= ck + 1)
                ci++;
            cleft = g4(&tc, ci * 3 + 1);
            opos = co64 ? g4(&to, ck * 2 + 1) : g4(&to, ck);
            ck++;
            if (!cleft)
                return 0;
        }
        n = zfix ? zfix : g4(&tz, zi);
        zi++;
        cleft--;
        opos += n;
        if (n && n <= size)             /* leer oder zu gross: auslassen     */
            return crd_read(opos - n, buf, (unsigned)n) == n ? (unsigned)n : 0;
    }
}

/* ---- Ogg ------------------------------------------------------------- */
static u32 gpos, gser;                  /* Stelle in der Datei, Strom        */
static u8 gs[255], gn, gi;              /* Laengen der Seite, Zahl, naechste */
static u8 gcont;                        /* Seite setzt ein Paket fort        */

static int page(void)                   /* naechste Seite unseres Stroms     */
{
    u32 l;
    unsigned i, k;
    for (;;) {
        k = crd_read(gpos, t, 27);
        if (k < 27)
            return 0;
        if (be(t) != ID('O','g','g','S')) {
            for (i = 1; i < 24 && be(t + i) != ID('O','g','g','S'); i++)
                ;
            gpos += i;                  /* verlorene Stelle: weitersuchen    */
            continue;
        }
        gn = t[26];
        if (crd_read(gpos + 27, gs, gn) < gn)
            return 0;
        gpos += 27 + (unsigned)gn;
        gcont = t[5] & 1;
        gi = 0;
        l = be(t + 14);
        if (!gser)
            gser = l;
        if (l == gser)
            return 1;
        for (i = 0; i < gn; i++)
            gpos += gs[i];
    }
}
/* ein Paket; zu lange werden gekuerzt (nur Kommentare) */
static unsigned ogg_next(unsigned char CR_FAR *buf, unsigned size)
{
    unsigned have = 0, n;
    u8 c = 255, on_ = 0;
    while (c == 255) {
        if (gi >= gn) {
            if (!page())
                return have;
            if (!on_ && gcont)          /* Rest eines Pakets, dessen Anfang fehlt */
                while (gi < gn) {
                    c = gs[gi++];
                    gpos += c;
                    if (c < 255)
                        break;
                }
            c = 255;
            continue;
        }
        on_ = 1;
        n = c = gs[gi++];
        if (n > size - have)
            n = size - have;
        if (n && crd_read(gpos, buf + have, n) < n)
            return 0;
        have += n;
        gpos += c;
    }
    return have ? have : ogg_next(buf, size);
}
static int ogg(unsigned char CR_FAR *buf, unsigned size)
{
    unsigned a, b, i;
    gser = 0;
    gn = gi = 0;
    /* drei Koepfe; der mittlere (Kommentar) wird als leer weitergereicht */
    a = ogg_next(buf + 8, 64);
    if (a != 30 || buf[8] != 1 || buf[9] != 'v')
        return -1;
    crd.chans = buf[8 + 11];
    crd.rate = buf[8 + 12] | (u32)buf[8 + 13] << 8 | (u32)buf[8 + 14] << 16;
    ogg_next(buf + 8 + a, 16);
    b = ogg_next(buf + 8 + a, size - 8 - a);
    if (b < 8 || buf[8 + a] != 5)
        return -1;
    i = 5;
    buf[i] = 2;                         /* zwei Laengen, dann die Koepfe     */
    buf[i + 1] = (u8)a;
    buf[i + 2] = 0;
    crd.off = i;
    crd.len = 3 + a + b;
    crd.format = LID('v','o','r','b');
    crd.packets = 1;
    return 1;
}

/* ---- FLAC, ADTS -------------------------------------------------------- */
static int flac(u32 p, unsigned char CR_FAR *buf)
{
    p += 4;
    do {
        if (crd_read(p, t, 4) < 4)
            return -1;
        p += 4;
        if (!(t[0] & 0x7F) && !crd.len) {               /* STREAMINFO        */
            crd.len = crd_read(p, buf, 34);
            crd.rate = (u32)buf[10] << 12 | (u32)buf[11] << 4 | buf[12] >> 4;
            crd.chans = (buf[12] >> 1 & 7) + 1;
        }
        p += (u32)t[1] << 16 | (u32)t[2] << 8 | t[3];
    } while (!(t[0] & 0x80));
    crd.format = LID('f','l','a','c');
    crd.start = p;
    return crd.len == 34 ? 1 : -1;
}
static unsigned adts_next(unsigned char CR_FAR *buf, unsigned size)
{
    unsigned n;
    for (;; gpos++) {                   /* nach einem Fehler: weitersuchen   */
        if (crd_read(gpos, t, 7) < 7)
            return 0;
        n = (unsigned)(t[3] & 3) << 11 | (unsigned)t[4] << 3 | t[5] >> 5;
        if (t[0] == 0xFF && (t[1] & 0xF6) == 0xF0 && n > 7 && n <= size)
            break;
    }
    gpos += n;
    return crd_read(gpos - n, buf, n) == n ? n : 0;
}

static u8 kind;
int crd_open(unsigned long pos, unsigned char CR_FAR *buf, unsigned size)
{
    crd.format = crd.rate = crd.bytes = crd.start = 0;
    crd.chans = crd.off = crd.len = 0;
    crd.packets = kind = 0;
    if (crd_read(pos, t, 8) < 8)
        return 0;
    if (be(t) == ID('f','L','a','C'))
        return flac(pos, buf);
    if (be(t + 4) == ID('f','t','y','p')) {
        kind = 1;
        return m4a(buf, size);
    }
    gpos = pos;
    if (be(t) == ID('O','g','g','S')) {
        kind = 2;
        return ogg(buf, size);
    }
    if (t[0] == 0xFF && (t[1] & 0xF6) == 0xF0) {
        kind = 3;
        crd.format = LID('a','a','c',' ');
        crd.packets = 1;
        return 1;
    }
    return 0;
}
unsigned crd_next(unsigned char CR_FAR *buf, unsigned size)
{
    return kind == 1 ? m4a_next(buf, size) : kind == 2 ? ogg_next(buf, size) :
           kind == 3 ? adts_next(buf, size) : 0;
}
