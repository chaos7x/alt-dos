/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * guivid.c - Filme in Programmen der Oberflaeche (atgui.h "Filme", Server
 * gui/gvideo.c, docs/MEDIEN.md)
 */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "atgui.h"
#include "../include/guiproto.h"
#include "../build/guinat.h"
#include "atguiint.h"

#define PEND(s) (*(volatile WORD __far *)FP(GN_VIDEO + ((s) - 1) * 2))

static struct gnvideo __far *req(WORD op, WORD *o)
{
    WORD i;
    CALL(GnVideo);
    gw(op);
    *o = gbuf(sizeof(struct gnvideo));
    for (i = 0; i < sizeof(struct gnvideo); i++)
        FP(*o)[i] = 0;
    ((struct gnvideo __far *)FP(*o))->size = sizeof(struct gnvideo);
    return (struct gnvideo __far *)FP(*o);
}

WORD GuiVideoFormat(WORD *id)
{
    WORD o;
    struct gnvideo __far *p = req(GV_FORMAT, &o);
    if (!RW())
        return 0;
    if (id)
        *id = p->id;
    return p->fmt;
}
BOOL GuiVideoOpen(GUIVIDEO *v, HWND h, WORD w, WORD hh, WORD fmt, WORD pitch,
                  WORD rps, WORD nseg, WORD nbuf, const WORD *sel, WORD stride)
{
    WORD o, b, s, id;
    struct gnvideo __far *p;
    v->slot = v->skipped = 0;
    if (GuiVideoFormat(&id) != fmt || nseg > GV_NSEG || nbuf > GV_NBUF ||
        nseg * nbuf > GV_NSEL)
        return 0;
    p = req(GV_OPEN, &o);
    p->hwnd = h;
    p->w = w; p->h = hh;
    p->fmt = fmt;
    p->id = id;
    p->pitch = pitch;
    p->rps = rps; p->nseg = nseg; p->nbuf = nbuf;
    for (b = 0; b < nbuf; b++)
        for (s = 0; s < nseg; s++) {
            /* scheitert eins, lehnt die Oberflaeche ab; was sie schon hat,
               gibt sie beim Ende frei */
            WORD r = DosGiveSeg(sel[b * stride + s], guii_pid);
            p->sel[b * nseg + s] = FAPI_FAILED(r) ? 0 : r;
        }
    v->id = id;
    v->slot = RW();
    if (v->slot)
        PEND(v->slot) = 0;
    return v->slot != 0;
}
/* ein Bild mit eigenen Farben (GVF_PAL): bpp 1, 4 oder 8, Zeilen ab 0 in
   sel, Farben (Blau, Gruen, Rot, 0) ab pal im selben Segment */
BOOL GuiVideoOpenPal(GUIVIDEO *v, HWND h, WORD w, WORD hh, WORD bpp, WORD pitch,
                     WORD sel, WORD pal)
{
    WORD o, r;
    struct gnvideo __far *p = req(GV_OPEN, &o);
    v->skipped = 0;
    p->hwnd = h;
    p->w = w; p->h = hh;
    p->fmt = bpp;
    p->pitch = pitch;
    p->rps = hh;
    p->nseg = p->nbuf = 1;
    p->flags = GVF_PAL;
    p->pal = pal;
    r = DosGiveSeg(sel, guii_pid);
    p->sel[0] = FAPI_FAILED(r) ? 0 : r;
    return (v->slot = RW()) != 0;
}
BOOL GuiVideoDraw(GUIVIDEO *v, WORD ya, WORD yb)
{
    WORD o;
    struct gnvideo __far *p;
    if (!v->slot)
        return 0;
    p = req(GV_DRAW, &o);
    p->slot = v->slot;
    p->ya = ya; p->yb = yb;
    return RW();
}
void GuiVideoRect(GUIVIDEO *v, short x, short y, short cx, short cy)
{
    WORD o;
    struct gnvideo __far *p;
    if (!v->slot)
        return;
    p = req(GV_RECT, &o);
    p->slot = v->slot;
    p->x = x; p->y = y; p->cx = cx; p->cy = cy;
    gcall();
}
void GuiVideoShow(GUIVIDEO *v, WORD buf)
{
    struct fapi_queue q;                /* eigene: andere Threads rufen gerade */
    WORD i, s = v->slot;                /* ein anderer Thread schliesst evtl. */
    if (!s)
        return;
    /* das vorige ist noch nicht gezeichnet: kurz warten, sonst auslassen */
    for (i = 0; PEND(s); i++) {
        if (i == 8) {
            v->skipped++;
            return;
        }
        DosSleep(10);
    }
    PEND(s) = 1;
    q.hq = guii_srv;
    q.request = (guii_px << 8) | GQ_VIDEO;
    q.len = 0;
    q.data = s | buf << 8;
    q.prty = 0;
    if (DosQueue(QUEUE_WRITE, &q, 0))
        PEND(s) = 0;
}
BOOL GuiVideoPaint(GUIVIDEO *v, HDC dc)
{
    WORD o;
    struct gnvideo __far *p;
    if (!v->slot)
        return 0;
    p = req(GV_PAINT, &o);
    p->slot = v->slot;
    p->hdc = dc;
    return RW();
}
void GuiVideoClose(GUIVIDEO *v)
{
    WORD o;
    if (!v->slot)
        return;
    req(GV_CLOSE, &o)->slot = v->slot;
    v->slot = 0;
    gcall();
}
