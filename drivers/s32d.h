/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - gfx2d.h fuer die S3-Karten vor und neben der ViRGE (801 bis
 * Trio64V2) auf dem Kern chip/s3t.h, gebraucht von S3.SYS (Ports oder
 * Register im Speicher) und S3.GDR (nur im Speicher).
 *
 * Eingeblendet sind 8 KB Register ab 8000h und 4 KB ab 0 fuer die Bilddaten;
 * der Zeiger des Kerns beginnt wie bei s3v2d.h bei S3A_REGOFF.
 */
#ifndef S32D_H
#define S32D_H
#include "chip/s3t.h"
#define S3A_BASE    0x1000000UL         /* Register hinter dem Bildspeicher */
#define S3A_REGOFF  0x8000U
#define S3A_WIN     0x2000U

struct s3_card {
    struct s3a a;
    uint16_t w, h;
    HWREGS im;                          /* Bilddaten, wenn a.mm           */
    uint8_t ports;                      /* Ring 0: darf an die Ports      */
};
#define G2_CHIP struct s3_card
#include "gfx2d.h"

static int g2_busy(struct g2d *d)
{
    return s3a_busy(&d->k.a);
}
static uint16_t g2_free(struct g2d *d)
{
    return s3a_room(&d->k.a);
}
static void g2_flush(struct g2d *d)
{
    uint16_t i;
    if (d->k.ports)
        s3a_reset();
    else
        for (i = 0; i < 16384 && s3a_busy(&d->k.a); i++)
            hm_wr32(d->k.im, 0, 0UL);
}
static void g2_begin(struct g2d *d)
{
    g2_room(d, 8);
    s3a_begin(&d->k.a);
    g2_room(d, 8);
    s3a_begin2(&d->k.a);
}
/* Verknuepfung, Ausschnitt = ganzes Bild */
static void s2_mix(struct g2d *d, uint16_t f, uint16_t b, uint16_t pix)
{
    struct s3a *a = &d->k.a;
    if (a->fmix != f || a->bmix != b || a->pix != pix) {
        g2_room(d, 3);
        s3a_mix(a, f, b, pix);
    }
    if (a->clipd) {
        g2_room(d, 4);
        s3a_full(a);
    }
}

static void g2_rect(struct g2d *d, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                    uint32_t c, uint8_t rop)
{
#ifdef S3_TEST
    c = ~c;                             /* Pruefbau: Flaechen der Einheit sichtbar */
#endif
    s2_mix(d, s3a_rop(rop, TMS_FG), d->k.a.bmix, 0);
    g2_room(d, 7);
    s3a_fg(&d->k.a, c);
    s3a_rect(&d->k.a, x, y, w, h, 0);
}

static int g2_line(struct g2d *d, const struct hw_line HWPTR l, uint32_t c, uint8_t rop)
{
    s2_mix(d, s3a_rop(rop, TMS_FG), d->k.a.bmix, 0);
    g2_room(d, 2);
    s3a_fg(&d->k.a, c);
    g2_room(d, 7);
    return s3a_bres(&d->k.a, l);
}

static void g2_blit(struct g2d *d, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                    uint16_t w, uint16_t h, uint8_t rop)
{
    s2_mix(d, s3a_rop(rop, TMS_BLT), d->k.a.bmix, 0);
    g2_room(d, 7);
    s3a_blit(&d->k.a, sx, sy, dx, dy, w, h);
}

static void g2_dup(struct g2d *d, uint16_t x, uint16_t y, uint16_t w)
{
    g2_blit(d, x, y - 1, x, y, w, 1, G2_COPY);
}

/* h Zeilen zu st Byte (ganze Doppelworte), davon n Byte Inhalt */
static void s2_put(struct g2d *d, const uint8_t HWPTR s, uint16_t st, uint16_t n, uint16_t h)
{
    if (!d->k.a.mm && d->k.a.cap & S3A_BUS16) {
        for (n = (n + 1) >> 1; h; h--, s += st)
            hw_outs16(S3T_DATA, s, n);
        return;
    }
    n = (uint16_t)(hw_mul16(st, h) >> 2);   /* ohne Luecke              */
    if (!d->k.a.mm) {
        hw_outs32(S3T_DATA, s, n);
        return;
    }
    for (; n; n -= h, s += h << 2) {    /* das Fenster hat 4 KB           */
        h = n > 1024 ? 1024 : n;
        hm_outs32(d->k.im, s, h);
    }
}
/* Rechteck, dessen Punkte der Prozessor liefert. Die Einheit muss vorher
   ruhen */
static void s2_data(struct g2d *d, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t cmd)
{
    if (g2_idle(d)) {
        d->bad = 1;
        return;
    }
    s3a_rect(&d->k.a, x, y, w, h, cmd | TC_CPU | TC_BYTSEQ |
             (d->k.a.cap & S3A_BUS16 ? TC_BUS16 : TC_BUS32));
    d->slots = 0;
}

static void g2_mono(struct g2d *d, const struct ddi_lmono HWPTR m, const uint8_t HWPTR s,
                    uint16_t st, uint16_t w, uint16_t h, uint8_t rop)
{
    uint8_t tr = m->fl & 1;
    s2_mix(d, s3a_rop(rop, TMS_FG), tr ? TM_BGXOR : s3a_rop(rop, TMS_BG), 0x80);
    g2_room(d, 4);
    s3a_fg(&d->k.a, m->fg);
    s3a_bg(&d->k.a, tr ? 0UL : m->bg);
    if (w != m->w) {
        g2_room(d, 4);
        s3a_clip(&d->k.a, m->cx0, m->cy0, m->cx1, m->cy0 + h);
    }
    s2_data(d, m->x, m->cy0, m->w, h, TC_MONO);
    if (!d->bad)
        s2_put(d, s, st, ((m->w + 15) >> 4) << 1, h);
}

static void g2_image(struct g2d *d, const struct ddi_lcolor HWPTR m, const uint8_t HWPTR s,
                     uint16_t st, uint8_t rop)
{
    s2_mix(d, s3a_rop(rop, TMS_DATA), d->k.a.bmix, 0);
    s2_data(d, m->x, m->y, m->w, m->h, 0);
    if (!d->bad)
        s2_put(d, s, st, m->w << d->k.a.bsh, m->h);
}

#endif
