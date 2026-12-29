/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - Auftraege der Grafik-DDI (docs/DDI.md) pruefen und an einen
 * Kartenkern geben, gemeinsam fuer S3, Cirrus, ATI und Tseng. Zweimal
 * gebraucht: vom Treiber in Ring 0 und vom Modul *.GDR in Ring 3
 * (gdr/gdrmain.h) - so zeichnen beide Wege aus derselben Quelle. Matrox hat
 * dafuer mga2d.h (aelter, mit Zeiger).
 *
 * Eingebunden von <karte>2d.h, das vorher G2_CHIP (Struktur des Kerns)
 * festlegt und danach liefert:
 *   g2_busy(d)          Einheit beschaeftigt?
 *   g2_free(d)          freie Plaetze der Warteschlange (0 = keine)
 *   g2_flush(d)         haengenden Auftrag loswerden (dessen Bilddaten nicht
 *                       mehr kommen)
 *   g2_begin(d)         Ausgangszustand, vor dem ersten Auftrag
 *   g2_rect(d, x, y, w, h, c, rop), g2_blit(d, sx, sy, dx, dy, w, h, rop)
 *                       rop = Verknuepfung wie in DDL_ROP, G2_COPY = setzen
 *   g2_line(d, l, c, rop)  schraege Linie, 0 = kann die Karte so nicht (dann
 *                       zeichnet g2_runs sie aus Rechtecken)
 *   g2_mono(d, m, s, st, w, h, rop), g2_image(d, m, s, st, rop)
 *                       Bitmap samt Daten ab s, st Byte je Zeile
 *   g2_dup(d, x, y, w)  Zeile y bekommt den Inhalt der Zeile darueber
 * Angaben sind dann geprueft: ganz im Bild und nicht leer.
 *
 * Die Huelle liefert g2_late(d, n): beim Warten alle 4096 Abfragen gerufen
 * (n = zum wievielten Mal), 1 = aufgeben.
 */
#ifndef GFX2D_H
#define GFX2D_H
#include "../include/fapi_abi.h"        /* DDI_*                          */
#include "chip/line.h"

struct g2d {
    G2_CHIP k;
    uint16_t slots;                     /* sicher freie Plaetze: Zustand
                                           nur lesen, wenn sie weg sind   */
    uint8_t st;                         /* g2_begin ist gelaufen          */
    uint8_t pend;                       /* Auftraege laufen vielleicht    */
    uint8_t nowait;                     /* Aufrufer wartet mit DDI_SYNC   */
    uint8_t bad;                        /* Warten aufgegeben              */
    struct hw_line ln;
};
#define G2_OK       0
#define G2_CMD      1                   /* falsche Angabe                 */
#define G2_IO       2                   /* Einheit haengt                 */
#define G2_COPY     0x0C                /* Verknuepfungen                 */
#define G2_XOR      0x06
/* aus fl; b = 1: Bit 0 heisst XOR (Flaechen, Linien) */
static uint8_t g2_rop(uint8_t fl, uint8_t b)
{
    return fl >> 4 ? fl >> 4 : fl & b ? G2_XOR : G2_COPY;
}

static int g2_late(struct g2d *d, uint16_t n);
static int g2_busy(struct g2d *d);
static uint16_t g2_free(struct g2d *d);
static void g2_flush(struct g2d *d);
static void g2_begin(struct g2d *d);
static void g2_rect(struct g2d *d, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                    uint32_t c, uint8_t rop);
static void g2_blit(struct g2d *d, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                    uint16_t w, uint16_t h, uint8_t rop);
static int g2_line(struct g2d *d, const struct hw_line HWPTR l, uint32_t c, uint8_t rop);
static void g2_mono(struct g2d *d, const struct ddi_lmono HWPTR m, const uint8_t HWPTR s,
                    uint16_t st, uint16_t w, uint16_t h, uint8_t rop);
static void g2_image(struct g2d *d, const struct ddi_lcolor HWPTR m, const uint8_t HWPTR s,
                     uint16_t st, uint8_t rop);
static void g2_dup(struct g2d *d, uint16_t x, uint16_t y, uint16_t w);

/* warten, bis die Einheit frei ist -> 0, 1 = haengt */
static int g2_idle(struct g2d *d)
{
    uint16_t i, n;
    d->pend = 0;
    for (n = 0; ; n++) {
        for (i = 0; i < 4096; i++)
            if (!g2_busy(d))
                return 0;
        if (g2_late(d, n))
            break;
    }
    d->slots = 0;
    d->st = 0;
    g2_flush(d);
    return g2_busy(d);
}
/* n Plaetze belegen. Kommt keiner frei, gehen die Auftraege bis zum Ende des
   Aufrufs verloren (bad) */
static void g2_room(struct g2d *d, uint16_t n)
{
    uint16_t i, t;
    for (t = 0; d->slots < n && !d->bad; t++) {
        for (i = 0; i < 4096 && d->slots < n; i++)
            d->slots = g2_free(d);
        if (d->slots < n && g2_late(d, t))
            d->bad = 1;
    }
    d->slots = d->slots < n ? 0 : d->slots - n;
}
static uint8_t g2_done(struct g2d *d)
{
    if (d->bad) {
        d->bad = 0;
        g2_idle(d);
        return G2_IO;
    }
    if (d->nowait) {
        d->pend = 1;
        return G2_OK;
    }
    return g2_idle(d) ? G2_IO : G2_OK;
}
static void g2_start(struct g2d *d)
{
    if (!d->st) {
        d->st = 1;
        g2_begin(d);
    }
}
/* Rechteck ganz im Bild und nicht leer */
static int g2_in(struct g2d *d, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    return w && h && x < d->k.w && y < d->k.h && w <= d->k.w - x && h <= d->k.h - y;
}

/* Angaben von f nach d->ln -> 1 = Linie ganz im Bild */
static int g2_lchk(struct g2d *d, const struct ddi_lline HWPTR f)
{
    d->ln.x = f->x;
    d->ln.y = f->y;
    d->ln.n = f->n;
    d->ln.e = f->e;
    d->ln.ai = f->ai;
    d->ln.ad = f->ad;
    d->ln.fl = f->fl;
    return line_in(&d->ln, d->k.w, d->k.h);
}
/* Linie d->ln aus waagerechten bzw. senkrechten Stuecken */
static void g2_runs(struct g2d *d, uint32_t c, uint8_t rop)
{
    uint16_t x = d->ln.x, y = d->ln.y, n = d->ln.n, ai = d->ln.ai, ad = d->ln.ad, k;
    int16_t e = d->ln.e;
    uint8_t fl = d->ln.fl;
    while (n && !d->bad) {
        k = 0;
        do {
            k++;
            e += ai;
        } while (--n && e <= 0);
        if (fl & DDLF_YMAJ) {
            g2_rect(d, x, fl & DDLF_UP ? y - k + 1 : y, 1, k, c, rop);
            y = fl & DDLF_UP ? y - k : y + k;
        } else {
            g2_rect(d, fl & DDLF_LEFT ? x - k + 1 : x, y, k, 1, c, rop);
            x = fl & DDLF_LEFT ? x - k : x + k;
        }
        if (e > 0) {
            e -= ad;
            if (fl & DDLF_YMAJ)
                x = fl & DDLF_LEFT ? x - 1 : x + 1;
            else
                y = fl & DDLF_UP ? y - 1 : y + 1;
        }
    }
}

static uint8_t g2_list(struct g2d *d, const uint8_t HWPTR u, uint16_t n, uint8_t bsh)
{
    uint16_t o = 0, st;
    uint32_t l;
    g2_start(d);
    while (o < n && !d->bad) {
        if (u[o] == DDIL_FILL && n - o >= sizeof(struct ddi_lfill)) {
            const struct ddi_lfill HWPTR f = (const struct ddi_lfill HWPTR)(u + o);
            if (!g2_in(d, f->x, f->y, f->w, f->h))
                break;
            g2_rect(d, f->x, f->y, f->w, f->h, f->c, g2_rop(f->fl, 1));
            o += sizeof(struct ddi_lfill);
        } else if (u[o] == DDIL_LINE && n - o >= sizeof(struct ddi_lline)) {
            const struct ddi_lline HWPTR f = (const struct ddi_lline HWPTR)(u + o);
            if (!g2_lchk(d, f))
                break;
            if (!g2_line(d, &d->ln, f->c, g2_rop(f->fl & 0xF1, 1)))
                g2_runs(d, f->c, g2_rop(f->fl & 0xF1, 1));
            o += sizeof(struct ddi_lline);
        } else if (u[o] == DDIL_MONO && n - o >= sizeof(struct ddi_lmono)) {
            const struct ddi_lmono HWPTR m = (const struct ddi_lmono HWPTR)(u + o);
            o += sizeof(struct ddi_lmono);
            if (!g2_in(d, m->x, m->y, m->w, m->h) || m->cx0 >= m->cx1 || m->cy0 >= m->cy1 ||
                m->cx0 < m->x || m->cy0 < m->y || m->cx1 > m->x + m->w || m->cy1 > m->y + m->h)
                break;
            st = ((m->w + 31) >> 5) << 2;
            l = hw_mul16(st, m->h);
            if (l > (uint16_t)(n - o))
                break;
            g2_mono(d, m, u + o + (m->cy0 - m->y) * st, st, m->cx1 - m->cx0, m->cy1 - m->cy0,
                    g2_rop(m->fl, 0));
            o += (uint16_t)l;
        } else if (u[o] == DDIL_COLOR && n - o >= sizeof(struct ddi_lcolor)) {
            const struct ddi_lcolor HWPTR m = (const struct ddi_lcolor HWPTR)(u + o);
            o += sizeof(struct ddi_lcolor);
            if (!g2_in(d, m->x, m->y, m->w, m->h))
                break;
            st = ((m->w << bsh) + 3) & ~3;
            l = hw_mul16(st, m->h);
            if (l > (uint16_t)(n - o))
                break;
            g2_image(d, m, u + o, st, g2_rop(m->fl, 0));
            o += (uint16_t)l;
        } else if (u[o] == DDIL_COPY && n - o >= sizeof(struct ddi_lcopy)) {
            const struct ddi_lcopy HWPTR c = (const struct ddi_lcopy HWPTR)(u + o);
            if (!g2_in(d, c->sx, c->sy, c->w, c->h) || !g2_in(d, c->dx, c->dy, c->w, c->h))
                break;
            g2_blit(d, c->sx, c->sy, c->dx, c->dy, c->w, c->h, g2_rop(c->fl, 0));
            o += sizeof(struct ddi_lcopy);
        } else
            break;
    }
    st = g2_done(d);
    return o < n && st == G2_OK ? G2_CMD : (uint8_t)st;
}

static uint8_t g2_fill(struct g2d *d, const struct ddi_fill HWPTR f)
{
    if (!g2_in(d, f->x, f->y, f->w, f->h))
        return G2_CMD;
    g2_start(d);
    g2_rect(d, f->x, f->y, f->w, f->h, f->c, G2_COPY);
    return g2_done(d);
}

static uint8_t g2_copy(struct g2d *d, const struct ddi_copy HWPTR c)
{
    if (!g2_in(d, c->sx, c->sy, c->w, c->h) || !g2_in(d, c->dx, c->dy, c->w, c->h))
        return G2_CMD;
    g2_start(d);
    g2_blit(d, c->sx, c->sy, c->dx, c->dy, c->w, c->h, G2_COPY);
    return g2_done(d);
}

static uint8_t g2_rows(struct g2d *d, const struct ddi_rows HWPTR r, uint16_t n)
{
    uint16_t i;
    if (n < 9 || !g2_in(d, r->x, r->y, r->w, r->h) || r->h > ((n - 8) << 3))
        return G2_CMD;
    g2_start(d);
    for (i = 1; i < r->h; i++)
        if (r->bits[i >> 3] & (1 << (i & 7)))
            g2_dup(d, r->x, r->y + i, r->w);
    return g2_done(d);
}

#endif
