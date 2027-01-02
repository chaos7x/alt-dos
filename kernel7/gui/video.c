/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Filme in Fenstern (apps/atgui.h "Filme")
 *
 * Die Bilder liegen in Speicher, den Programm und Anzeigedienst teilen (med_pic in
 * fapi/media.c), geschickt wird nur, welches dran ist (DM_VIDEO). GuiVideoShow ruft ein
 * eigener Thread; dafuer gibt es eine zweite Verbindung, und was vom Fenster zu sehen
 * ist, rechnet der Hauptthread vor jedem Warten neu aus. */
#include "gi.h"
#include "../prog/dsp.h"
#include "../fapi/med32.h"

#define NVID    4
#define NBUF    8
static struct vid {
    uint8_t used;
    HWND h;
    unsigned iw, ih, pitch, nbuf, sel[NBUF];
    uint32_t key;
    volatile uint32_t seq;
    volatile unsigned last;             /* zuletzt geschickter Puffer + 1 */
    volatile unsigned since;            /* wann */
    int x, y, cx, cy;                   /* Ziel im Inhalt des Fensters */
    /* fertiger Auftrag samt Ausschnitt, zweimal: der andere Thread nimmt at[now] */
    volatile unsigned now;
    struct ready {
        struct dm m;
        struct dm_video v;
        struct dm_clip c[DM_VCLIPS];
    } at[2];
} vids[NVID];
static int32_t line[2];
static uint8_t linked;                  /* bleibt bis zum Ende: ein Thread koennte noch rufen */

static volatile struct dm_shown *tail(const struct vid *v, unsigned b)
{
    return (struct dm_shown *)(v->sel[b] + MED_AREA(v->pitch * v->ih)) - 1;
}
/* Lage und Sichtbares neu bestimmen */
static void look_at(struct vid *v)
{
    struct ready *q = &v->at[v->now ^ 1], *o = &v->at[v->now];
    static struct rgn g;
    struct wnd *w = W(v->h);
    int x, y, i;
    memset(q, 0, sizeof *q);
    q->m.op = DM_VIDEO;
    q->v = (struct dm_video){ .len = MED_AREA(v->pitch * v->ih), .key = v->key, .pitch = v->pitch,
                              .w = (uint16_t)v->iw, .h = (uint16_t)v->ih };
    if (w && v->cx > 0 && v->cy > 0) {
        origin(w, &x, &y);
        x += w->c.x0;
        y += w->c.y0;
        q->v.x = (int16_t)(x + v->x);
        q->v.y = (int16_t)(y + v->y);
        q->v.cx = (uint16_t)v->cx;
        q->v.cy = (uint16_t)v->cy;
        q->m.win = top_of(w)->wid;
        visible(w, &g, 1);
        for (i = 0; i < g.n && i < DM_VCLIPS; i++)
            q->c[i] = (struct dm_clip){ (int16_t)g.r[i].x0, (int16_t)g.r[i].y0,
                                        (uint16_t)(g.r[i].x1 - g.r[i].x0),
                                        (uint16_t)(g.r[i].y1 - g.r[i].y0) };
        q->v.n = (uint32_t)i;
    }
    q->m.len = (uint16_t)(sizeof q->m + sizeof q->v + q->v.n * sizeof q->c[0]);
    if (memcmp(q, o, sizeof *q)) {
        MD_BARRIER();
        v->now ^= 1;
    }
}
static void look_all(void)              /* gui_idle: vor dem Warten */
{
    unsigned i;
    for (i = 0; i < NVID; i++)
        if (vids[i].used)
            look_at(&vids[i]);
}
/* 0 = nichts davon zu sehen */
static int fillin(struct vid *v, unsigned b, struct ready *q)
{
    memcpy(q, &v->at[v->now], sizeof *q);
    if (!q->v.n)
        return 0;
    q->v.addr = v->sel[b];
    q->v.seq = ++v->seq;
    v->since = ms_now();
    v->last = b + 1;
    return 1;
}
static struct vid *of(const GUIVIDEO *v) { return v->slot ? &vids[v->slot - 1] : 0; }

/* Der Wirt fuer diese Programme auf der 6.10 (docs/FAPI32S.md) kennt NKP_SHARE nicht
 * und legt hier einfach etwas an */
static int shares(void)
{
    int32_t a = nk5(NK_MEM_ALLOC, 0, 4096, NKP_R | NKP_SHARE, ~0U, 0);
    if (a > 0)
        nk2(NK_MEM_FREE, a, 0);
    return a == NK_E_NOTFOUND;
}

/* immer 32 Bit: was die Karte daraus macht, weiss nur der Anzeigedienst */
WORD GuiVideoFormat(WORD *id)
{
    if (id)
        *id = 1;
    return 32;
}
BOOL GuiVideoOpen(GUIVIDEO *g, HWND h, WORD w, WORD hh, WORD fmt, WORD pitch, WORD rps, WORD nseg,
                  WORD nbuf, const WORD *sel, WORD stride)
{
    static uint32_t keys;
    struct vid *v;
    unsigned i;
    g->slot = g->skipped = 0;
    g->id = 1;
    if (!W(h) || fmt != 32 || nseg != 1 || rps < hh || !nbuf || nbuf > NBUF || !w || !hh)
        return 0;
    for (i = 0; i < NVID && vids[i].used; i++)
        ;
    if (i == NVID)
        return 0;
    if (!linked && !(linked = (uint8_t)(shares() && dsp_line(line))))
        return 0;
    v = &vids[i];
    memset(v, 0, sizeof *v);
    v->h = h;
    v->iw = w;
    v->ih = hh;
    v->pitch = pitch;
    v->nbuf = nbuf;
    v->key = ++keys;
    for (i = 0; i < nbuf; i++) {
        v->sel[i] = sel[i * stride];
        tail(v, i)->key = v->key;
        tail(v, i)->shown = 0;
    }
    v->used = 1;
    look_at(v);
    gui_idle = look_all;
    g->slot = (WORD)(v - vids) + 1;
    return 1;
}
void GuiVideoRect(GUIVIDEO *g, int x, int y, int cx, int cy)
{
    struct vid *v = of(g);
    if (!v)
        return;
    v->x = x;
    v->y = y;
    v->cx = cx;
    v->cy = cy;
    look_at(v);
}
/* Das vorige ist noch nicht gezeichnet: kurz warten, sonst auslassen. Kommt nie eine
 * Antwort (Fenster gerade weg), geht es nach einer Sekunde weiter */
void GuiVideoShow(GUIVIDEO *g, WORD buf)
{
    struct vid *v = of(g);
    struct ready q;
    unsigned i;
    if (!v || !v->used || buf >= v->nbuf)
        return;
    for (i = 0; v->last && tail(v, v->last - 1)->shown != v->seq && ms_now() - v->since < 1000; i++) {
        if (i == 8) {
            g->skipped++;
            return;
        }
        DosSleep(5);
    }
    if (fillin(v, buf, &q) &&
        nk5(NK_WRITE, line[1], NK_U(&q), q.m.len, NK_TRY, NK_TRY) != q.m.len)
        v->last = 0;                    /* nicht angekommen */
}
BOOL GuiVideoPaint(GUIVIDEO *g, HDC dc)
{
    struct vid *v = of(g);
    struct ready q;
    unsigned b;
    (void)dc;
    if (!v)
        return 0;
    look_at(v);
    b = v->last ? v->last - 1 : 0;
    /* ueber die gewohnte Verbindung, hinter dem, was das Programm schon gezeichnet hat */
    memcpy(&q, &v->at[v->now], sizeof q);
    q.v.addr = v->sel[b];
    q.v.seq = v->seq;
    if (q.v.n)
        dsp_send(&q.m);
    return 1;
}
void GuiVideoClose(GUIVIDEO *g)
{
    struct vid *v = of(g);
    struct { struct dm m; struct dm_video v; } q;
    unsigned i, n = 0;
    if (!v)
        return;
    g->slot = 0;
    v->used = 0;
    memset(&q, 0, sizeof q);
    q.m = (struct dm){ sizeof q, DM_VIDEO, 0 };
    dsp_send(&q.m);                     /* die Seiten gehoeren wieder uns allein */
    dsp_flush();
    for (i = 0; i < NVID; i++)
        n += vids[i].used;
    if (!n)
        gui_idle = 0;
}
