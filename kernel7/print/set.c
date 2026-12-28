/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Drucker und ihre Einstellungen
 *
 * WIN.INI wie in der 6.x (gui/print.c): [windows] device=Name,ATPCL,Anschluss ist der
 * Standarddrucker, [devices] nennt den Anschluss jedes Druckers, [Name,LPT1] haelt
 * Papier, Lage und Aufloesung. */
#include "../gui/gi.h"
#include "prn.h"

static const struct { uint16_t id, w, h; uint8_t fan; char name[24]; } pap[] = {
    { 9, 2480, 3508, 0, "A4 210 x 297 mm" }, { 1, 2550, 3300, 0, "Letter 8 1/2 x 11 Zoll" },
    { 40, 2550, 3600, 1, "Endlos 8 1/2 x 12 Zoll" } };       /* Masse in 1/300 Zoll */
#define NPAP (sizeof pap / sizeof *pap)

const char *prn_paper(const struct prn_dev *d, unsigned i, unsigned *id)
{
    if (i >= NPAP || (pap[i].fan && !(d->caps & PDC_FANFOLD)))
        return 0;
    *id = pap[i].id;
    return pap[i].name;
}
void prn_geom(struct prn_set *s)
{
    unsigned i, k, id;
    for (i = 0; s->d->res[i] && s->d->res[i] != s->dpi; i++)
        ;
    if (!s->d->res[i])
        s->dpi = s->d->defdpi;
    for (i = 0; prn_paper(s->d, i, &id) && id != s->paper; i++)
        ;
    if (!prn_paper(s->d, i, &id))
        i = 0;
    s->paper = pap[i].id;
    s->orient = s->orient == 2 ? 2 : 1;
    s->color = s->d->caps & PDC_COLOR ? 1 : s->d->caps & PDC_COLOROPT ? s->color != 0 : 0;
    s->pw = pap[i].w * s->dpi / 300;
    s->ph = pap[i].h * s->dpi / 300;
    s->ox = s->dpi / 4;                 /* Rand 1/4 Zoll seitlich, 1/6 oben und unten */
    s->oy = s->dpi / 6;
    if (s->orient == 2) {
        k = s->pw; s->pw = s->ph; s->ph = k;
        if (s->d->caps & PDC_PORTRAIT) {        /* gedreht: Raender des Blatts */
            k = s->ox; s->ox = s->oy; s->oy = k;
        }
    }
    s->w = s->pw - 2 * s->ox;
    s->h = s->ph - 2 * s->oy;
}
static void section(char *b, unsigned max, const struct prn_set *s)
{
    unsigned n;
    s_cpy(b, s->d->name, (int)max);
    n = (unsigned)s_len(b);
    b[n++] = ',';
    s_cpy(b + n, s->port, (int)(max - n));
    n = (unsigned)s_len(b);
    if (n && b[n - 1] == ':')
        b[n - 1] = 0;
}
static void port_of(struct prn_set *s, const char *v)   /* "Treiber,LPT1:" */
{
    while (*v && *v != ',')
        v++;
    s_cpy(s->port, *v && v[1] ? v + 1 : "LPT1:", sizeof s->port);
}
void prn_load(struct prn_set *s, const char *name)
{
    char b[96], *drv = 0;
    unsigned i;
    int k;
    memset(s, 0, sizeof *s);
    if (!name || !*name) {
        GuiGetProfile("WIN.INI", "windows", "device", "", b, sizeof b);
        for (k = 0; b[k] && b[k] != ','; k++)
            ;
        if (b[k]) {
            b[k] = 0;
            drv = b + k + 1;
        }
        name = b;
    }
    for (i = 0; i < prn_ndev && s_icmp(name, prn_devs[i].name); i++)
        ;
    s->d = &prn_devs[i < prn_ndev ? i : 0];
    if (i < prn_ndev && drv)
        port_of(s, drv);
    else {
        GuiGetProfile("WIN.INI", "devices", s->d->name, "", b, sizeof b);
        port_of(s, b);
    }
    s->copies = 1;
    prn_opts(s);
}
void prn_opts(struct prn_set *s)
{
    char b[96];
    section(b, sizeof b, s);
    s->orient = GuiGetProfileInt("WIN.INI", b, "Orientation", 1);
    s->paper = GuiGetProfileInt("WIN.INI", b, "PaperSize", 9);
    s->dpi = GuiGetProfileInt("WIN.INI", b, "Resolution", s->d->defdpi);
    s->color = GuiGetProfileInt("WIN.INI", b, "Color", 0);
    prn_geom(s);
}
static void put(const char *sec, const char *key, unsigned v)
{
    char t[8], *p = t + sizeof t;
    *--p = 0;
    do
        *--p = (char)('0' + v % 10);
    while (v /= 10);
    GuiWriteProfile("WIN.INI", sec, key, p);
}
void prn_save(const struct prn_set *s)
{
    char b[96];
    section(b, sizeof b, s);
    put(b, "Orientation", s->orient);
    put(b, "PaperSize", s->paper);
    put(b, "Resolution", s->dpi);
    if (s->d->caps & PDC_COLOROPT)
        put(b, "Color", s->color);
}
