/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MGA.GDR - Ring-3-Teil des Treibers MGA.SYS (Matrox Millennium, Mystique,
 * Millennium II): 2D-Einheit und Mauszeiger im Programm der Oberflaeche,
 * AT-DOS 6.9, braucht einen 386. Schnittstelle include/gdr.h.
 *
 * Kartenkern und Auftraege sind dieselben wie in MGA.SYS
 * (drivers/chip/mga.h, drivers/mga2d.h). Hier kommt nur dazu, was Ring 3
 * ausmacht: der Taskwechsel darf ueberall dazwischenkommen. Bleibt die
 * Sitzung vorn, stoert das nicht - die Karte wartet. Ging sie nach hinten,
 * liegt der Selektor der Register auf unbenutztem Speicher (kernel/vgagfx.c
 * gmap_park); alles Weitere geht ins Leere, und front() merkt es am Ende.
 */
#include "../include/gdr.h"
#include "../drivers/mga2d.h"

struct work {
    struct m2d d;
    uint16_t regs, regs_max;
    int16_t hx, hy, x, y;
    uint8_t cok, have;
    HWMEM curs;
    uint32_t curs_at;
};

uint16_t lsl_(uint16_t sel);
#pragma aux lsl_ = "xor ax,ax" "lsl ax,dx" __parm [__dx] __value [__ax];

static int front(struct work __far *w)
{
    return w->regs && lsl_(w->regs) == w->regs_max;
}

/* struct m2d steht vorn in struct work */
static int m2_late(struct m2d *d, uint16_t n)
{
    return !front((struct work __far *)d) || n > 400;
}

static void curpos(struct work __far *w)
{
    if (w->x == -32768 || !w->have)
        mga_curpos(&w->d.k, 0, 0, 0);
    else
        mga_curpos(&w->d.k, w->x - w->hx, w->y - w->hy, 1);
}

short __far __pascal __export GDRENTRY(struct gdr_req __far *r)
{
    struct work __far *w = (struct work __far *)r->work;
    uint8_t st = M2_CMD;

    if (r->size < sizeof(struct gdr_req))
        return GDR_ERR_CMD;
    if (r->fn == DDI_INFO) {
        struct gdr_info __far *i = (struct gdr_info __far *)r->buf;
        if (r->len < sizeof(struct gdr_info))
            return GDR_ERR_CMD;
        i->ver = DDI_VERSION;
        i->size = sizeof(struct gdr_info);
        i->work = sizeof(struct work);
        return GDR_OK;
    }
    if (r->fn == DDI_MAP) {
        const struct ddi_map __far *m = (const struct ddi_map __far *)r->buf;
        if (r->len < sizeof(struct ddi_map) || m->size < sizeof(struct ddi_map) ||
            !mga_id(&w->d.k, m->dev, (uint8_t)m->rev))
            return GDR_ERR_CMD;
        w->regs = m->regs;
        w->regs_max = m->regs_max;
        w->d.k.regs = (HWREGS)((unsigned long)m->regs << 16);
        w->curs = (HWMEM)(((unsigned long)m->curs << 16) | m->curs_off);
        w->curs_at = m->curs_at;
        w->cok = (uint8_t)m->curs_ok;
        w->have = 0;
        w->d.st = w->d.win = 0;
        w->d.slots = 0;
        w->d.pend = 1;
        return front(w) ? GDR_OK : GDR_NOTREADY;
    }
    if (r->fn == DDI_SETUP) {           /* fasst die Karte nicht an       */
        const struct ddi_setup __far *s = (const struct ddi_setup __far *)r->buf;
        if (r->len < 8 || !mga_adopt(&w->d.k, s->w, s->h, s->pitch, (uint8_t)s->bpp))
            return GDR_ERR_CMD;
        w->d.st = 0;
        w->d.nowait = 0;
        w->x = -32768;
        return GDR_OK;
    }
    if (r->fn == DDI_SYNC)
        w->d.nowait = 1;
    if (!front(w))                      /* hinten laeuft nichts mehr      */
        return r->fn == DDI_SYNC ? GDR_OK : GDR_NOTREADY;
    switch (r->fn) {
    case DDI_SYNC:
        st = w->d.pend && m2_idle(&w->d) ? M2_IO : M2_OK;
        break;
    case DDI_FILL:
        if (r->len >= sizeof(struct ddi_fill))
            st = m2_fill(&w->d, (const struct ddi_fill __far *)r->buf);
        break;
    case DDI_COPY:
        if (r->len >= sizeof(struct ddi_copy))
            st = m2_copy(&w->d, (const struct ddi_copy __far *)r->buf);
        break;
    case DDI_ROWS:
        st = m2_rows(&w->d, (const struct ddi_rows __far *)r->buf, r->len);
        break;
    case DDI_LIST:
        st = m2_list(&w->d, (const uint8_t __far *)r->buf, r->len);
        break;
    case DDI_CURSOR: {
        const struct ddi_cursor __far *c = (const struct ddi_cursor __far *)r->buf;
        if (r->len < sizeof(struct ddi_cursor) || !w->cok)
            break;
        if (w->d.pend && !w->d.k.tvp && m2_idle(&w->d))
            return GDR_ERR_IO;          /* Mystique: Bild im Bildspeicher */
        w->hx = c->hx;
        w->hy = c->hy;
        w->have = 1;
        mga_cursor(&w->d.k, c->andm, c->xorm, w->curs, w->curs_at);
        curpos(w);
        st = M2_OK;
        break;
    }
    case DDI_CURPOS: {
        const struct ddi_curpos __far *c = (const struct ddi_curpos __far *)r->buf;
        if (r->len < sizeof(struct ddi_curpos) || !w->cok)
            break;
        w->x = c->x;
        w->y = c->y;
        curpos(w);
        st = M2_OK;
        break;
    }
    }
    return front(w) ? st : GDR_NOTREADY;
}
