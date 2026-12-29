/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - gfx2d.h fuer S3 ViRGE und Trio3D/2X auf dem Kern chip/s3v.h,
 * gebraucht von S3VIRGE.SYS und S3V.GDR.
 *
 * Eingeblendet sind nicht die ganzen 64 KB des Registerfensters, sondern
 * 12 KB ab 8000h (Seiten sind knapp) und 4 KB ab 0 fuer die Bilddaten. Der
 * Kern rechnet ab dem Anfang des Fensters, sein Zeiger beginnt deshalb bei
 * S3V_REGOFF - 16-Bit-Offsets laufen um.
 */
#ifndef S3V2D_H
#define S3V2D_H
#include "chip/s3v.h"
#define S3V_REGOFF  0x8000U
#define S3V_WIN     0x3000U             /* eingeblendet ab 8000h          */

struct s3v_card {
    struct s3v v;
    uint16_t w, h;
    HWREGS im;                          /* Bilddaten                      */
    uint8_t inv;                        /* s2_put: Bits umkehren          */
    uint32_t nc;                        /* s2_nosrc                       */
    uint8_t line;                       /* Linie seit dem letzten Warten  */
    uint8_t rb[264];                    /* Zeile mit verdoppelten Bits    */
};
#define G2_CHIP struct s3v_card
#include "gfx2d.h"
#define S2_RUN      2040                /* Punkte je Auftrag und Zeile (x
                                           hat 11 Bit, bis 7 fuer den Rest
                                           der Basis)                     */

static int g2_busy(struct g2d *d)
{
    if (s3v_busy(&d->k.v))
        return 1;
    if (d->k.line) {
        d->k.line = 0;
        s3v_unline(&d->k.v);
        return 1;
    }
    return 0;
}
/* Auftrag gestartet. GX2 und Trio3D/2X nehmen den naechsten nur, wenn ihre
   Schlange leer ist (X.Org s3virge, MIT: WAITCMD) */
static void s2_go(struct g2d *d)
{
    if (d->k.v.kind == S3V_GX2)
        d->slots = 0;
}
static uint16_t g2_free(struct g2d *d)
{
    return s3v_room(&d->k.v);
}
static void g2_flush(struct g2d *d)
{
    uint16_t i;
    for (i = 0; i < 16384 && s3v_busy(&d->k.v); i++)
        hm_wr32(d->k.im, 0, 0UL);
}
static void g2_begin(struct g2d *d)
{
    g2_room(d, 5);
    s3v_state(&d->k.v);
}
static uint32_t s2_at(struct g2d *d, uint16_t x, uint16_t y)
{
    return hw_mul16(y, d->k.v.pitch) +
           ((uint32_t)x << (d->k.v.deep == 1 ? 2 : d->k.v.deep ? 0 : 1));
}
/* w Bildpunkte einer Zeile ueber die Basisadressen, in Stuecken */
static void s2_line(struct g2d *d, uint32_t s, uint32_t t, uint16_t w, uint8_t back)
{
    uint16_t o, m, e, n = w << (d->k.v.deep & 1);
    uint8_t sh = d->k.v.deep != 2;
    for (o = 0; o < n; o += m) {
        m = n - o > S2_RUN ? S2_RUN : n - o;
        if (s3v_badw(&d->k.v, m))
            m >>= 1;
        e = back ? n - o - m : o;
        g2_room(d, 5);
        s3v_span(&d->k.v, s + ((uint32_t)e << sh), t + ((uint32_t)e << sh), m, back);
        s2_go(d);
    }
}

static void g2_rect(struct g2d *d, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                    uint32_t c, uint8_t rop)
{
    uint32_t a;
#ifdef S3V_TEST
    c = ~c;                             /* Pruefbau: Flaechen der Einheit sichtbar */
#endif
    g2_room(d, 6);
    if (!d->k.v.lines) {
        d->k.v.rop = rop;
        s3v_fill(&d->k.v, x, y, w, h, c);
        s2_go(d);
        d->k.v.rop = 0;
        return;
    }
    s3v_op(&d->k.v, c, SC_ROPP(rop));
    for (a = s2_at(d, x, y); h; h--, a += d->k.v.pitch)
        s2_line(d, a, a, w, 0);
}

static int g2_line(struct g2d *d, const struct hw_line HWPTR l, uint32_t c, uint8_t rop)
{
    int r;
    g2_room(d, 9);
    d->k.v.rop = rop;
    r = s3v_bres(&d->k.v, l, c, 0);
    if (r) {
        d->k.line = 1;
        s2_go(d);
    }
    d->k.v.rop = 0;
    return r;
}
static void s2_blit(struct g2d *d, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                    uint16_t w, uint16_t h)
{
    uint8_t up = sy < dy, back = sy == dy && sx < dx;
    uint16_t n;
    uint32_t s, t;
    if (d->k.v.lines) {
        g2_room(d, 1);
        s3v_cmd(&d->k.v, SC_ALL | s3v_src(&d->k.v) | (back ? 0 : SC_XP) | SC_YP);
        s = s2_at(d, sx, up ? sy + h - 1 : sy);
        t = s2_at(d, dx, up ? dy + h - 1 : dy);
        while (h--) {
            s2_line(d, s, t, w, back);
            if (up) {
                s -= d->k.v.pitch;
                t -= d->k.v.pitch;
            } else {
                s += d->k.v.pitch;
                t += d->k.v.pitch;
            }
        }
        return;
    }
    if (s3v_badw(&d->k.v, w << (d->k.v.deep & 1))) {
        n = w >> 1;                     /* zuerst die Seite, zu der es geht */
        if (sx < dx) {
            s2_blit(d, sx + n, sy, dx + n, dy, w - n, h);
            s2_blit(d, sx, sy, dx, dy, n, h);
        } else {
            s2_blit(d, sx, sy, dx, dy, n, h);
            s2_blit(d, sx + n, sy, dx + n, dy, w - n, h);
        }
        return;
    }
    /* senkrecht versetzt: in Streifen so hoch wie der Versatz, dann
       ueberlappen sich Quelle und Ziel eines Auftrags nicht. Die Karte
       kostet das nur einen Auftrag je Streifen; 86Box kopiert solche
       Auftraege zeilenweise statt Punkt fuer Punkt */
    n = up ? dy - sy : sy - dy;
    if (n < 4)
        n = h;
    while (h) {
        if (n > h)
            n = h;
        h -= n;
        g2_room(d, 4);
        if (up)
            s3v_copy(&d->k.v, sx, sy + h, dx, dy + h, w, n);
        else {
            s3v_copy(&d->k.v, sx, sy, dx, dy, w, n);
            sy += n;
            dy += n;
        }
        s2_go(d);
    }
}

static void g2_blit(struct g2d *d, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                    uint16_t w, uint16_t h, uint8_t rop)
{
    d->k.v.rop = rop;
    s2_blit(d, sx, sy, dx, dy, w, h);
    d->k.v.rop = 0;
}

static void g2_dup(struct g2d *d, uint16_t x, uint16_t y, uint16_t w)
{
    uint32_t a;
    if (!d->k.v.lines) {
        g2_room(d, 4);
        s3v_copy(&d->k.v, x, y - 1, x, y, w, 1);
        s2_go(d);
        return;
    }
    a = s2_at(d, x, y);
    g2_room(d, 1);
    s3v_cmd(&d->k.v, SC_ALL | SC_COPY | SC_XP | SC_YP);
    s2_line(d, a - d->k.v.pitch, a, w, 0);
}

/* eine Zeile an die Karte; m: 0 = wie sie ist, sonst Bits verdoppeln und mit m
   auswaehlen (32 Bit je Punkt: 55h obere, AAh untere Worte) */
static uint8_t s2_x2(uint8_t v)         /* 4 Bit -> 8                     */
{
    v = (v | v << 2) & 0x33;
    v = (v | v << 1) & 0x55;
    return v | v << 1;
}
static void s2_put(struct g2d *d, const uint8_t HWPTR s, uint16_t st, uint8_t m, uint16_t dw2)
{
    uint16_t i;
    if (!m) {
        hm_outs32(d->k.im, s, st >> 2);
        return;
    }
    for (i = 0; i < st && i < sizeof(d->k.rb) / 2; i++) {
        d->k.rb[i * 2] = s2_x2((s[i] ^ d->k.inv) >> 4) & m;
        d->k.rb[i * 2 + 1] = s2_x2((s[i] ^ d->k.inv) & 15) & m;
    }
    hm_outs32(d->k.im, (const uint8_t HWPTR)d->k.rb, dw2);
}
/* h Zeilen ab x, y (Bildpunkte), Beschnitt l bis r - 1; der Auftrag steht
   schon (s3v_dset) */
static void s2_data(struct g2d *d, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                    uint16_t l, uint16_t r, const uint8_t HWPTR s, uint16_t st, uint8_t m)
{
    uint8_t xs = d->k.v.deep & 1;
    uint16_t dw2 = (w + 15) >> 4, n = s3v_datw(&d->k.v, w << xs), more = 0, i;
    uint32_t b;
    if (n != w << xs)                   /* so viele Doppelworte je Zeile mehr */
        more = d->k.v.cmd & SC_MONO ? ((n + 31) >> 5) - (((w << xs) + 31) >> 5) :
               (((n << (d->k.v.deep != 2)) + 3) >> 2) - (((w << xs << (d->k.v.deep != 2)) + 3) >> 2);
    if (!d->k.v.lines) {
        g2_room(d, 3);
        s3v_put(&d->k.v, S3_CLIPLR, (uint32_t)(l << xs) << 16 | ((r << xs) - 1));
        s3v_put(&d->k.v, S3_WH, (uint32_t)(n - 1) << 16 | h);
        s3v_put(&d->k.v, S3_DSTXY, (uint32_t)(x << xs) << 16 | y);
        for (; h && !d->bad; h--, s += st) {
            s2_put(d, s, st, m, dw2);
            for (i = more; i; i--)
                hm_wr32(d->k.im, 0, 0UL);
        }
        d->slots = 0;
        return;
    }
    for (b = s2_at(d, x, y); h && !d->bad; h--, s += st, b += d->k.v.pitch) {
        g2_room(d, 4);
        s3v_dline(&d->k.v, b, x << xs, n, l << xs, r << xs);
        s2_put(d, s, st, m, dw2);
        for (i = more; i; i--)
            hm_wr32(d->k.im, 0, 0UL);
        d->slots = 0;
    }
}
static void s2_dset(struct g2d *d, uint8_t mono, uint32_t fg, uint32_t bg, uint8_t trans)
{
    g2_room(d, 7);
    s3v_dset(&d->k.v, mono, fg, bg, trans);
}

/* Verknuepfungen, die nicht nach der Quelle fragen: mit ihnen nimmt die Karte
   die Daten nie an und haengt (XFree86 3.3.6 s3v). -> dasselbe mit einer festen
   Farbe (nc), 0Ah = nichts zu tun */
#define S2_NOSRC(r) (!(((r) ^ (r) >> 2) & 3))
static uint8_t s2_nosrc(struct g2d *d, uint8_t rop)
{
    d->k.nc = rop ? 0xFFFFFFFFUL : 0UL;
    return rop == 0x0A ? rop : rop == 5 ? G2_XOR : G2_COPY;
}

static void g2_mono(struct g2d *d, const struct ddi_lmono HWPTR m, const uint8_t HWPTR s,
                    uint16_t st, uint16_t w, uint16_t h, uint8_t rop)
{
    uint8_t xs = d->k.v.deep & 1, tr = m->fl & 1, ps, two, bg = 0;
    uint32_t c = m->fg;
    if (S2_NOSRC(rop)) {
        rop = s2_nosrc(d, rop);
        if (rop == 0x0A)
            return;
        c = d->k.nc;
        if (!tr) {
            g2_rect(d, m->cx0, m->cy0, w, h, c, rop);
            return;
        }
    }
    if (xs && !tr && rop == G2_COPY) {
        g2_rect(d, m->cx0, m->cy0, w, h, m->bg, G2_COPY);
        tr = 1;
    }
    /* 32 Bit: zwei Durchgaenge, je Spaltenart einer; haben beide Worte
       dieselbe Farbe, reicht einer. Deckend und verknuepft: danach die
       umgekehrten Bits in der Hintergrundfarbe */
    if (xs && !tr)
        tr = bg = 1;
    d->k.v.rop = rop;
again:
    two = xs && (uint16_t)c != (uint16_t)(c >> 16);
    for (ps = two + 1; ps; ps--) {
        s2_dset(d, 1, ps == 2 ? c >> 16 : c, m->bg, tr);
        s2_data(d, m->x, m->cy0, m->w, h, m->cx0, m->cx1, s, st,
                !xs ? 0 : ps == 2 ? 0x55 : two ? 0xAA : 0xFF);
    }
    if (bg) {
        bg = 0;
        c = m->bg;
        d->k.inv = 0xFF;
        goto again;
    }
    d->k.inv = 0;
    d->k.v.rop = 0;
}

static void g2_image(struct g2d *d, const struct ddi_lcolor HWPTR m, const uint8_t HWPTR s,
                     uint16_t st, uint8_t rop)
{
    if (S2_NOSRC(rop)) {
        rop = s2_nosrc(d, rop);
        if (rop != 0x0A)
            g2_rect(d, m->x, m->y, m->w, m->h, d->k.nc, rop);
        return;
    }
    d->k.v.rop = rop;
    s2_dset(d, 0, 0, 0, 0);
    s2_data(d, m->x, m->y, m->w, m->h, m->x, m->x + m->w, s, st, 0);
    d->k.v.rop = 0;
}

#endif
