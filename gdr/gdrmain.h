/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - Rumpf der Grafikmodule *.GDR (include/gdr.h), deren Auftraege
 * ueber drivers/gfx2d.h laufen. Der Zeiger bleibt bei ihnen im Treiber in
 * Ring 0 (ddi_map.curs_ok = 2): seine Register teilen sich Indexports mit
 * dem Kernel.
 *
 * Davor eingebunden: <karte>2d.h; das Modul liefert
 *   gm_map(d, m)            Karte und Fenster uebernehmen, 1 = passt
 *   gm_setup(d, s)          Modus uebernehmen, 1 = passt
 * und den Umrechner G2_BSH(d): Byte je Punkt = 1 << G2_BSH.
 *
 * Der Taskwechsel darf ueberall dazwischenkommen. Bleibt die Sitzung vorn,
 * stoert das nicht - die Karte wartet. Ging sie nach hinten, liegen die
 * Selektoren auf unbenutztem Speicher (kernel/vgagfx.c gmap_park); alles
 * Weitere geht ins Leere, und front() merkt es am Ende.
 */
#ifndef GDRMAIN_H
#define GDRMAIN_H
#include "../include/gdr.h"

struct work {
    struct g2d d;                       /* steht vorn, s. g2_late         */
    uint16_t regs, regs_max;
};

uint16_t lsl_(uint16_t sel);
#pragma aux lsl_ = "xor ax,ax" "lsl ax,dx" __parm [__dx] __value [__ax];

static int front(struct work __far *w)
{
    return w->regs && lsl_(w->regs) == w->regs_max;
}
static int g2_late(struct g2d *d, uint16_t n)
{
    return !front((struct work __far *)d) || n > 400;
}

short __far __pascal __export GDRENTRY(struct gdr_req __far *r)
{
    struct work __far *w = (struct work __far *)r->work;
    uint8_t st = G2_CMD;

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
            !gm_map(&w->d, m))
            return GDR_ERR_CMD;
        w->regs = m->regs;
        w->regs_max = m->regs_max;
        w->d.st = w->d.bad = 0;
        w->d.slots = 0;
        w->d.pend = 1;
        return front(w) ? GDR_OK : GDR_NOTREADY;
    }
    if (r->fn == DDI_SETUP) {           /* fasst die Karte nicht an       */
        if (r->len < 8 || !gm_setup(&w->d, (const struct ddi_setup __far *)r->buf))
            return GDR_ERR_CMD;
        w->d.st = 0;
        w->d.nowait = 0;
        return GDR_OK;
    }
    if (r->fn == DDI_SYNC)
        w->d.nowait = 1;
    if (!front(w))                      /* hinten laeuft nichts mehr      */
        return r->fn == DDI_SYNC ? GDR_OK : GDR_NOTREADY;
    switch (r->fn) {
    case DDI_SYNC:
        st = w->d.pend && g2_idle(&w->d) ? G2_IO : G2_OK;
        break;
    case DDI_FILL:
        if (r->len >= sizeof(struct ddi_fill))
            st = g2_fill(&w->d, (const struct ddi_fill __far *)r->buf);
        break;
    case DDI_COPY:
        if (r->len >= sizeof(struct ddi_copy))
            st = g2_copy(&w->d, (const struct ddi_copy __far *)r->buf);
        break;
    case DDI_ROWS:
        st = g2_rows(&w->d, (const struct ddi_rows __far *)r->buf, r->len);
        break;
    case DDI_LIST:
        st = g2_list(&w->d, (const uint8_t __far *)r->buf, r->len, G2_BSH(&w->d));
        break;
    }
    return front(w) ? st : GDR_NOTREADY;
}

#endif
