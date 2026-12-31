/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * oldvid.c - Bilddekoder OLDVID.COD fuer die Verfahren aus Video fuer Windows
 * (codec/codec.h 1.4, docs/MEDIEN.md): Cinepak, Microsoft Video 1 (8 und 16
 * Bit), RLE (4 und 8 Bit) und unverdichtete Bilder. Eigener Code, die Verfahren
 * wie in gui/vdec.c (dort 16 Bit, fuer MCI und Win16-Programme).
 *
 * Eingabe sind ganze Pakete aus AVI.RDR (CP_START bis CP_END), die Angaben
 * bei CX_VOPEN der BITMAPINFOHEADER samt Farbtabelle. Keine beschreibbaren
 * Variablen, alles in struct st.
 */
#include "../codec.h"
#include "../codlib.h"
#define VO_RGB
#include "../vidout.h"

#define MAXW    720
#define MAXH    576
#define ESLEN   0x90000                 /* verdichtetes Bild hoechstens      */
#define POOL    0x1A0000                /* unverdichtet: 720 x 576 x 32 Bit  */
#define NSTRIP  32

enum { K_RAW, K_RLE, K_CRAM, K_CVID };
typedef unsigned char u8;
typedef unsigned short u16;

struct entry { u8 y[4], u, v; };        /* u, v mit 128 als Mitte            */
struct st {
    unsigned kind, bpp;                 /* bpp: der Quelle                   */
    unsigned w, h, down;                /* down: unverdichtet, oben zuerst   */
    unsigned cw, ch;                    /* auf 4 aufgerundet                 */
    unsigned pitch, depth;              /* der Ablage                        */
    unsigned eslen;
    unsigned len, over, full, last;     /* gesammelt; ein Paket ist fertig   */
    unsigned side;                      /* das Paket ist eine Farbtabelle    */
    unsigned n, next, wait;             /* wait: bis zum vollstaendigen Bild */
    unsigned have, outn, outt, serial, errors;
    unsigned pal[256], pal0[256];       /* 0rgb; die am Anfang               */
    u8  *pic;
    struct entry book[NSTRIP][2][256];  /* [0] v4, [1] v1                    */
    struct vidout vo;
    u8  tab[1028];                      /* Paket mit einer Farbtabelle       */
    u8  pool[POOL + CODEC_PAD];
};

static unsigned le16(const u8 *p) { return p[0] | (unsigned)p[1] << 8; }
static unsigned le32(const u8 *p) { return le16(p) | le16(p + 2) << 16; }
static unsigned be16(const u8 *p) { return (unsigned)p[0] << 8 | p[1]; }
static unsigned be24(const u8 *p) { return (unsigned)p[0] << 16 | be16(p + 1); }
static unsigned be32(const u8 *p) { return be16(p) << 16 | be16(p + 2); }

static unsigned open_(struct st *s, const struct codec_vreq *q)
{
    const u8 *p = q->in;
    unsigned i, n, h, size;
    if (q->inlen < 40)
        return CR_BAD;
    s->w = le32(p + 4);
    h = le32(p + 8);
    s->down = h >> 31;
    s->h = s->down ? 0 - h : h;
    s->bpp = le16(p + 14);
    if (!s->w || s->w > MAXW || !s->h || s->h > MAXH)
        return CR_BAD;
    s->cw = (s->w + 3) & ~3U;
    s->ch = (s->h + 3) & ~3U;
    switch (q->format) {
    case CODEC_ID('d','i','b',' '):
        s->kind = K_RAW;
        if (s->bpp != 8 && s->bpp != 16 && s->bpp != 24 && s->bpp != 32)
            return CR_BAD;
        s->depth = s->bpp;
        s->pitch = (s->w * (s->bpp >> 3) + 3) & ~3U;
        break;
    case CODEC_ID('m','r','l','e'):
        s->kind = K_RLE;
        if (s->bpp != 8 && s->bpp != 4)
            return CR_BAD;
        s->depth = 8;
        s->pitch = s->cw;
        break;
    case CODEC_ID('c','r','a','m'):
        s->kind = K_CRAM;
        if (s->bpp != 8 && s->bpp != 16)
            return CR_BAD;
        s->depth = s->bpp;
        s->pitch = s->cw * (s->bpp >> 3);
        break;
    case CODEC_ID('c','v','i','d'):
        s->kind = K_CVID;
        s->depth = 8;
        s->pitch = s->cw;
        break;
    default:
        return CR_BAD;
    }
    size = s->pitch * s->ch;
    if (s->kind == K_CVID && s->bpp != 8)
        size += size >> 1;
    if (s->kind == K_RAW) {
        s->pic = s->pool;               /* gelesen wird gleich ins Bild      */
        s->eslen = size;
    } else {
        s->pic = s->pool + ESLEN + CODEC_PAD;
        s->eslen = ESLEN;
    }
    memset(s->pic, 0, size);
    if (s->kind == K_CVID && s->bpp != 8)
        memset(s->pic + s->pitch * s->ch, 128, s->pitch * s->ch >> 1);
    n = le32(p + 32);
    if (!n || n > 256)
        n = 256;
    for (i = 0; i < n && 44 + i * 4 <= q->inlen; i++)
        s->pal[i] = le32(p + 40 + i * 4) & 0xFFFFFF;
    if (!i && s->bpp == 8)              /* ohne Farbtabelle: Graustufen      */
        for (; i < 256; i++)
            s->pal[i] = i * 0x10101;
    memcpy(s->pal0, s->pal, sizeof(s->pal));
    return CR_OK;
}

static void flush(struct st *s)
{
    s->len = s->over = s->full = s->last = s->side = s->wait = 0;
    memcpy(s->pal, s->pal0, sizeof(s->pal));    /* eine spaetere nennt der Leser */
}

static void feed(struct st *s, struct codec_vreq *q)
{
    unsigned n = q->inlen;
    u8 *d = s->pool;
    if (q->opt & CP_LAST)
        s->last = 1;
    if (!n)
        return;
    if (s->full)
        return;                         /* erst dekodieren                   */
    q->used = n;
    if (q->opt & CP_START) {
        s->len = s->over = 0;
        s->side = q->opt & CP_SIDE;
    }
    if (q->opt & CP_PTS && !s->side)
        s->n = q->pts.lo;
    if (s->side) {                      /* ohne das Bild zu treffen          */
        d = s->tab;
        if (n > sizeof(s->tab) - s->len)
            n = sizeof(s->tab) - s->len;
    } else if (n > s->eslen - s->len) {
        n = s->eslen - s->len;
        if (s->kind != K_RAW)
            s->over = 1;
    }
    memcpy(d + s->len, q->in, n);
    s->len += n;
    if (q->opt & CP_END)
        s->full = 1;
}

/* Farbtabelle aendert sich ("00pc"): erste, Anzahl (0 = 256), Schalter, dann r g b x */
static void palette(struct st *s)
{
    const u8 *p = s->tab;
    unsigned i, a, n;
    if (s->len < 4)
        return;
    a = p[0];
    n = p[1] ? p[1] : 256;
    p += 4;
    for (i = 0; i < n && a + i < 256 && 8 + i * 4 <= s->len; i++, p += 4)
        s->pal[a + i] = (unsigned)p[0] << 16 | (unsigned)p[1] << 8 | p[2];
}

/* Laeufe, Zeilenende, Ende, Sprung, unverdichtete Folgen; Zeilen von unten */
static void d_rle(struct st *s, const u8 *p, const u8 *e)
{
    unsigned x = 0, y = 0, k, c, v, lo = s->bpp == 4;
    u8 *r = s->pic + (s->h - 1) * s->pitch;
    while (p + 2 <= e) {
        c = *p++;
        v = *p++;
        if (c) {
            for (k = 0; k < c; k++, x++)
                if (x < s->w)
                    r[x] = (u8)(!lo ? v : k & 1 ? v & 15 : v >> 4);
        } else if (v == 0) {
            x = 0;
            if (++y >= s->h)
                return;
            r -= s->pitch;
        } else if (v == 1)
            return;
        else if (v == 2) {
            if (p + 2 > e)
                return;
            x += *p++;
            c = *p++;
            y += c;
            if (y >= s->h)
                return;
            r -= c * s->pitch;
        } else {
            c = lo ? (v + 1) >> 1 : v;
            if (p + c > e)
                return;
            for (k = 0; k < v; k++, x++)
                if (x < s->w)
                    r[x] = (u8)(!lo ? p[k] : k & 1 ? p[k >> 1] & 15 : p[k >> 1] >> 4);
            p += c + (c & 1);
        }
    }
}

/* Video 1: Bloecke 4x4 von unten links, Zeile fuer Zeile nach oben. Maske ab Bit 0,
   Blockzeilen von unten; gesetztes Bit = erste Farbe. 84h..87h im zweiten Byte:
   Bloecke uebernehmen */
#define CRAM(T, COL)                                                        \
    for (y = 0; y < 4; y++, r -= s->pitch)                                  \
        for (x = 0; x < 4; x++, fl >>= 1)                                   \
            ((T *)r)[x] = (T)(COL);
static void d_cram(struct st *s, const u8 *p, const u8 *e)
{
    unsigned bw = s->w >> 2, bh = s->h >> 2, bx, by, skip = 0, x, y, k, fl, c[8];
    unsigned px = s->bpp >> 3, a, b, q;
    u8 *r;
    for (by = 0; by < bh; by++)
        for (bx = 0; bx < bw; bx++) {
            if (skip) {
                skip--;
                continue;
            }
            if (p + 2 > e)
                return;
            a = p[0];
            b = p[1];
            p += 2;
            if ((b & 0xFC) == 0x84) {
                skip = ((b - 0x84) << 8) + a;
                skip -= skip != 0;
                continue;
            }
            r = s->pic + (s->h - 1 - by * 4) * s->pitch + bx * 4 * px;
            fl = b << 8 | a;
            if (px == 1) {
                if (b < 0x80 || b >= 0x90) {
                    k = b < 0x80 ? 2 : 8;
                    if (p + k > e)
                        return;
                    for (x = 0; x < k; x++)
                        c[x] = *p++;
                } else {
                    c[0] = a;
                    fl = 0xFFFF;
                    k = 2;
                }
            } else if (b < 0x80) {
                if (p + 4 > e)
                    return;
                k = p[1] & 0x80 ? 8 : 2;
                if (p + k * 2 > e)
                    return;
                for (x = 0; x < k; x++, p += 2)
                    c[x] = le16(p) & 0x7FFF;
            } else {
                c[0] = fl & 0x7FFF;
                fl = 0xFFFF;
                k = 2;
            }
            if (k == 8) {               /* je Viertel zwei Farben            */
                if (px == 1)
                    CRAM(u8, (q = (y & 2) * 2 + (x & 2), fl & 1 ? c[q] : c[q + 1]))
                else
                    CRAM(u16, (q = (y & 2) * 2 + (x & 2), fl & 1 ? c[q] : c[q + 1]))
            } else if (px == 1)
                CRAM(u8, fl & 1 ? c[0] : c[1])
            else
                CRAM(u16, fl & 1 ? c[0] : c[1])
        }
}

/* Cinepak: Kopf 10 Byte (Flags, Laenge 24 Bit, Breite, Hoehe, Streifen), Streifen
   mit 12 Byte Kopf (Art, Laenge, y1, x1, y2, x2; y1 = 0: y2 zaehlt ab dem vorigen).
   Darin Stuecke (Art, Laenge): 20h-27h Codebuecher (Bit 1: v1, Bit 2: nur vier Y,
   Bit 0: nur Eintraege mit gesetztem Bit), 30h-32h Bloecke 4x4 (30h: Maske v1/v4,
   31h: davor "neu", 32h: nur v1). v1 = ein Eintrag, jeder Punkt 2x2 gross; v4 = vier
   Eintraege. Buecher bleiben je Streifen erhalten; Flags Bit 0 = 0: Streifen i
   beginnt mit denen von i - 1. Farben: vidout.h, matrix 3 */
static void books(struct entry *b, unsigned id, const u8 *p, const u8 *e)
{
    unsigned i, n = id & 4 ? 4 : 6, fl = 0, m = 0;
    for (i = 0; i < 256; i++, b++) {
        if (id & 1) {
            if (!(m >>= 1)) {
                if (p + 4 > e)
                    return;
                fl = be32(p);
                p += 4;
                m = 0x80000000UL;
            }
            if (!(fl & m))
                continue;
        }
        if (p + n > e)
            return;
        *(unsigned *)b->y = *(const unsigned *)p;
        b->u = n == 6 ? p[4] ^ 0x80 : 0x80;
        b->v = n == 6 ? p[5] ^ 0x80 : 0x80;
        p += n;
    }
}
static void blocks(struct st *s, struct entry (*bk)[256], unsigned id, const u8 *p, const u8 *e,
                   unsigned x1, unsigned y1, unsigned x2, unsigned y2)
{
    unsigned x, y, k, fl = 0, m = 0, w = s->pitch, cp = w >> 1, col = s->bpp != 8;
    u8 *d, *u = 0, *v = 0, *f;
    const struct entry *b;
    for (y = y1; y < y2; y += 4) {
        d = s->pic + y * w + x1;
        if (col) {
            u = s->pic + s->ch * w + (y >> 1) * cp + (x1 >> 1);
            v = u + (s->ch >> 1) * cp;
        }
        for (x = x1; x < x2; x += 4, d += 4, u += 2, v += 2) {
            if (id & 1) {
                if (!(m >>= 1)) {
                    if (p + 4 > e)
                        return;
                    fl = be32(p);
                    p += 4;
                    m = 0x80000000UL;
                }
                if (!(fl & m))
                    continue;           /* bleibt                            */
            }
            if (!(id & 2) && !(m >>= 1)) {
                if (p + 4 > e)
                    return;
                fl = be32(p);
                p += 4;
                m = 0x80000000UL;
            }
            if (id & 2 || !(fl & m)) {
                if (p >= e)
                    return;
                b = &bk[1][*p++];
                k = (b->y[0] | (unsigned)b->y[1] << 16) * 0x101;
                *(unsigned *)d = *(unsigned *)(d + w) = k;
                k = (b->y[2] | (unsigned)b->y[3] << 16) * 0x101;
                *(unsigned *)(d + 2 * w) = *(unsigned *)(d + 3 * w) = k;
                if (col) {
                    u[0] = u[1] = u[cp] = u[cp + 1] = b->u;
                    v[0] = v[1] = v[cp] = v[cp + 1] = b->v;
                }
            } else {
                if (p + 4 > e)
                    return;
                for (k = 0; k < 4; k++) {
                    b = &bk[0][*p++];
                    f = d + (k & 2) * w + (k & 1) * 2;
                    *(u16 *)f = *(const u16 *)b->y;
                    *(u16 *)(f + w) = *(const u16 *)(b->y + 2);
                    if (col) {
                        u[(k >> 1) * cp + (k & 1)] = b->u;
                        v[(k >> 1) * cp + (k & 1)] = b->v;
                    }
                }
            }
        }
    }
}
static void d_cvid(struct st *s, const u8 *p, const u8 *e)
{
    unsigned fl = p[0], ns = be16(p + 8), i, y0 = 0, x1, y1, x2, y2, n, id;
    const u8 *se, *c, *ce;
    if (ns > NSTRIP)
        ns = NSTRIP;
    p += 10;
    for (i = 0; i < ns && p + 12 <= e; i++, p = se) {
        n = be24(p + 1);
        se = n < 12 || n > (unsigned)(e - p) ? e : p + n;
        y1 = be16(p + 4);
        x1 = be16(p + 6);
        y2 = be16(p + 8);
        x2 = be16(p + 10);
        if (!y1) {
            y1 = y0;
            y2 += y0;
        }
        y0 = y2;
        if (x2 > s->cw) x2 = s->cw;
        if (y2 > s->ch) y2 = s->ch;
        x1 &= ~3U;                      /* sonst reicht ein Block hinaus     */
        y1 &= ~3U;
        if (i && !(fl & 1))
            memcpy(s->book[i], s->book[i - 1], sizeof(s->book[0]));
        for (c = p + 12; c + 4 <= se; c = ce) {
            id = c[0];
            n = be24(c + 1);
            ce = n < 4 || n > (unsigned)(se - c) ? se : c + n;
            if (id >= 0x20 && id <= 0x27)
                books(s->book[i][id >> 1 & 1], id, c + 4, ce);
            else if (id >= 0x30 && id <= 0x32) {
                blocks(s, s->book[i], id, c + 4, ce, x1, y1, x2, y2);
                break;
            }
        }
    }
}

static unsigned decode(struct st *s, struct codec_vreq *q)
{
    unsigned key, n;
    const u8 *p = s->pool, *e;
    if (!s->full)
        return s->last ? CR_END : CR_MORE;
    s->full = 0;
    if (s->side) {
        palette(s);
        s->side = 0;
        return CR_OK;
    }
    n = s->n;
    e = p + s->len;
    if (s->over || (s->kind == K_CVID ? s->len < 22 : s->kind == K_RAW && s->len < s->pitch * s->h)) {
        s->errors++;
        if (s->kind != K_RAW)
            return CR_OK;
    }
    key = s->kind == K_RAW || (s->kind == K_CVID && p[10] == 0x10);
    if (s->kind == K_CVID) {            /* nur hier ist der Neubeginn sicher */
        if (q->opt & CV_SKIPREF)
            s->wait = 1;
        if (key)
            s->wait = 0;
        if (s->wait)
            return CR_OK;
    }
    if (s->kind == K_RLE)
        d_rle(s, p, e);
    else if (s->kind == K_CRAM)
        d_cram(s, p, e);
    else if (s->kind == K_CVID)
        d_cvid(s, p, e);
    if (q->opt & CV_CATCH && (int)(n - q->pts.lo) < 0)
        return CR_OK;
    s->outn = n;
    s->outt = key ? CVT_I : CVT_P;
    s->have = 1;
    s->serial++;
    q->made = 1;
    return CR_OK;
}

static void result(struct st *s, struct codec_vreq *q)
{
    q->errors = s->errors;
    q->width = s->w;
    q->height = s->h;
    q->anum = q->aden = 1;
    q->serial = s->serial;
    q->tcode = q->tcflags = 0;
    q->plane[0] = q->plane[1] = q->plane[2] = q->plane[3] = 0;
    q->pitch[1] = q->pitch[2] = q->pitch[3] = 0;
    if (!s->have)
        return;
    q->type = s->outt;
    q->pts.lo = s->outn;
    q->pts.hi = 0;
    q->plane[0] = s->pic;
    q->pitch[0] = s->pitch;
    q->depth = s->depth;
    q->range = 1;
    q->matrix = 0;
    q->layout = CVL_RGB;
    if (s->kind == K_CVID && s->bpp != 8) {
        q->plane[1] = s->pic + s->ch * s->pitch;
        q->plane[2] = q->plane[1] + (s->ch >> 1) * (s->pitch >> 1);
        q->pitch[1] = q->pitch[2] = s->pitch >> 1;
        q->layout = CVL_420;
        q->matrix = 3;
    } else if (s->kind == K_RAW && !s->down) {  /* unten beginnend: rueckwaerts */
        q->plane[0] = s->pic + (s->h - 1) * s->pitch;
        q->pitch[0] = 0 - s->pitch;
    }
}

unsigned codec_main(struct codec_vreq *q)
{
    struct st *s = (struct st *)q->work;
    struct cod_t64 want = q->pts;
    unsigned rc = CR_OK;
    if (q->size < sizeof(struct codec_vreq))
        return CR_BAD;
    q->made = q->used = 0;
    switch (q->fn) {
    case CX_VOPEN:
        memset(s, 0, sizeof(*s) - sizeof(s->pool));
        rc = open_(s, q);
        if (rc != CR_OK)
            return rc;
        break;
    case CX_VFEED:
        feed(s, q);
        return CR_OK;
    case CX_VDECODE:
        if (q->opt & CV_CATCH && q->pts.hi & 0x80000000UL)
            q->pts.lo = 0;
        rc = decode(s, q);
        break;
    case CX_VFLUSH:
        flush(s);
        break;
    case CX_VDRAW:
        result(s, q);
        if (!s->have)
            return CR_BAD;
        return q->layout == CVL_RGB ? vo_rgb(&s->vo, q, s->pal) : vo_draw(&s->vo, q);
    default:
        return CR_BAD;
    }
    result(s, q);
    if (!q->made)
        q->pts = want;
    return rc;
}
