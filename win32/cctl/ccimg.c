/* SPDX-License-Identifier: GPL-2.0-or-later */
/* COMCTL32.DLL - Bilderlisten (win32/cctl/cc.h). Ein HIMAGELIST zeigt auf
   struct il: Farbbild und Maske (1 = durchsichtig) nebeneinander */
#include "cc.h"

#define IL_SIG 0x4C49
struct il {
    UINT sig;
    int cx, cy, n, cap, grow;
    COLORREF bk;
    HBITMAP c, m;
    int ov[5];                          /* INDEXTOOVERLAYMASK 1-4         */
};
#define IL(h) ((struct il *)(h))
static int ok(HIMAGELIST h) { return h && IL(h)->sig == IL_SIG; }
#define ROP_MASK 0x00E20746UL           /* DSPDxax                        */

struct two { HDC a, b; HGDIOBJ oa, ob; };
static void open2(struct two *t, HBITMAP a, HBITMAP b)
{
    t->a = CreateCompatibleDC(0);
    t->b = CreateCompatibleDC(0);
    t->oa = SelectObject(t->a, a);
    t->ob = b ? SelectObject(t->b, b) : 0;
}
static void close2(struct two *t)
{
    SelectObject(t->a, t->oa);
    if (t->ob)
        SelectObject(t->b, t->ob);
    DeleteDC(t->a);
    DeleteDC(t->b);
}
static HBITMAP color(int w, int h)
{
    HDC dc = GetDC(0);
    HBITMAP b = CreateCompatibleBitmap(dc, w, h);
    ReleaseDC(0, dc);
    return b;
}
/* Platz fuer n Bilder */
static BOOL room(struct il *d, int n)
{
    HBITMAP c, m = 0;
    struct two t;
    int cap;
    if (n <= d->cap)
        return TRUE;
    cap = n + d->grow;
    if ((c = color(cap * d->cx, d->cy)) == 0)
        return FALSE;
    if (d->m && (m = CreateBitmap(cap * d->cx, d->cy, 1, 1, 0)) == 0) {
        DeleteObject(c);
        return FALSE;
    }
    if (d->n) {
        open2(&t, d->c, c);
        BitBlt(t.b, 0, 0, d->n * d->cx, d->cy, t.a, 0, 0, SRCCOPY);
        close2(&t);
        if (m) {
            open2(&t, d->m, m);
            BitBlt(t.b, 0, 0, d->n * d->cx, d->cy, t.a, 0, 0, SRCCOPY);
            close2(&t);
        }
    }
    DeleteObject(d->c);
    if (m) {
        DeleteObject(d->m);
        d->m = m;
    }
    d->c = c;
    d->cap = cap;
    return TRUE;
}
CC HIMAGELIST WINAPI ImageList_Create(int cx, int cy, UINT fl, int n, int grow)
{
    struct il *d;
    if (cx <= 0 || cy <= 0 || (d = cc_alloc(sizeof(*d))) == 0)
        return 0;
    d->sig = IL_SIG;
    d->cx = cx;
    d->cy = cy;
    d->grow = grow > 0 ? grow : 4;
    d->bk = CLR_NONE;
    d->cap = n > 0 ? n : 1;
    d->c = color(d->cap * cx, cy);
    if (fl & ILC_MASK)
        d->m = CreateBitmap(d->cap * cx, cy, 1, 1, 0);
    if (!d->c || ((fl & ILC_MASK) && !d->m)) {
        if (d->c)
            DeleteObject(d->c);
        cc_free(d);
        return 0;
    }
    return (HIMAGELIST)d;
}
CC BOOL WINAPI ImageList_Destroy(HIMAGELIST h)
{
    if (!ok(h))
        return FALSE;
    DeleteObject(IL(h)->c);
    if (IL(h)->m)
        DeleteObject(IL(h)->m);
    IL(h)->sig = 0;
    cc_free(h);
    return TRUE;
}
CC int WINAPI ImageList_GetImageCount(HIMAGELIST h) { return ok(h) ? IL(h)->n : 0; }
CC BOOL WINAPI ImageList_SetImageCount(HIMAGELIST h, UINT n)
{
    if (!ok(h) || !room(IL(h), n))
        return FALSE;
    IL(h)->n = n;
    return TRUE;
}
/* Farbbild samt Maske auf Platz i; mask 0: alles deckend */
static void put(struct il *d, int i, HBITMAP c, HBITMAP m, int w)
{
    struct two t;
    open2(&t, c, d->c);
    BitBlt(t.b, i * d->cx, 0, w, d->cy, t.a, 0, 0, SRCCOPY);
    close2(&t);
    if (!d->m)
        return;
    if (!m) {
        open2(&t, d->m, 0);
        PatBlt(t.a, i * d->cx, 0, w, d->cy, BLACKNESS);
        close2(&t);
        return;
    }
    open2(&t, m, d->m);
    BitBlt(t.b, i * d->cx, 0, w, d->cy, t.a, 0, 0, SRCCOPY);
    close2(&t);
    open2(&t, d->m, d->c);              /* durchsichtig = schwarz         */
    SetTextColor(t.b, RGB(255, 255, 255));
    SetBkColor(t.b, 0);
    BitBlt(t.b, i * d->cx, 0, w, d->cy, t.a, i * d->cx, 0, SRCAND);
    close2(&t);
}
CC int WINAPI ImageList_Add(HIMAGELIST h, HBITMAP c, HBITMAP m)
{
    struct il *d = IL(h);
    BITMAP b;
    int n, i;
    if (!ok(h) || !GetObjectA(c, sizeof(b), &b) || (n = b.bmWidth / d->cx) == 0 || !room(d, d->n + n))
        return -1;
    i = d->n;
    d->n += n;
    put(d, i, c, m, n * d->cx);
    return i;
}
CC int WINAPI ImageList_AddMasked(HIMAGELIST h, HBITMAP c, COLORREF k)
{
    BITMAP b;
    HBITMAP m;
    struct two t;
    int i;
    if (!ok(h) || !GetObjectA(c, sizeof(b), &b))
        return -1;
    m = CreateBitmap(b.bmWidth, b.bmHeight, 1, 1, 0);
    open2(&t, c, m);
    SetBkColor(t.a, k == CLR_DEFAULT ? GetPixel(t.a, 0, 0) : k);
    BitBlt(t.b, 0, 0, b.bmWidth, b.bmHeight, t.a, 0, 0, SRCCOPY);
    close2(&t);
    i = ImageList_Add(h, c, m);
    DeleteObject(m);
    return i;
}
CC BOOL WINAPI ImageList_Replace(HIMAGELIST h, int i, HBITMAP c, HBITMAP m)
{
    if (!ok(h) || i < 0 || i >= IL(h)->n)
        return FALSE;
    put(IL(h), i, c, m, IL(h)->cx);
    return TRUE;
}
/* Symbol: einmal auf Schwarz, einmal auf Weiss gezeichnet - wo sich beides
   unterscheidet, ist es durchsichtig */
CC int WINAPI ImageList_ReplaceIcon(HIMAGELIST h, int i, HICON ic)
{
    struct il *d = IL(h);
    HBITMAP a, m;
    struct two t;
    if (!ok(h) || !ic || i >= d->n)
        return -1;
    if (i < 0) {
        if (!room(d, d->n + 1))
            return -1;
        i = d->n++;
    }
    a = color(d->cx, d->cy);
    m = CreateBitmap(d->cx, d->cy, 1, 1, 0);
    open2(&t, a, m);
    PatBlt(t.a, 0, 0, d->cx, d->cy, WHITENESS);
    DrawIconEx(t.a, 0, 0, ic, d->cx, d->cy, 0, 0, DI_MASK);
    SetBkColor(t.a, RGB(255, 255, 255));
    BitBlt(t.b, 0, 0, d->cx, d->cy, t.a, 0, 0, SRCCOPY);
    PatBlt(t.a, 0, 0, d->cx, d->cy, BLACKNESS);
    DrawIconEx(t.a, 0, 0, ic, d->cx, d->cy, 0, 0, DI_NORMAL);
    close2(&t);
    put(d, i, a, m, d->cx);
    DeleteObject(a);
    DeleteObject(m);
    return i;
}
CC int WINAPI ImageList_AddIcon(HIMAGELIST h, HICON i) { return ImageList_ReplaceIcon(h, -1, i); }
CC BOOL WINAPI ImageList_Remove(HIMAGELIST h, int i)
{
    struct il *d = IL(h);
    struct two t;
    int k, z;
    if (!ok(h) || i < -1 || i >= d->n)
        return FALSE;
    if (i == -1) {
        d->n = 0;
        return TRUE;
    }
    for (z = 0; z < (d->m ? 2 : 1); z++) {
        open2(&t, z ? d->m : d->c, 0);
        for (k = i + 1; k < d->n; k++)
            BitBlt(t.a, (k - 1) * d->cx, 0, d->cx, d->cy, t.a, k * d->cx, 0, SRCCOPY);
        close2(&t);
    }
    d->n--;
    return TRUE;
}
CC COLORREF WINAPI ImageList_SetBkColor(HIMAGELIST h, COLORREF c)
{
    COLORREF o;
    if (!ok(h))
        return CLR_NONE;
    o = IL(h)->bk;
    IL(h)->bk = c;
    return o;
}
CC COLORREF WINAPI ImageList_GetBkColor(HIMAGELIST h) { return ok(h) ? IL(h)->bk : CLR_NONE; }
CC BOOL WINAPI ImageList_SetOverlayImage(HIMAGELIST h, int i, int k)
{
    if (!ok(h) || k < 1 || k > 4)
        return FALSE;
    IL(h)->ov[k] = i + 1;
    return TRUE;
}
CC BOOL WINAPI ImageList_GetIconSize(HIMAGELIST h, int *x, int *y)
{
    if (!ok(h))
        return FALSE;
    if (x) *x = IL(h)->cx;
    if (y) *y = IL(h)->cy;
    return TRUE;
}
CC BOOL WINAPI ImageList_SetIconSize(HIMAGELIST h, int x, int y)
{
    struct il *d = IL(h);
    HBITMAP c, m = 0;
    if (!ok(h) || x <= 0 || y <= 0 || (c = color(d->cap * x, y)) == 0)
        return FALSE;
    if (d->m)
        m = CreateBitmap(d->cap * x, y, 1, 1, 0);
    DeleteObject(d->c);
    if (d->m)
        DeleteObject(d->m);
    d->c = c;
    d->m = m;
    d->cx = x;
    d->cy = y;
    d->n = 0;
    return TRUE;
}
CC BOOL WINAPI ImageList_GetImageInfo(HIMAGELIST h, int i, IMAGEINFO *p)
{
    if (!ok(h) || !p || i < 0 || i >= IL(h)->n)
        return FALSE;
    cc_zero(p, sizeof(*p));
    p->hbmImage = IL(h)->c;
    p->hbmMask = IL(h)->m;
    SetRect(&p->rcImage, i * IL(h)->cx, 0, (i + 1) * IL(h)->cx, IL(h)->cy);
    return TRUE;
}
/* Maske mit den Farben null und eins (Bit 0 / 1) ueber rop auf dc */
static void mono(HDC dc, int x, int y, int w, int hh, HDC src, int sx, int sy, COLORREF c0, COLORREF c1, DWORD rop)
{
    COLORREF t = SetTextColor(dc, c0), b = SetBkColor(dc, c1);
    BitBlt(dc, x, y, w, hh, src, sx, sy, rop);
    SetTextColor(dc, t);
    SetBkColor(dc, b);
}
#define WEISS RGB(255, 255, 255)
CC BOOL WINAPI ImageList_DrawIndirect(IMAGELISTDRAWPARAMS *p)
{
    struct il *d = IL(p->himl);
    struct two t;
    int x = p->x, y = p->y, w, hh, sx, sy = p->yBitmap, i = p->i, st = p->fStyle, k;
    COLORREF bk = p->rgbBk;
    HBRUSH b;
    RECT r;
    if (!ok(p->himl) || i < 0 || i >= d->n)
        return FALSE;
    w = p->cx ? p->cx : d->cx - p->xBitmap;
    hh = p->cy ? p->cy : d->cy - sy;
    sx = i * d->cx + p->xBitmap;
    if (bk == CLR_DEFAULT)
        bk = d->bk;
    open2(&t, d->c, d->m ? d->m : 0);
    if (st & ILD_MASK) {
        if (d->m)
            mono(p->hdcDst, x, y, w, hh, t.b, sx, sy, 0, WEISS, bk == CLR_NONE ? SRCAND : SRCCOPY);
    } else if (!d->m)
        BitBlt(p->hdcDst, x, y, w, hh, t.a, sx, sy, SRCCOPY);
    else {
        if (bk != CLR_NONE && !(st & ILD_TRANSPARENT)) {
            b = CreateSolidBrush(bk);
            SetRect(&r, x, y, x + w, y + hh);
            FillRect(p->hdcDst, &r, b);
            DeleteObject(b);
        }
        mono(p->hdcDst, x, y, w, hh, t.b, sx, sy, 0, WEISS, SRCAND);
        BitBlt(p->hdcDst, x, y, w, hh, t.a, sx, sy, SRCPAINT);
        if (st & (ILD_BLEND25 | ILD_BLEND50)) {
            /* jeder zweite Punkt des Bildes in der Mischfarbe */
            static const WORD ras[8] = { 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA };
            HBITMAP bm = CreateBitmap(8, 8, 1, 1, ras), n = CreateBitmap(w, hh, 1, 1, 0);
            HBRUSH q = CreatePatternBrush(bm);
            HDC z = CreateCompatibleDC(0);
            HGDIOBJ o = SelectObject(z, n), oq = SelectObject(z, q);
            COLORREF f = p->rgbFg == CLR_DEFAULT ? GetSysColor(COLOR_HIGHLIGHT) :
                         p->rgbFg == CLR_NONE ? GetSysColor(COLOR_BTNFACE) : p->rgbFg;
            PatBlt(z, 0, 0, w, hh, PATCOPY);
            BitBlt(z, 0, 0, w, hh, t.b, sx, sy, 0x00220326UL);  /* DSna   */
            b = CreateSolidBrush(f);
            oq = SelectObject(z, oq);
            q = SelectObject(p->hdcDst, b);
            mono(p->hdcDst, x, y, w, hh, z, 0, 0, 0, WEISS, ROP_MASK);
            SelectObject(p->hdcDst, q);
            DeleteObject(b);
            DeleteObject(oq);
            DeleteObject(bm);
            SelectObject(z, o);
            DeleteObject(n);
            DeleteDC(z);
        }
    }
    close2(&t);
    k = (st & ILD_OVERLAYMASK) >> 8;
    if (k >= 1 && k <= 4 && d->ov[k]) {
        IMAGELISTDRAWPARAMS q = *p;
        q.i = d->ov[k] - 1;
        q.fStyle = ILD_TRANSPARENT;
        ImageList_DrawIndirect(&q);
    }
    return TRUE;
}
CC BOOL WINAPI ImageList_DrawEx(HIMAGELIST h, int i, HDC dc, int x, int y, int cx, int cy,
                                COLORREF bk, COLORREF fg, UINT st)
{
    IMAGELISTDRAWPARAMS p;
    cc_zero(&p, sizeof(p));
    p.cbSize = sizeof(p);
    p.himl = h;
    p.i = i;
    p.hdcDst = dc;
    p.x = x;
    p.y = y;
    p.cx = cx;
    p.cy = cy;
    p.rgbBk = bk;
    p.rgbFg = fg;
    p.fStyle = st;
    return ImageList_DrawIndirect(&p);
}
CC BOOL WINAPI ImageList_Draw(HIMAGELIST h, int i, HDC dc, int x, int y, UINT st)
{
    return ImageList_DrawEx(h, i, dc, x, y, 0, 0, CLR_DEFAULT, CLR_DEFAULT, st);
}
CC HIMAGELIST WINAPI ImageList_LoadImageA(HINSTANCE inst, LPCSTR n, int cx, int grow, COLORREF k, UINT typ, UINT fl)
{
    HBITMAP b = (HBITMAP)LoadImageA(inst, n, typ, 0, 0, fl);
    BITMAP m;
    HIMAGELIST h = 0;
    if (!b)
        return 0;
    if (typ == IMAGE_BITMAP && GetObjectA(b, sizeof(m), &m)) {
        if (!cx)
            cx = m.bmHeight;
        h = ImageList_Create(cx, m.bmHeight, k == CLR_NONE ? 0 : ILC_MASK, m.bmWidth / cx, grow);
        if (h && k == CLR_NONE)
            ImageList_Add(h, b, 0);
        else if (h)
            ImageList_AddMasked(h, b, k);
    }
    DeleteObject(b);
    return h;
}
CC HIMAGELIST WINAPI ImageList_Merge(HIMAGELIST a, int i, HIMAGELIST b, int k, int dx, int dy)
{
    int ax, ay, bx, by, z;
    HIMAGELIST n;
    struct two t;
    if (!ImageList_GetIconSize(a, &ax, &ay) || !ImageList_GetIconSize(b, &bx, &by))
        return 0;
    if (bx + dx > ax) ax = bx + dx;
    if (by + dy > ay) ay = by + dy;
    if ((n = ImageList_Create(ax, ay, ILC_MASK, 1, 1)) == 0)
        return 0;
    IL(n)->n = 1;
    open2(&t, IL(n)->c, IL(n)->m);
    PatBlt(t.a, 0, 0, ax, ay, BLACKNESS);
    PatBlt(t.b, 0, 0, ax, ay, WHITENESS);
    for (z = 0; z < 2; z++) {
        HIMAGELIST s = z ? b : a;
        int x = z ? dx : 0, y = z ? dy : 0, j = z ? k : i;
        struct two q;
        ImageList_Draw(s, j, t.a, x, y, ILD_TRANSPARENT);
        if (IL(s)->m) {
            open2(&q, IL(s)->m, 0);
            BitBlt(t.b, x, y, IL(s)->cx, IL(s)->cy, q.a, j * IL(s)->cx, 0, SRCAND);
            close2(&q);
        } else
            PatBlt(t.b, x, y, IL(s)->cx, IL(s)->cy, BLACKNESS);
    }
    close2(&t);
    return n;
}
CC HICON WINAPI ImageList_GetIcon(HIMAGELIST h, int i, UINT st)
{
    /* CreateIcon nimmt geraeteabhaengige Bits: einfarbig genuegt nicht,
       daher Schwarzweiss aus Maske und Helligkeit - nur Notbehelf */
    struct il *d = IL(h);
    HBITMAP a, x;
    HICON r;
    u8 *p, *q;
    int n;
    struct two t;
    (void)st;
    if (!ok(h) || i < 0 || i >= d->n)
        return 0;
    n = (d->cx + 15) / 16 * 2 * d->cy;
    if ((p = cc_alloc(2 * n)) == 0)
        return 0;
    q = p + n;
    a = CreateBitmap(d->cx, d->cy, 1, 1, 0);
    x = CreateBitmap(d->cx, d->cy, 1, 1, 0);
    open2(&t, a, x);
    PatBlt(t.a, 0, 0, d->cx, d->cy, WHITENESS);
    ImageList_Draw(h, i, t.a, 0, 0, ILD_MASK);
    PatBlt(t.b, 0, 0, d->cx, d->cy, BLACKNESS);
    ImageList_Draw(h, i, t.b, 0, 0, ILD_TRANSPARENT);
    close2(&t);
    GetBitmapBits(a, n, p);
    GetBitmapBits(x, n, q);
    r = CreateIcon(cc_inst, d->cx, d->cy, 1, 1, p, q);
    DeleteObject(a);
    DeleteObject(x);
    cc_free(p);
    return r;
}

/* ---- Ziehen: das Bild folgt dem Zeiger, der Grund wird gesichert ----------------------------------- */
static struct { HIMAGELIST il; int i, hx, hy, x, y, an; HWND w; HBITMAP s; } dr;
static void dr_swap(int zeigen)
{
    HWND w = dr.w ? dr.w : GetDesktopWindow();
    HDC dc;
    struct two t;
    int cx, cy, x = dr.x - dr.hx, y = dr.y - dr.hy;
    if (!dr.il || !dr.s)
        return;
    ImageList_GetIconSize(dr.il, &cx, &cy);
    dc = GetWindowDC(w);
    open2(&t, dr.s, 0);
    if (zeigen) {
        BitBlt(t.a, 0, 0, cx, cy, dc, x, y, SRCCOPY);
        ImageList_Draw(dr.il, dr.i, dc, x, y, ILD_TRANSPARENT);
    } else
        BitBlt(dc, x, y, cx, cy, t.a, 0, 0, SRCCOPY);
    close2(&t);
    ReleaseDC(w, dc);
}
CC BOOL WINAPI ImageList_BeginDrag(HIMAGELIST h, int i, int hx, int hy)
{
    if (!ok(h) || dr.il)
        return FALSE;
    dr.il = h;
    dr.i = i;
    dr.hx = hx;
    dr.hy = hy;
    dr.s = color(IL(h)->cx, IL(h)->cy);
    dr.an = 0;
    return TRUE;
}
CC BOOL WINAPI ImageList_DragShowNolock(BOOL an)
{
    if (!dr.il || !dr.an == !an)
        return FALSE;
    dr.an = an;
    dr_swap(an);
    return TRUE;
}
CC void WINAPI ImageList_EndDrag(void)
{
    ImageList_DragShowNolock(FALSE);
    if (dr.s)
        DeleteObject(dr.s);
    dr.il = 0;
    dr.s = 0;
}
CC BOOL WINAPI ImageList_DragEnter(HWND w, int x, int y)
{
    dr.w = w;
    dr.x = x;
    dr.y = y;
    return ImageList_DragShowNolock(TRUE);
}
CC BOOL WINAPI ImageList_DragLeave(HWND w)
{
    (void)w;
    return ImageList_DragShowNolock(FALSE);
}
CC BOOL WINAPI ImageList_DragMove(int x, int y)
{
    if (dr.an)
        dr_swap(0);
    dr.x = x;
    dr.y = y;
    if (dr.an)
        dr_swap(1);
    return TRUE;
}
CC BOOL WINAPI ImageList_SetDragCursorImage(HIMAGELIST h, int i, int hx, int hy)
{
    (void)h; (void)i; (void)hx; (void)hy;
    return dr.il != 0;
}
CC HIMAGELIST WINAPI ImageList_GetDragImage(POINT *p, POINT *q)
{
    if (p) p->x = dr.x, p->y = dr.y;
    if (q) q->x = dr.hx, q->y = dr.hy;
    return dr.il;
}
/* Liste in einen OLE-Strom schreiben und daraus lesen: gibt es hier nicht */
CC HIMAGELIST WINAPI ImageList_Read(void *stm) { (void)stm; return 0; }
CC BOOL WINAPI ImageList_Write(HIMAGELIST h, void *stm) { (void)h; (void)stm; return FALSE; }
