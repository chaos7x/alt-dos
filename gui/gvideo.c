/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Filme eigener Programme zeichnen (6.10, docs/MEDIEN.md
 * "Bild in der Oberflaeche"; Kunde apps/guivid.c).
 *
 * Das Programm dekodiert in Segmente, die beide sehen, und sagt nur noch,
 * welches Bild an der Reihe ist (GQ_VIDEO, ohne Antwort). Gezeichnet wird
 * hier, in der Hauptschleife, mit demselben Weg wie AVI (gdi_video) - auch
 * wenn das Programm gerade woanders wartet.
 *
 * Modell large mit -zc -zt0 -zdp (nichts in DGROUP).
 */
#include "gui.h"
#include "../include/guiproto.h"

BOOL  API IsWindow(HWND h);
BOOL  API IsWindowVisible(HWND h);
HDC   API GetDC(HWND h);
short API ReleaseDC(HWND h, HDC dc);

BYTE __far gv_any;                      /* ein Bild wartet                */
struct gv {
    WORD used, task, need, cur;
    WORD rows;                          /* Zeiger je Bild und Zeile, 0 unten */
    struct gnvideo v;
};
static WORD __far gv_sel;
#define V(i) ((struct gv FAR *)MKFP(gv_sel, (i) * sizeof(struct gv)))

/* Farbwuerfel als DIB-Kopf: 8 Bit, 216 Farben */
static BYTE __far cube[40 + 256 * 4];
static const BYTE FAR *cube_bi(void)
{
    WORD i;
    BYTE FAR *q = cube + 40;
    if (cube[0])
        return cube;
    for (i = 0; i < 216; i++, q += 4) {
        q[0] = (BYTE)(i % 6 * 51);
        q[1] = (BYTE)(i / 6 % 6 * 51);
        q[2] = (BYTE)(i / 36 * 51);
    }
    cube[4] = 1; cube[8] = 1;           /* 1 x 1                          */
    cube[12] = 1; cube[14] = 8;
    cube[33] = 1;                       /* 256 Farben                     */
    cube[0] = 40;
    return cube;
}
/* eigene Farben des Programms (GVF_PAL) als DIB-Kopf; die Zuordnung zum
   Bildschirm merkt sich gdi_dibhdr, solange sie gleich bleiben */
static BYTE __far own[40 + 256 * 4];
static const BYTE FAR *own_bi(struct gv FAR *g)
{
    own[0] = 40;
    own[4] = own[8] = own[12] = 1;
    own[14] = (BYTE)g->v.fmt;
    fmemcpy(own + 40, MKFP(g->v.sel[0], g->v.pal), 4 << g->v.fmt);
    return own;
}
static WORD lim(WORD sel);              /* LSL: Grenze, 0 = ungueltig     */
#pragma aux lim = 0x0F 0x03 0xC3 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];

static void done(struct gv FAR *g, WORD i)
{
    WORD s = px_ssel(g->task);
    if (s)
        *(WORD FAR *)MKFP(s, GN_VIDEO + i * 2) = 0;
}
static void drop(WORD i)
{
    struct gv FAR *g = V(i);
    WORD b, s;
    g->used = g->need = 0;
    for (b = 0; b < g->v.nbuf; b++)
        for (s = 0; s < g->v.nseg; s++)
            if (g->v.sel[b * g->v.nseg + s])
                seg_del(g->v.sel[b * g->v.nseg + s]);
    if (g->rows)
        seg_del(g->rows);
    g->rows = 0;
}
static int draw(struct gv FAR *g, HDC dc, WORD ya, WORD yb)
{
    RECT r;
    WORD h = g->v.h;
    r.left = g->v.x;
    r.top = g->v.y;
    r.right = g->v.cx;
    r.bottom = g->v.cy;
    if (g->v.flags & GVF_PAL) {
        if (yb - ya != h) {             /* nur ein Streifen               */
            short a = (short)((DWORD)ya * (WORD)r.bottom / h);
            r.bottom = (short)((DWORD)yb * (WORD)r.bottom / h) - a;
            r.top += a;
        }
        return gdi_video(dc, &r, g->v.w, yb - ya,
                         (BYTE FAR * FAR *)MKFP(g->rows, (h - yb) * 4), own_bi(g));
    }
    if (g->v.id != gdi_vfmt())          /* Bildschirm umgestellt: das Programm
                                           fragt beim naechsten WM_PAINT  */
        return 0;
    return gdi_video(dc, &r, g->v.w, g->v.h,
                     (BYTE FAR * FAR *)MKFP(g->rows, g->cur * g->v.h * 4),
                     g->v.fmt == 8 ? cube_bi() : 0);
}

/* Zeiger auf die Zeilen aufstellen; was das Programm nennt, wird geprueft:
   ein Zugriff daneben traefe die Oberflaeche */
static WORD open(struct gnvideo FAR *p, int t)
{
    struct gv FAR *g;
    BYTE FAR * FAR *r;
    WORD i, b, s, y, n, k, sel;
    if (!gv_sel) {
        gv_sel = seg_new(GV_MAX * sizeof(struct gv));
        if (!gv_sel)
            return 0;
        fmemset(MKFP(gv_sel, 0), 0, GV_MAX * sizeof(struct gv));
    }
    if (p->flags & GVF_PAL) {
        if ((p->fmt != 1 && p->fmt != 4 && p->fmt != 8) || p->nbuf != 1 || p->nseg != 1 ||
            (DWORD)p->pal + (4 << p->fmt) > 0x10000UL || !p->sel[0] ||
            lim(p->sel[0]) < p->pal + (4 << p->fmt) - 1 || p->pitch < (p->w * p->fmt + 7) >> 3)
            return 0;
    } else if ((DWORD)p->w * ((p->fmt + 7) >> 3) > p->pitch)
        return 0;
    if (!p->w || !p->h || p->w > 4096 || p->h > 2048 || !p->nbuf || p->nbuf > GV_NBUF ||
        !p->nseg || p->nseg > GV_NSEG || p->nseg * p->nbuf > GV_NSEL || !p->rps || !IsWindow(p->hwnd) ||
        (DWORD)p->rps * p->nseg < p->h || (DWORD)p->rps * p->pitch > 0xFFFFUL ||
        (DWORD)p->nbuf * p->h > 0x3FFFUL)
        return 0;
    for (i = 0; i < GV_MAX && V(i)->used; i++)
        ;
    if (i == GV_MAX)
        return 0;
    g = V(i);
    fmemset(g, 0, sizeof(*g));
    g->rows = seg_new(p->nbuf * p->h * 4);
    if (!g->rows)
        return 0;
    r = (BYTE FAR * FAR *)MKFP(g->rows, 0);
    for (b = 0; b < p->nbuf; b++)
        for (s = y = 0; y < p->h; s++) {
            n = p->h - y < p->rps ? p->h - y : p->rps;
            sel = p->sel[b * p->nseg + s];
            if (!sel || lim(sel) < n * p->pitch - 1) {
                seg_del(g->rows);
                g->rows = 0;
                return 0;
            }
            for (n += y, k = 0; y < n; y++, k += p->pitch)
                r[(b + 1) * p->h - 1 - y] = MKFP(sel, k);
        }
    g->v = *p;
    g->v.slot = i + 1;
    g->task = t;
    g->used = 1;
    return i + 1;
}

WORD API GnVideo(WORD op, struct gnvideo FAR *p)
{
    struct gv FAR *g = 0;
    WORD i;
    int t = cur_task;
    if (!p || p->size < sizeof(struct gnvideo))
        return 0;
    if (op == GV_FORMAT) {
        p->id = gdi_vfmt();
        p->fmt = (p->id & 7) == 4 ? 32 : p->id == 0x12 ? 15 : p->id == 2 ? 16 : 8;
        return 1;
    }
    if (op == GV_OPEN) {
        if ((i = open(p, t)) == 0)      /* was mitkam, gehoert uns schon  */
            for (i = 0; i < GV_NSEL; i++)
                if (p->sel[i])
                    seg_del(p->sel[i]);
        return p->slot = i < GV_NSEL ? i : 0;
    }
    i = p->slot - 1;
    if (i < GV_MAX && gv_sel)
        g = V(i);
    if (!g || !g->used || g->task != t)
        return 0;
    switch (op) {
    case GV_RECT:
        g->v.x = p->x; g->v.y = p->y; g->v.cx = p->cx; g->v.cy = p->cy;
        return 1;
    case GV_PAINT:
        return draw(g, p->hdc, 0, g->v.h);
    case GV_DRAW:
        if (p->ya < p->yb && p->yb <= g->v.h && IsWindow(g->v.hwnd) &&
            IsWindowVisible(g->v.hwnd) && (p->hdc = GetDC(g->v.hwnd)) != 0) {
            i = draw(g, p->hdc, p->ya, p->yb);
            ReleaseDC(g->v.hwnd, p->hdc);
            return i;
        }
        return 0;
    case GV_CLOSE:
        drop(i);
        done(g, i);
        return 1;
    }
    return 0;
}

/* aus der Schlange (gsrv.c): nur merken, das neueste gilt */
void gv_show(int t, WORD data)
{
    WORD i = (data & 0xFF) - 1, b = data >> 8;
    struct gv FAR *g;
    if (!gv_sel || i >= GV_MAX)
        return;
    g = V(i);
    if (!g->used || g->task != t || b >= g->v.nbuf)
        return;
    g->cur = b;
    g->need = 1;
    gv_any = 1;
}
void gv_pump(void)
{
    WORD i;
    HDC dc;
    struct gv FAR *g;
    gv_any = 0;
    for (i = 0; i < GV_MAX; i++) {
        g = V(i);
        if (!g->used || !g->need)
            continue;
        g->need = 0;
        if (IsWindow(g->v.hwnd) && IsWindowVisible(g->v.hwnd) && (dc = GetDC(g->v.hwnd)) != 0) {
            draw(g, dc, 0, g->v.h);
            ReleaseDC(g->v.hwnd, dc);
        }
        done(g, i);
    }
}
void gv_reap(int t)
{
    WORD i;
    for (i = 0; gv_sel && i < GV_MAX; i++)
        if (V(i)->used && V(i)->task == t)
            drop(i);
}
