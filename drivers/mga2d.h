/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - Auftraege der Grafik-DDI (docs/DDI.md) auf den Kartenkern
 * Matrox (chip/mga.h) umsetzen: Pruefen der Angaben, Platz in der
 * Warteschlange, Warten. Zweimal gebraucht: von MGA.SYS (Ring 0, wie bis
 * 6.8) und von MGA.GDR (Ring 3, gdr/mga.c) - so zeichnen beide Wege aus
 * derselben Quelle.
 *
 * Die Huelle liefert m2_late(d, n): wird beim Warten alle 4096 Abfragen
 * gerufen (n = zum wievielten Mal), 1 = aufgeben.
 */
#ifndef MGA2D_H
#define MGA2D_H
#include "../include/fapi_abi.h"        /* DDI_*                          */
#undef mga_fill                         /* dort alte Namen der Strukturen */
#undef mga_copy
#undef mga_cursor
#undef mga_curpos
#include "chip/mga.h"

struct m2d {
    struct mga k;
    struct hw_line ln;
    uint16_t slots;                     /* sicher freie Plaetze: Zustand
                                           nur lesen, wenn sie weg sind   */
    uint8_t st;                         /* mga_state ist gelaufen         */
    uint8_t win;                        /* mga_window ist gelaufen        */
    uint8_t pend;                       /* Auftraege laufen vielleicht    */
    uint8_t nowait;                     /* Aufrufer wartet mit DDI_SYNC   */
};
#define M2_OK       0
#define M2_CMD      1                   /* falsche Angabe                 */
#define M2_IO       2                   /* Einheit haengt                 */

static int m2_late(struct m2d *d, uint16_t n);

/* warten, bis die Einheit frei ist -> 0, 1 = haengt */
static int m2_idle(struct m2d *d)
{
    uint16_t i, n;
    d->pend = 0;
    for (n = 0; ; n++) {
        for (i = 0; i < 4096; i++)
            if (!mga_busy(&d->k)) {
                mga_flush(&d->k);
                return 0;
            }
        if (m2_late(d, n))
            break;
    }
    /* Ein Bild (ILOAD), dessen Rest nicht mehr kommt: der Zeichner in Ring 3
       wurde mittendrin unterbrochen. Mit Nullen zu Ende bringen, sonst steht
       die Einheit fuer immer */
    for (i = 0; i < 16384 && mga_busy(&d->k); i++)
        if (mga_room(&d->k))
            hm_wr32(d->k.regs, 0, 0UL);
    d->slots = 0;
    return mga_busy(&d->k);
}
static void m2_room(struct m2d *d, uint16_t n)
{
    uint16_t t = 0;
    while (d->slots < n && t++ < 4000)
        d->slots = mga_room(&d->k);
    d->slots = d->slots < n ? 0 : d->slots - n;
}
static void m2_begin(struct m2d *d)
{
    if (d->st)
        return;
    m2_room(d, 7);
    mga_state(&d->k);
    d->st = 1;
}
static void m2_window(struct m2d *d)
{
    if (d->win)
        return;
    m2_idle(d);                         /* einmal je Modus                */
    mga_window(&d->k);
    d->win = 1;
}
static uint8_t m2_done(struct m2d *d)
{
    if (d->nowait) {
        d->pend = 1;
        return M2_OK;
    }
    return m2_idle(d) ? M2_IO : M2_OK;
}
/* Rechteck ganz im Bild und nicht leer */
static int m2_in(struct m2d *d, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    return w && h && x < d->k.w && y < d->k.h && w <= d->k.w - x && h <= d->k.h - y;
}

/* Angaben von f nach d->ln -> 1 = Linie ganz im Bild */
static int m2_lchk(struct m2d *d, const struct ddi_lline HWPTR f)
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

/* Verknuepfung aus fl (DDL_ROP); b = 1: Bit 0 heisst XOR */
static void m2_mix(struct m2d *d, uint8_t fl, uint8_t b)
{
    uint8_t r = fl >> 4 ? fl >> 4 : fl & b ? 6 : 0x0C;
    d->k.mix = r == 0x0C ? 0 : MG_MIX(r);
}

/* DDI_LIST: Flaechen und Bitmaps am Stueck. Die Bitmaps gehen durch das
   Datenfenster, einfarbige als Bits - die Farben setzt die Karte ein */
static uint8_t m2_part(struct m2d *d, const uint8_t HWPTR u, uint16_t n)
{
    uint16_t o = 0, dw, l;
    m2_begin(d);
    while (o < n) {
        if (u[o] == DDIL_FILL && n - o >= sizeof(struct ddi_lfill)) {
            const struct ddi_lfill HWPTR f = (const struct ddi_lfill HWPTR)(u + o);
            if (!m2_in(d, f->x, f->y, f->w, f->h))
                return M2_CMD;
            m2_room(d, 7);
            m2_mix(d, f->fl, 1);
            mga_fill(&d->k, f->x, f->y, f->w, f->h, f->c);
            o += sizeof(struct ddi_lfill);
            /* Ellipsen, breite Linien: viele kleine Flaechen hintereinander */
            for (dw = f->fl; n - o >= sizeof(struct ddi_lfill); o += sizeof(struct ddi_lfill)) {
                f = (const struct ddi_lfill HWPTR)(u + o);
                if (f->art != DDIL_FILL || f->fl != (uint8_t)dw ||
                    !m2_in(d, f->x, f->y, f->w, f->h))
                    break;              /* falsche Angabe: oben           */
                if (d->slots < 3)
                    m2_room(d, 3);
                else
                    d->slots -= 3;
                mga_next(&d->k, f->x, f->y, f->w, f->h, f->c);
            }
            continue;
        }
        if (u[o] == DDIL_LINE && n - o >= sizeof(struct ddi_lline)) {
            const struct ddi_lline HWPTR f = (const struct ddi_lline HWPTR)(u + o);
            if (!m2_lchk(d, f))
                return M2_CMD;
            m2_room(d, 11);
            m2_mix(d, f->fl, 1);
            mga_bres(&d->k, &d->ln, f->c, 0);
            o += sizeof(struct ddi_lline);
            continue;
        }
        if (u[o] == DDIL_COPY && n - o >= sizeof(struct ddi_lcopy)) {
            const struct ddi_lcopy HWPTR c = (const struct ddi_lcopy HWPTR)(u + o);
            if (!m2_in(d, c->sx, c->sy, c->w, c->h) || !m2_in(d, c->dx, c->dy, c->w, c->h))
                return M2_CMD;
            m2_room(d, 10);
            m2_mix(d, c->fl, 0);
            mga_copy(&d->k, c->sx, c->sy, c->dx, c->dy, c->w, c->h);
            o += sizeof(struct ddi_lcopy);
            continue;
        }
        if (u[o] == DDIL_MONO && n - o >= sizeof(struct ddi_lmono)) {
            const struct ddi_lmono HWPTR m = (const struct ddi_lmono HWPTR)(u + o);
            o += sizeof(struct ddi_lmono);
            dw = (m->w + 31) >> 5;
            if (m->w > 2048 || m->h > 1024 || !m2_in(d, m->x, m->y, m->w, m->h) ||
                m->cx0 >= m->cx1 || m->cy0 >= m->cy1 || m->cx1 > d->k.w || m->cy1 > d->k.h ||
                hw_mul16(dw, m->h) > 1792 || (n - o) >> 2 < (l = dw * m->h))
                return M2_CMD;
            m2_window(d);
            m2_room(d, 11);
            m2_mix(d, m->fl, 0);
            mga_mono(&d->k, m->x, m->y, m->w, m->h, m->fg, m->bg, m->fl & 1,
                     m->cx0, m->cy0, m->cx1, m->cy1);
        } else if (u[o] == DDIL_COLOR && n - o >= sizeof(struct ddi_lcolor)) {
            const struct ddi_lcolor HWPTR m = (const struct ddi_lcolor HWPTR)(u + o);
            o += sizeof(struct ddi_lcolor);
            if (!m2_in(d, m->x, m->y, m->w, m->h))
                return M2_CMD;
            dw = ((m->w << (d->k.deep == 1 ? 2 : d->k.deep ? 0 : 1)) + 3) >> 2;
            if (hw_mul16(dw, m->h) > 1792 || (n - o) >> 2 < (l = dw * m->h))
                return M2_CMD;
            m2_window(d);
            m2_room(d, 9);
            m2_mix(d, m->fl, 0);
            mga_image(&d->k, m->x, m->y, m->w, m->h);
        } else
            return M2_CMD;
        hm_outs32(d->k.regs, u + o, l);
        d->slots = 0;
        o += l << 2;
    }
    return m2_done(d);
}

static uint8_t m2_list(struct m2d *d, const uint8_t HWPTR u, uint16_t n)
{
    uint8_t r = m2_part(d, u, n);
    if (r == M2_CMD && m2_done(d) == M2_IO)     /* falsche Angabe mitten in  */
        r = M2_IO;                      /* der Liste: was davor steht,    */
    d->k.mix = 0;                       /* laeuft noch - DDI_SYNC wartet  */
    return r;
}

static uint8_t m2_fill(struct m2d *d, const struct ddi_fill HWPTR f)
{
    if (!m2_in(d, f->x, f->y, f->w, f->h))
        return M2_CMD;
    m2_begin(d);
    m2_room(d, 7);
    mga_fill(&d->k, f->x, f->y, f->w, f->h, f->c);
    return m2_done(d);
}

static uint8_t m2_copy(struct m2d *d, const struct ddi_copy HWPTR c)
{
    if (!m2_in(d, c->sx, c->sy, c->w, c->h) || !m2_in(d, c->dx, c->dy, c->w, c->h))
        return M2_CMD;
    m2_begin(d);
    m2_room(d, 10);
    mga_copy(&d->k, c->sx, c->sy, c->dx, c->dy, c->w, c->h);
    return m2_done(d);
}

/* DDI_ROWS: je Zeile ein Auftrag, ohne zwischendurch auf die Einheit zu
   warten (sie arbeitet der Reihe nach) */
static uint8_t m2_rows(struct m2d *d, const struct ddi_rows HWPTR r, uint16_t n)
{
    uint16_t i;
    if (n < 9 || !m2_in(d, r->x, r->y, r->w, r->h) || r->h > ((n - 8) << 3))
        return M2_CMD;
    m2_begin(d);
    m2_room(d, 7);
    mga_dupset(&d->k, r->x, r->w);
    for (i = 1; i < r->h; i++) {
        if (!(r->bits[i >> 3] & (1 << (i & 7))))
            continue;
        m2_room(d, 3);
        mga_dup(&d->k, r->x, r->y + i, r->w);
    }
    return m2_done(d);
}

#endif
