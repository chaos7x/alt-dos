/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - weitere Teile von USER, KERNEL, KEYBOARD und SHELL, die der
 * Programm-Manager aus Windows 3.1 braucht (docs/GUI-WIN16.md „Stand:
 * PROGMAN“): Fensterreihenfolge, Lage speichern, Schreibmarke (Caret),
 * Bildlauf, Haken, Windows beenden, Tastennamen, Laufwerksart. Eigener
 * Code nach dem Verhalten, das die Windows-3.1-SDK beschreibt.
 */
#include "gui.h"
#include "../include/guiproto.h"

/* HTASK ist wie unter Windows der Selektor der Task-Tabelle (TDB, th_out in
   thelp.c); innen rechnen wir mit Task + 1. Nimmt beides, 0 bleibt 0,
   Unbekanntes wird FFFFh */
WORD __far tdb_sel[NWT + 1];
WORD th_in(WORD h)
{
    WORD i;
    if (h <= NWT + 1)
        return h;
    for (i = 0; i <= NWT; i++)
        if (tdb_sel[i] && (tdb_sel[i] | 7) == (h | 7))
            return i + 1;
    return 0xFFFF;
}
short API GetClassName(HWND h, LPSTR s, short n);
int cls_is(HWND h, LPCSTR s)
{
    char c[16];
    return GetClassName(h, c, sizeof(c)) && !fstricmp(c, s);
}
WORD task_nr(WORD h)                    /* nur eine laufende Task, sonst 0 */
{
    h = th_in(h);
    return h && h <= NWT && wt[h - 1].used ? h : 0;
}

/* Task + 1 zum Fenster; GetWindowTask selbst: thelp.c */
WORD win_task(HWND h)
{
    struct wnd FAR *w = wptr(h);
    return w && w->task >= 0 ? w->task + 1 : 0;
}

/* Fenstertabelle vergroessern: Fenster, Texte und Fensterbytes stehen in
   drei Segmenten, die in Schritten wachsen (bis 6.6 fest 96 Fenster fuer
   alle Programme, danach fehlten Knoepfe). SEG_REALLOC laesst den
   Selektor stehen. ww_n steigt erst, wenn alle drei gross genug sind. */
#define WSTEP 32
static const char __far k_wfull[] = "Fenstertabelle voll ";
static WORD wg_seg(WORD s, WORD n, WORD sz)
{
    WORD b = n * sz;                    /* 256 * 256 = 0: 64 KB          */
    if (!s)
        return seg_new(b);
    return NK_FAILED(fapi_call(NK_SEGCTL, SEG_REALLOC, s, b)) ? 0 : s;
}
int w_grow(void)
{
    static BYTE said;
    WORD n = ww_n ? ww_n + WSTEP : 2 * WSTEP, s;
    if (n <= NWMAX && (s = wg_seg(SELOF(ww), n, sizeof(struct wnd))) != 0) {
        ww = MKFP(s, 0);
        if ((s = wg_seg(wx_sel, n, WXN - 16)) != 0) {
            wx_sel = s;
            if ((s = wg_seg(ltx_sel, n, LTXN)) != 0) {
                ltx_sel = s;            /* Merker langer Texte (w_text)  */
                fmemset(MKFP(s, ww_n * LTXN), 0, (n - ww_n) * LTXN);
                ww_n = n;
                return 1;
            }
        }
    }
    if (!said++)                        /* einmal melden: sonst fehlen   */
        glogfn(k_wfull, ww_n);          /* Fenster ohne jeden Hinweis    */
    return 0;
}
/* Fenstertexte bis 254 Zeichen stehen in einem gemeinsamen Segment,
   laengere je Fenster in einem eigenen (Selektor in den ersten zwei Bytes,
   Merker im letzten Byte des Platzes): Windows kennt keine Grenze, das
   Setup von Video Launch Pad zeigt 260 Zeichen in einem STATIC. Frueher hielt struct wnd zusaetzlich die ersten 63 Zeichen in
   DGROUP (PowerPoint 4 mit Symbolleisten braucht mehr als 64 Fenster) */
#define LTX(w)  ((char FAR *)MKFP(ltx_sel, (WORD)((w) - ww) * LTXN))
void w_settext(struct wnd FAR *w, LPCSTR s)
{
    char FAR *t;
    WORD n, old = 0, h;
    if (!s)
        s = "";
    if (!ltx_sel)
        return;
    t = LTX(w);
    if (t[LTXN - 1])
        old = *(WORD FAR *)t;           /* erst am Ende frei: s zeigt    */
    n = fstrlen(s);                     /* vielleicht hinein             */
    if (n >= LTXN - 1 && n < 0x8000U && (h = seg_new(n + 1)) != 0) {
        fmemcpy(MKFP(h, 0), s, n + 1);
        *(WORD FAR *)t = h;
        t[LTXN - 1] = 1;
    } else {
        fstrncpy(t, s, LTXN - 1);
        t[LTXN - 1] = 0;
    }
    if (old)
        seg_del(old);
}
LPCSTR w_text(struct wnd FAR *w)
{
    char FAR *t;
    if (!ltx_sel)
        return "";
    t = LTX(w);
    return t[LTXN - 1] ? (LPCSTR)MKFP(*(WORD FAR *)t, 0) : (LPCSTR)t;
}

/* Klassentabelle (user.c) von n auf n + CSTEP Klassen zu sz Byte; der
   Selektor bleibt. Neue Zahl oder 0 */
#define CSTEP  32
#define CLSMAX CLS_MAX                  /* gui.h, auch fuer about.c     */
short cl_grow(WORD s, short n, WORD sz)
{
    if (n + CSTEP > CLSMAX || !wg_seg(s, n + CSTEP, sz))
        return 0;
    fmemset(MKFP(s, n * sz), 0, CSTEP * sz);
    return n + CSTEP;
}

#pragma aux sel_lim = "xor ax, ax" "lsl ax, bx" __parm [__bx] __value [__ax];
unsigned sel_lim(unsigned sel);         /* 0 = nicht lesbar              */
/* lpszMenuName einer neuen Klasse: Windows kopiert den Namen schon bei
   RegisterClass. Visual C++ 1.5 baut ihn auf dem Stapel - bis zum
   CreateWindow stand dort etwas anderes, das Fenster hatte kein Menue */
LPCSTR cls_menu(LPCSTR src, LPSTR dst, WORD n)
{
    WORD i, lim;
    if (!SELOF(src) || !(lim = sel_lim(SELOF(src))) || OFFOF(src) > lim)
        return src;
    for (i = 0; i < n && i <= lim - OFFOF(src); i++)
        if (!(dst[i] = src[i]))
            return dst;
    return src;                                 /* laenger: wie bisher   */
}

/* Darf ein Fenster die Systempalette im Vordergrund realisieren? Wie
   Windows nur im aktiven Programm (sonst nehmen sich zwei Programme die
   Plaetze in einer Endlosschleife aus WM_PALETTECHANGED gegenseitig weg:
   Excel und PowerPoint); ohne Fenster oder ohne aktives Programm ja */
HWND API GetActiveWindow(void);
WORD  win_task(HWND h);
short user_palfg(HWND h)
{
    WORD a = win_task(GetActiveWindow()), t = win_task(h);
    return !a || !t || a == t;
}

BOOL API MoveWindow(HWND h, short x, short y, short cx, short cy, BOOL rep);
BOOL API SetWindowPos(HWND h, HWND after, short x, short y, short cx, short cy, WORD f);
void API GetWindowRect(HWND h, LPRECT r);
void API ScreenToClient(HWND h, POINT FAR *p);
HDC  API GetDC(HWND h);
short API ReleaseDC(HWND h, HDC dc);
BOOL API PatBlt(HDC h, short x, short y, short w, short hh, DWORD rop);
BOOL API TextOut(HDC h, short x, short y, LPCSTR s, short n);
DWORD API SetTextColor(HDC h, DWORD c);
BOOL API IsIconic(HWND h);
BOOL API IsZoomed(HWND h);

#define WS_CHILD        0x40000000UL
#define WS_MINIMIZE     0x20000000UL
#define WS_MAXIMIZE     0x01000000UL

/* ---- Geschwisterliste der Kinder ------------------------------------
   Windows fuehrt Kinder in einer Liste: CreateWindow haengt hinten an,
   GW_CHILD ist das zuerst angelegte, GW_HWNDNEXT das danach (Win16-
   Vergleichstest R_USER, docs/WIN16-TEST.md). Gezeichnet wird weiter
   nach z (neuer oben, wie die Malreihenfolge von Windows bei Kindern
   ohne WS_CLIPSIBLINGS); SetWindowPos/BringWindowToTop stellen beides. */
static WORD zl_lo = 0x8000u, zl_hi = 0x8000u;
void zl_front(struct wnd FAR *w) { w->zl = --zl_lo; }
void zl_back(struct wnd FAR *w)  { w->zl = ++zl_hi; }
/* Zaehler laufen nie ueber: neu nummerieren, Reihenfolge bleibt */
void zl_pack(void)
{
    WORD last = 0, n = 0, best, i;
    if (zl_lo > 0x1000u && zl_hi < 0xFF00u)
        return;
    for (;;) {
        best = 0;
        for (i = 0; i < ww_top; i++)
            if (ww[i].used && ww[i].zl > last && (!best || ww[i].zl < best))
                best = ww[i].zl;
        if (!best)
            break;
        last = best;
        n++;                            /* n <= best: nichts doppelt      */
        for (i = 0; i < ww_top; i++)
            if (ww[i].used && ww[i].zl == best)
                ww[i].zl = n;
    }
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && ww[i].zl)
            ww[i].zl += 0x7000u;
    zl_lo = 0x7000u;
    zl_hi = 0x7000u + n;
}
void zl_after(struct wnd FAR *w, struct wnd FAR *a)
{
    WORD i, t = a->zl;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && &ww[i] != w && ww[i].parent == a->parent &&
            (ww[i].style & WS_CHILD) && ww[i].zl > t && ++ww[i].zl > zl_hi)
            zl_hi = ww[i].zl;
    w->zl = t + 1;
    if (w->zl > zl_hi)
        zl_hi = w->zl;
}
/* Rang fuer GetWindow: groesser = weiter vorn */
static WORD rk(struct wnd FAR *o)
{
    return (o->style & WS_CHILD) ? (WORD)~o->zl : o->z;
}

/* ---- GetWindow: Geschwister nach Rang (oben zuerst) ---------------- */
static HWND sib(HWND par, WORD z, int how)
{
    WORD i, best = 0, bz = 0;
    struct wnd FAR *o;
    for (i = 0; ; i++) {                /* Excel geht je Pfeiltaste alle  */
        WORD oz;                        /* Fenster ab (6.9)               */
        i = ww_top - wscan_kid(&ww[i], par, ww_top - i);
        if (i >= ww_top)
            break;
        o = &ww[i];
        if (HW(i) == desktop)
            continue;
        oz = rk(o);
        if (how == 1 ? (!best || oz > bz) :             /* oberstes      */
            how == 2 ? (!best || oz < bz) :             /* unterstes     */
            how == 3 ? (oz > z && (!best || oz < bz)) :  /* darueber     */
                       (oz < z && (!best || oz > bz))) { /* darunter     */
            best = i + 1;
            bz = oz;
        }
    }
    return best ? HW(best - 1) : 0;
}
HWND API GetWindow(HWND h, WORD cmd)
{
    struct wnd FAR *w = wptr(h);
    if ((!h || h == desktop) && cmd == 5)       /* wie Windows: Kinder des */
        return sib(0, 0, 1);                    /* Desktops = oberstes     */
    if (!w)                                     /* Hauptfenster            */
        return 0;
    switch (cmd) {
    case 0: return sib(w->parent, 0, 1);        /* GW_HWNDFIRST          */
    case 1: return sib(w->parent, 0, 2);        /* GW_HWNDLAST           */
    case 2: return sib(w->parent, rk(w), 0);    /* GW_HWNDNEXT (darunter) */
    case 3: return sib(w->parent, rk(w), 3);    /* GW_HWNDPREV           */
    case 4: return w->owner;                    /* GW_OWNER              */
    case 5: return sib(h, 0, 1);                /* GW_CHILD              */
    }
    return 0;
}

/* ---- Lage speichern/herstellen (WINDOWPLACEMENT, 22 Byte) ---------- */
struct wpl { WORD len, flags, show; POINT mn, mx; RECT nr; };
BOOL API GetWindowPlacement(HWND h, struct wpl FAR *p)
{
    struct wnd FAR *w = wptr(h);
    struct wnd FAR *pw;
    if (!w)
        return 0;
    pw = (w->style & WS_CHILD) ? wptr(w->parent) : 0;
    p->len = 22; p->flags = 0;
    p->show = (w->style & WS_MINIMIZE) ? 2 : (w->style & WS_MAXIMIZE) ? 3 : 1;
    p->mn.x = p->mn.y = p->mx.x = p->mx.y = -1;
    if (w->style & (WS_MINIMIZE | WS_MAXIMIZE)) {
        fmemcpy(&p->nr, &w->norm, sizeof(RECT));
        if (w->style & WS_MINIMIZE) {
            p->mn.x = w->wr.left - (pw ? pw->cr.left : 0);
            p->mn.y = w->wr.top - (pw ? pw->cr.top : 0);
            if (w->sized & RMAX)
                p->flags = 2;                   /* WPF_RESTORETOMAXIMIZED */
        }
    } else {
        p->nr.left = w->wr.left - (pw ? pw->cr.left : 0);
        p->nr.top = w->wr.top - (pw ? pw->cr.top : 0);
        p->nr.right = p->nr.left + (w->wr.right - w->wr.left);
        p->nr.bottom = p->nr.top + (w->wr.bottom - w->wr.top);
    }
    return 1;
}
BOOL API SetWindowPlacement(HWND h, const struct wpl FAR *p)
{
    struct wnd FAR *w = wptr(h);
    if (!w)
        return 0;
    if (w->style & (WS_MINIMIZE | WS_MAXIMIZE))
        fmemcpy(&w->norm, &p->nr, sizeof(RECT));
    else
        MoveWindow(h, p->nr.left, p->nr.top, p->nr.right - p->nr.left,
                   p->nr.bottom - p->nr.top, 1);
    ShowWindow(h, p->show);
    if ((p->flags & 2) && (w = wptr(h)) != 0 && (w->style & WS_MINIMIZE) &&
        !(w->style & WS_CHILD))
        w->sized |= RMAX;
    return 1;
}

/* ---- Schreibmarke: ein Rechteck, invertiert gezeichnet. caret_blink
   kommt im Takt von GetCaretBlinkTime (desk.c), BeginPaint/EndPaint
   nehmen sie wie Windows fuer das Zeichnen weg (sonst blieben beim
   naechsten Umkehren Reste stehen) */
HWND ct_h;
static short ct_x, ct_y, ct_w, ct_h2, ct_show;
static BYTE ct_on;
static void ct_xor(void)
{
    HDC dc = GetDC(ct_h);
    if (dc) {
        PatBlt(dc, ct_x, ct_y, ct_w, ct_h2, 0x00550009UL);   /* DSTINVERT */
        ReleaseDC(ct_h, dc);
    }
    ct_on ^= 1;
}
static void ct_off(void) { if (ct_on && wptr(ct_h)) ct_xor(); ct_on = 0; }
static void ct_upd(void) { if (!ct_on && ct_show > 0 && wptr(ct_h)) ct_xor(); }
void caret_paint(int fertig)
{
    if (fertig)
        ct_upd();
    else
        ct_off();
}
void caret_blink(void)
{
    if (ct_show > 0 && wptr(ct_h))
        ct_xor();
    edit_blink();
}
void API CreateCaret(HWND h, WORD bm, short cx, short cy)
{
    (void)bm;
    ct_off();
    ct_h = h; ct_w = cx ? cx : 2; ct_h2 = cy ? cy : FONT_H;
    ct_x = ct_y = 0; ct_show = 0;
}
void API DestroyCaret(void) { ct_off(); ct_h = 0; ct_show = 0; }
void API SetCaretPos(short x, short y) { ct_off(); ct_x = x; ct_y = y; ct_upd(); }
void API HideCaret(HWND h)
{
    if (ct_h && (!h || h == ct_h)) {
        ct_show--;
        ct_off();
    }
}
void API ShowCaret(HWND h)
{
    if (ct_h && (!h || h == ct_h) && ct_show < 1) {
        ct_show++;
        ct_upd();
    }
}

/* ---- Bildlauf: Kinder verschieben, alles neu zeichnen lassen --------
   Unsichtbare Fenster laesst Windows 3.1 ganz in Ruhe, auch ihre Kinder
   (R_USER USER.Scroll.*; FontEdit rollt seinen Dialog in WM_INITDIALOG) */
BOOL API IsWindowVisible(HWND h);
void API ScrollWindow(HWND h, short dx, short dy, const RECT FAR *r, const RECT FAR *clip)
{
    WORD i;
    RECT c;
    const RECT FAR *q = r;                      /* was sich bewegt        */
    if (!IsWindowVisible(h))
        return;
    ct_off();
    /* clip: nur darin aendern sich Bits (Access rollt so die Tabelle unter
       den Spaltenkoepfen). Vorher wurde dann alles neu gezeichnet (B23) */
    if (clip) {
        c = *clip;
        if (r) {
            if (r->left > c.left) c.left = r->left;
            if (r->top > c.top) c.top = r->top;
            if (r->right < c.right) c.right = r->right;
            if (r->bottom < c.bottom) c.bottom = r->bottom;
        }
        q = &c;
    }
    if (win_scroll(h, dx, dy, q, 1, !r))        /* Bits verschieben */
        return;
    if (!r)                                     /* nur ohne r: Kinder mit */
        for (i = 0; i < ww_top; i++) {
            RECT wr;
            POINT p;
            if (!ww[i].used || ww[i].parent != h || !(ww[i].style & WS_CHILD))
                continue;
            GetWindowRect(HW(i), &wr);
            p.x = wr.left; p.y = wr.top;
            ScreenToClient(h, &p);
            SetWindowPos(HW(i), 0, p.x + dx, p.y + dy, 0, 0, 0x0015);  /* NOSIZE|NOZORDER|NOACTIVATE */
        }
    if (!q || q->left < q->right && q->top < q->bottom)
        InvalidateRect(h, q, 1);
}
void API InvalidateRgn(HWND h, WORD rgn, BOOL erase)
{
    RECT r;
    short i;
    if (!rgn)
        InvalidateRect(h, 0, erase);
    else
        for (i = 0; gdi_rgnrect(rgn, i, &r); i++)
            InvalidateRect(h, &r, erase);
}

/* ---- fuer Word 6 ---------------------------------------------------- */
void API GetClientRect(HWND h, LPRECT r);
void API UpdateWindow(HWND h);
void API ValidateRgn(HWND h, WORD rgn);
void API ValidateRect(HWND h, const RECT FAR *r);
void API ClientToScreen(HWND h, POINT FAR *p);
void API SetRectRgn(WORD h, short l, short t, short r, short b);
/* ScrollWindowEx: wie ScrollWindow; gemeldet wird, was neu zu zeichnen
   ist - nach dem Verschieben der Bits die Huelle der frei gewordenen
   Streifen (ws_upd), sonst der ganze Ausschnitt */
extern RECT __far ws_upd;
short API ScrollWindowEx(HWND h, short dx, short dy, const RECT FAR *r,
                         const RECT FAR *clip, WORD rgn, RECT FAR *upd, WORD fl)
{
    RECT a;
    (void)fl;
    ct_off();
    if (!clip && win_scroll(h, dx, dy, r, 1, 0))
        a = ws_upd;
    else {
        ScrollWindow(h, dx, dy, r, clip);
        if (r)
            a = *r;
        else
            GetClientRect(h, &a);
    }
    if (upd)
        *upd = a;
    if (rgn)
        SetRectRgn(rgn, a.left, a.top, a.right, a.bottom);
    return 2;                                   /* SIMPLEREGION          */
}
/* RedrawWindow: RDW_INVALIDATE 1, RDW_ERASE 4, RDW_VALIDATE 8,
   RDW_UPDATENOW 100h, RDW_ERASENOW 200h */
BOOL API RedrawWindow(HWND h, const RECT FAR *r, WORD rgn, WORD fl)
{
    if (h && h == desktop && (fl & 1) && !rgn) {
        InvalidateRect(h, r, 1);                /* nur der Hintergrund  */
        return 1;
    }
    if (!wptr(h))
        return 0;
    if (fl & 1) {
        if (rgn)
            InvalidateRgn(h, rgn, (fl & 4) != 0);
        else
            InvalidateRect(h, r, (fl & 4) != 0);
    } else if (fl & 8) {
        if (rgn)
            ValidateRgn(h, rgn);
        else
            ValidateRect(h, r);
    }
    if (fl & 0x300)
        UpdateWindow(h);
    return 1;
}
HWND API GetNextWindow(HWND h, WORD fl) { return GetWindow(h, fl); }
/* Punkte von einem Fenster ins andere (0 = Bildschirm) */
void API MapWindowPoints(HWND from, HWND to, POINT FAR *p, WORD n)
{
    WORD i;
    for (i = 0; i < n; i++) {
        if (from)
            ClientToScreen(from, &p[i]);
        if (to)
            ScreenToClient(to, &p[i]);
    }
}
/* Fenster, die h gehoeren (Aufklapp-/Werkzeugfenster), aus- und wieder
   einblenden */
void API ShowOwnedPopups(HWND h, BOOL show)
{
    WORD i;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && ww[i].owner == h && !(ww[i].style & WS_CHILD)
            && (show ? !ww[i].visible : ww[i].visible))
            ShowWindow(HW(i), show ? 8 : 0);    /* SW_SHOWNA / SW_HIDE   */
}
DWORD API GetMenuCheckMarkDimensions(void) { return MAKELONG(13, 13); }
BOOL API SetMenuItemBitmaps(HMENU m, WORD pos, WORD fl, WORD bu, WORD bc)
{
    (void)m; (void)pos; (void)fl; (void)bu; (void)bc;
    return 1;                                   /* eigenes Haekchen bleibt */
}
BOOL API IsCharLower(BYTE c)
{
    return (c >= 'a' && c <= 'z') || (c >= 0xDF && c != 0xF7);
}

/* ---- Zeichnen ------------------------------------------------------ */
/* Windows 3.1 (R_GDI FrameRect.InvertRect): gepunktet, jeder zweite
   Punkt (x + y ungerade) invertiert, vier volle Kanten - die Ecken
   kippen dabei zweimal */
HBITMAP API CreateBitmap(short w, short h, BYTE planes, BYTE bpp, const void FAR *bits);
HBRUSH API CreatePatternBrush(HBITMAP hb);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
void API DrawFocusRect(HDC dc, const RECT FAR *r)
{
    static const WORD __far bits[8] = { 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA };
    static HBRUSH __far fbr;
    HGDIOBJ ob;
    short l = r->left, t = r->top, w = r->right - r->left, hh = r->bottom - r->top;
    if (w < 0) { l = r->right; w = -w; }
    if (hh < 0) { t = r->bottom; hh = -hh; }
    if (!w || !hh)
        return;
    if (!fbr) {
        HBITMAP b = CreateBitmap(8, 8, 1, 1, bits);
        fbr = b ? CreatePatternBrush(b) : 0;
    }
    if (!fbr) {
        PatBlt(dc, l, t, w, hh, 0x00550009UL);
        return;
    }
    ob = SelectObject(dc, fbr);
    PatBlt(dc, l, t, w, 1, 0x005A0049UL);
    PatBlt(dc, l, t + hh - 1, w, 1, 0x005A0049UL);
    PatBlt(dc, l, t, 1, hh, 0x005A0049UL);
    PatBlt(dc, l + w - 1, t, 1, hh, 0x005A0049UL);
    SelectObject(dc, ob);
}
/* grauer Text; mit eigener Ausgabe (proc) ruft Windows sie auf - hier
   nur der Fall ohne (Text) */
HDC  API CreateCompatibleDC(HDC h);
BOOL API DeleteDC(HDC h);
BOOL API DeleteObject(HGDIOBJ o);
HGDIOBJ API GetStockObject(short i);
DWORD API SetBkColor(HDC h, DWORD c);
DWORD API GetTextExtent(HDC h, LPCSTR s, short n);
BOOL API BitBlt(HDC hd, short x, short y, short w, short h, HDC hs, short sx, short sy, DWORD rop);
BOOL API GrayString(HDC dc, HBRUSH br, void FAR *proc, LPCSTR s, short n,
                    short x, short y, short cx, short cy)
{
    DWORD tc, bk;
    (void)br;
    if (proc) {
        /* das Programm zeichnet selbst (s sind seine Daten): in eine
           Schwarzweiss-Bitmap, deren Schwarz dann grau erscheint */
        HDC md;
        HBITMAP bm, ob;
        HFONT f;
        WORD q[4];
        short r = 0;
        if (!n && s)
            n = fstrlen(s);
        if (!cx || !cy) {
            DWORD e = s ? GetTextExtent(dc, s, n) : 0;
            if (!cx) cx = LOWORD(e);
            if (!cy) cy = HIWORD(e);
        }
        if ((md = CreateCompatibleDC(dc)) == 0)
            return 0;
        if ((bm = CreateBitmap(cx, cy, 1, 1, 0)) != 0) {
            ob = SelectObject(md, bm);
            f = SelectObject(dc, GetStockObject(13));   /* SYSTEM_FONT:   */
            SelectObject(dc, f);                        /* Schrift von dc */
            f = SelectObject(md, f);
            PatBlt(md, 0, 0, cx, cy, 0x00FF0062UL);     /* WHITENESS      */
            q[0] = md; q[1] = SELOF(s); q[2] = OFFOF(s); q[3] = n;
            r = (short)call16f(proc, cur_task >= 0 ? wt[cur_task].hinst : gui_ds,
                               4, (const WORD FAR *)q);
            if (r) {
                tc = SetTextColor(dc, 0);
                bk = SetBkColor(dc, 0xFFFFFFUL);
                BitBlt(dc, x, y, cx, cy, md, 0, 0, 0x008800C6UL);   /* SRCAND   */
                SetTextColor(dc, 0x808080UL);
                SetBkColor(dc, 0);
                BitBlt(dc, x, y, cx, cy, md, 0, 0, 0x00EE0086UL);   /* SRCPAINT */
                SetTextColor(dc, tc);
                SetBkColor(dc, bk);
            }
            SelectObject(md, f);
            SelectObject(md, ob);
            DeleteObject(bm);
        }
        DeleteDC(md);
        return r != 0;
    }
    if (!s)
        return 0;
    if (!n)
        n = fstrlen(s);
    tc = SetTextColor(dc, 0x808080UL);
    TextOut(dc, x, y, s, n);
    SetTextColor(dc, tc);
    return 1;
}

/* ---- Haken: SetWindowsHook/UnhookWindowsHook in u16x.c ---------- */
DWORD API DefHookProc(short code, WORD wp, DWORD lp, DWORD FAR *next)
{
    (void)next;
    return hook_next(code, wp, lp);
}
/* SetWindowsHookEx, UnhookWindowsHookEx, CallNextHookEx, CallMsgFilter: u16x.c */
/* laeuft die Task gerade in einer Nachricht, die ihr eine andere Task
   gesendet hat (process_sent in user.c)? */
BOOL API InSendMessage(void) { return cur_task >= 0 && wt[cur_task].in_s; }
/* dem Sender sofort antworten; die Prozedur laeuft danach weiter, ihr
   Rueckgabewert zaehlt nicht mehr */
void API ReplyMessage(DWORD r)
{
    struct wtask *k = &wt[cur_task];
    if (cur_task < 0 || !k->in_s)
        return;
    sent_reply(k->in_s - 1, k->in_d, r);
    k->in_s = 0;
}
/* freie Systemressourcen (GDI/USER-Halden) in Prozent */
WORD API GetFreeSystemResources(WORD what) { (void)what; return 80; }
DWORD API GetMessageExtraInfo(void) { return 0; }
short API GetClipboardFormatName(WORD fmt, LPSTR buf, short n)
{
    WORD API GlobalGetAtomName(WORD a, LPSTR s, short n);
    return fmt >= 0xC000 ? GlobalGetAtomName(fmt, buf, n) : 0;
}
void API GetCaretPos(POINT FAR *p) { p->x = ct_x; p->y = ct_y; }

/* ---- Fenster-Eigenschaften (SetProp/GetProp): Name als Atom, eine
   Tabelle fuer alle Fenster in eigenem Segment. Je Fenster eine Kette in
   der Reihenfolge des Anlegens, damit GetProp nicht alles absucht.
   Delphi legt je Fenster vier an (zwei Namen mit je 32 Bit): mit 256
   Plaetzen fanden sich Steuerelemente ab etwa 64 Fenstern nicht mehr ---- */
#define NPROP 1278                      /* 1..NPROP, mit PHEAD 8 KB      */
struct prop { WORD next, atom, val; };
static WORD prop_sel;
#define PHEAD(i) (((WORD FAR *)MKFP(prop_sel, 0))[i])   /* je Fenster     */
#define PFREE    PHEAD(NWMAX + 1)                       /* freie Plaetze  */
#define PROP(i) (((struct prop FAR *)MKFP(prop_sel, (NWMAX + 2) * 2 - sizeof(struct prop)))[i])
static WORD prop_key(LPCSTR s, int add)
{
    WORD API GlobalAddAtom(LPCSTR s);
    WORD API GlobalFindAtom(LPCSTR s);
    if (!SELOF(s))
        return OFFOF(s);
    return add ? GlobalAddAtom(s) : GlobalFindAtom(s);
}
/* Platz der Eigenschaft oder 0; h: gueltiges Fenster (WI bis NWMAX)     */
static WORD prop_find(HWND h, WORD a)
{
    WORD i;
    if (!prop_sel || !a || h < 0x4000u || WI(h) > NWMAX)
        return 0;
    for (i = PHEAD(WI(h)); i && PROP(i).atom != a; i = PROP(i).next)
        ;
    return i;
}
BOOL API SetProp(HWND h, LPCSTR name, WORD v)
{
    WORD a = prop_key(name, 1), i, k;
    WORD FAR *p;
    if (!a || !wptr(h))
        return 0;
    if (!prop_sel) {
        if ((prop_sel = seg_new((NWMAX + 2) * 2 + NPROP * sizeof(struct prop))) == 0)
            return 0;
        for (i = 1; i < NPROP; i++)
            PROP(i).next = i + 1;
        PFREE = 1;
    }
    i = prop_find(h, a);
    if (!i) {
        if ((i = PFREE) == 0)
            return 0;
        PFREE = PROP(i).next;
        PROP(i).next = 0;
        PROP(i).atom = a;
        for (p = &PHEAD(WI(h)); (k = *p) != 0; p = &PROP(k).next)
            ;
        *p = i;                         /* hinten an die Kette           */
    }
    PROP(i).val = v;
    return 1;
}
WORD API GetProp(HWND h, LPCSTR name)
{
    WORD i = prop_find(h, prop_key(name, 0));
    return i ? PROP(i).val : 0;
}
WORD API RemoveProp(HWND h, LPCSTR name)
{
    WORD i = prop_find(h, prop_key(name, 0));
    WORD FAR *p;
    if (!i)
        return 0;
    for (p = &PHEAD(WI(h)); *p != i; p = &PROP(*p).next)
        ;
    *p = PROP(i).next;
    PROP(i).next = PFREE;
    PFREE = i;
    return PROP(i).val;
}
/* beim Zerstoeren des Fensters (Windows verlangt RemoveProp vorher -
   bleibt etwas stehen, traefe es sonst ein spaeteres Fenster gleicher
   Nummer) */
void prop_drop(HWND h)
{
    WORD i, k;
    if (!prop_sel || (i = PHEAD(WI(h))) == 0)
        return;
    for (k = i; PROP(k).next; k = PROP(k).next)
        ;
    PROP(k).next = PFREE;               /* ganze Kette frei              */
    PFREE = i;
    PHEAD(WI(h)) = 0;
}
HWND API SetSysModalWindow(HWND h) { (void)h; return 0; }
/* Schlangen haben feste Groesse - Wunsch angenommen */
BOOL API SetMessageQueue(short n) { (void)n; return 1; }
/* ohne Wirkung - im Windows 3.1-SDK nicht beschrieben */
DWORD API GetInternalIconHeader(void) { return 0; }

/* ---- Windows beenden: alle oberen Fenster fragen, dann Ende -------- */
#define WM_QUERYENDSESSION 0x0011
#define WM_ENDSESSION      0x0016
/* ew_down: nach dem Ende der GUI 1 ausschalten, 2 neu starten (main.c) */
BYTE ew_down;
/* Fenster h beim Beenden fragen? Nicht die eines Programms, das bei der
   Frage selbst schon geendet hat (StarOffice 4.0 schliesst sich sofort) -
   seine uebrigen Fenster stehen noch bis zur Hauptschleife da, antworten
   aber nicht mehr und galten sonst als Ablehnung */
static BOOL ew_ask(HWND h, int me)
{
    struct wnd FAR *w = wptr(h);
    return w && h != desktop && !w->internal && w->task != me &&
           (w->task < 0 || wt[w->task].state != WT_DEAD);
}
/* gefragt wird von vorn nach hinten: WordPerfect 6.0 raeumt beim
   WM_ENDSESSION an sein Hauptfenster alles weg, seine Leisten (Besitz des
   Hauptfensters, also davor) duerfen danach nichts mehr bekommen */
static HWND __far ew_list[NWMAX];
static short en_top(HWND FAR *l);
BOOL API ExitWindows(DWORD rc, WORD res)
{
    WORD i, n, c = LOWORD(rc);
    int t, me = cur_task;
    (void)res;
    /* wie Windows: den Aufrufer selbst nicht fragen (SETUP lehnt sonst
       mit "nicht ueber den Programm-Manager beenden" ab) */
    n = en_top(ew_list);
    for (i = 0; i < n && c != EW_ATDOS_FORCE; i++)
        if (ew_ask(ew_list[i], me) && !send_msg(ew_list[i], WM_QUERYENDSESSION, 0, 0) &&
            ew_ask(ew_list[i], me))
            return 0;
    if (c == EW_REBOOTSYSTEM || c == EW_ATDOS_POWEROFF)
        ew_down = c == EW_REBOOTSYSTEM ? 2 : 1;
    n = en_top(ew_list);                /* die Frage kann Fenster schliessen */
    for (i = 0; i < n; i++)
        if (ew_ask(ew_list[i], me))
            send_msg(ew_list[i], WM_ENDSESSION, 1, 0);
    /* die anderen nur als beendet markieren - aufgeraeumt wird in der
       Hauptschleife; hier (im Task des Aufrufers) wuerde der Abbau ihrer
       Fenster cur_task umsetzen, und der Aufrufer liefe danach weiter */
    for (t = 0; t < NWT; t++)
        if (wt[t].used && t != me && wt[t].state != WT_DEAD) {
            wt[t].quitcode = 0;
            wt[t].state = WT_DEAD;
        }
    if (me >= 0)
        task_exit(me, 0);
    return 1;
}

/* Strg+Alt+Entf (KEY_CTRLALTDEL): Dialog TASKMGR /C. Gibt es ihn schon -
   sichtbar oder verborgen, waehrend die Programme gefragt werden -, gilt
   sein Text: sofort neu starten, ohne zu fragen. Den Druck binnen 3 s
   nimmt schon der Kernel (vio_gui_key). */
static const char __far k_cadcls[] = "TmSec";
static const char __far k_cadcmd[] = "TASKMGR.EXE /C";
short API GetClassName(HWND h, LPSTR s, short n);
WORD API WinExec(LPCSTR cmd, WORD show);
void cad_key(void)
{
    short k;
    char cn[12];
    for (k = 0; k < ww_top; k++)
        if (ww[k].used && !(ww[k].style & WS_CHILD) &&
            GetClassName(HW(k), cn, sizeof(cn)) && !fstricmp(cn, k_cadcls)) {
            ew_down = 2;
            ExitWindows(EW_ATDOS_FORCE, 0);
            return;
        }
    WinExec(k_cadcmd, 1);
}

/* Windows beenden, DOS-Programm laufen lassen, Windows neu starten
   (SETUP ersetzt so Dateien, die offen sind). Den Befehl merkt sich
   ewx_sel, ausgefuehrt wird er nach der Hauptschleife (ewx_run). */
BOOL API ExitWindowsExec(LPCSTR exe, LPCSTR par)
{
    LPSTR d;
    WORD n = 0;
    if (!exe || !*exe)
        return 0;
    if (!ewx_sel && !(ewx_sel = seg_new(FAPI_PATHLEN + FAPI_ARGLEN)))
        return 0;
    d = MKFP(ewx_sel, 0);
    while (*exe && n < FAPI_PATHLEN - 1)
        d[n++] = *exe++;
    if (par && *par) {
        d[n++] = ' ';
        while (*par && n < FAPI_PATHLEN + FAPI_ARGLEN - 1)
            d[n++] = *par++;
    }
    d[n] = 0;
    glogs("ExitWindowsExec ", d);
    if (ExitWindows(0, 0))
        return 1;
    seg_del(ewx_sel);                           /* abgelehnt            */
    ewx_sel = 0;
    return 0;
}

/* ---- Zeichenklassen (ANSI = Windows-Latin-1) ------------------------ */
static int alpha(BYTE c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= 0xC0 && c != 0xD7 && c != 0xF7);
}
BOOL API IsCharAlpha(WORD c) { return alpha((BYTE)c); }

/* Grundbuchstabe der Latin-1-Zeichen C0h-FFh ('*' = kein Buchstabe) */
static const char __far lat_base[] =
    "AAAAAAACEEEEIIIIDNOOOOO*OUUUUYTSAAAAAAACEEEEIIIIDNOOOOO*OUUUUYTY";
/* Gewicht eines Zeichens: Buchstaben hinter allen anderen Zeichen,
   Umlaute beim Grundbuchstaben; *acc Akzent, *lc klein */
static WORD cweight(BYTE c, BYTE *acc, BYTE *lc)
{
    *acc = 0; *lc = 0;
    if (c >= 'a' && c <= 'z') { *lc = 1; return 0x100 + c - 32; }
    if (c >= 'A' && c <= 'Z') return 0x100 + c;
    if (c >= 0xC0 && lat_base[c - 0xC0] != '*') {
        *acc = (BYTE)(c - 0xBF);
        *lc = c >= 0xDF;
        return 0x100 + (BYTE)lat_base[c - 0xC0];
    }
    return c;
}
/* Vergleich nach Sprache wie lstrcmp von Windows 3.1: erst Buchstaben
   (ae wie a, a vor B), dann Akzente, dann Gross vor klein */
static short ansi_cmp(LPCSTR a, LPCSTR b, int icase)
{
    short lvl, d;
    for (lvl = 0; lvl < (icase ? 2 : 3); lvl++) {
        LPCSTR p = a, q = b;
        for (;; p++, q++) {
            static BYTE a1, l1, a2, l2;         /* SS != DS: nicht lokal */
            WORD w1 = cweight((BYTE)*p, &a1, &l1);
            WORD w2 = cweight((BYTE)*q, &a2, &l2);
            if (!*p || !*q) {
                if (*p != *q)
                    return *p ? 1 : -1;
                break;
            }
            d = lvl == 0 ? (w1 > w2) - (w1 < w2) :
                lvl == 1 ? (a1 > a2) - (a1 < a2) : (l1 > l2) - (l1 < l2);
            if (d)
                return d;
        }
    }
    return 0;
}
short API lstrcmp(LPCSTR a, LPCSTR b) { return ansi_cmp(a, b, 0); }
short API lstrcmpi(LPCSTR a, LPCSTR b) { return ansi_cmp(a, b, 1); }
/* AnsiUpper/AnsiLower: Latin-1 wie AnsiUpperBuff (ss und y-Trema bleiben) */
static BYTE up_(BYTE c)
{
    return (BYTE)((c >= 'a' && c <= 'z') || (c >= 0xE0 && c != 0xF7 && c != 0xFF) ? c - 32 : c);
}
static BYTE lo_(BYTE c)
{
    return (BYTE)((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? c + 32 : c);
}
LPSTR API AnsiUpper(LPSTR s)
{
    LPSTR p;
    if (!SELOF(s)) return (LPSTR)(DWORD)up_((BYTE)OFFOF(s));
    for (p = s; *p; p++) *p = up_(*p);
    return s;
}
LPSTR API AnsiLower(LPSTR s)
{
    LPSTR p;
    if (!SELOF(s)) return (LPSTR)(DWORD)lo_((BYTE)OFFOF(s));
    for (p = s; *p; p++) *p = lo_(*p);
    return s;
}
BOOL API IsCharAlphaNumeric(WORD c) { return alpha((BYTE)c) || ((BYTE)c >= '0' && (BYTE)c <= '9'); }
WORD API AnsiUpperBuff(LPSTR s, WORD n)
{
    WORD i, k = n ? n : 65535u;
    for (i = 0; i < k && (n || s[i]); i++) {
        BYTE c = s[i];
        if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c != 0xF7 && c != 0xFF))
            s[i] = c - 32;
    }
    return i;
}

/* ---- Zeitgeber (faellig: timer_due in user.c) ------------------------ */
DWORD mm_ticks(void);                   /* 100 Hz, mmsystem.c             */
WORD API SetTimer(HWND h, WORD id, WORD ms, DWORD proc)
{
    short i, f = -1;
    for (i = 0; i < NTIM; i++) {
        if (utm[i].ms && utm[i].h == h && utm[i].id == id) { f = i; break; }
        if (!utm[i].ms && f < 0) f = i;
    }
    if (f < 0) return 0;
    if (ms < 10) ms = 10;
    utm[f].h = h; utm[f].id = h ? id : (WORD)(f + 1); utm[f].ms = ms;
    utm[f].task = cur_task; utm[f].proc = proc;
    utm[f].due = mm_ticks() + TM_STEP(ms);
    if (f >= tm_hi)
        tm_hi = f + 1;
    return utm[f].id ? utm[f].id : 1;
}
BOOL API KillTimer(HWND h, WORD id)
{
    short i;
    for (i = 0; i < NTIM; i++)
        if (utm[i].ms && utm[i].h == h && utm[i].id == id) {
            utm[i].ms = 0;
            while (tm_hi && !utm[tm_hi - 1].ms)
                tm_hi--;
            return 1;
        }
    return 0;
}

/* Programm endet: seine Zeitgeber gehen mit, der Platz der Task wird neu
   vergeben */
void tm_task_end(int t)
{
    short i;
    for (i = 0; i < NTIM; i++)
        if (utm[i].task == t)
            utm[i].ms = 0;
}

/* ---- KERNEL --------------------------------------------------------- */
/* wie GetDriveType von Win32: 5 = CD-ROM (w32.c) */
WORD drive_type(WORD d)
{
    static struct fapi_fsinfo fi;
    WORD r;
    if (d > 25)
        return 0;
    fmemset(&fi, 0, sizeof fi);
    /* ohne nach dem Medium zu sehen, wie Windows: Word fragt beim Start
       nach A:, eine leere Diskette kostete 0,3 s */
    r = DosQFSInfo(d | QFS_NOPROBE, &fi);
    if (NK_FAILED(r))
        return 0;
    if (fi.flags & FSI_REMOTE)
        return 4;                               /* DRIVE_REMOTE          */
    if (fi.bsize == 2048)
        return 5;                               /* DRIVE_CDROM           */
    if (d < 2 || (fi.flags & FSI_REMDISK))
        return 2;                               /* DRIVE_REMOVABLE       */
    return 3;                                   /* DRIVE_FIXED           */
}
/* Windows 3.1 kennt keine CDs: MSCDEX meldet sie als Netzlaufwerk, ob es
   eine CD ist, sagt INT 2Fh AX=150Bh (krnl.c) */
WORD API GetDriveType(WORD d)
{
    WORD r = drive_type(d);
    return r == 5 ? 4 : r;
}
WORD API GetNumTasks(void)
{
    WORD n = 0;
    int t;
    for (t = 0; t < NWT; t++)
        if (wt[t].used && wt[t].state != WT_DEAD)
            n++;
    return n;
}
static struct fapi_meminfo mi;
/* freier Hauptspeicher in KB mit dem, was der Platten-Cache abgibt, ohne
   Auslagerungsdatei; 0 = unbekannt. Ohne den Cache blieb es mit 16 MB bei
   acht verwirklichten Schriften: er belegt nach kurzer Zeit alles Freie */
DWORD free_kb(void)
{
    struct fapi_cacheinfo *c = (struct fapi_cacheinfo *)&mi;
    DWORD kb;
#ifndef CPU386          /* 286: hoechstens 16 MB, ohne die Aufschluesselung */
    if (NK_FAILED(F2(FAPI_MEMINFO, &mi, MEMINFO_V61)))
        return 0;
    kb = mi.free_kb;
#else
    fmemset(&mi, 0, sizeof mi);
    if (NK_FAILED(DosMemInfo(&mi)))
        return 0;
    kb = mi.free_kb32;
#endif
    c->kb = c->min_kb = 0;
    if (!NK_FAILED(DosCacheInfo(c)) && c->kb > c->min_kb)
        kb += c->kb - c->min_kb;
    return kb;
}
DWORD API GetFreeSpace(WORD fl)
{
    (void)fl;
    fmemset(&mi, 0, sizeof mi);
    if (NK_FAILED(DosMemInfo(&mi)))
        return 0x100000UL;
    if (mi.swap_kb > mi.swapped_kb)             /* wie Windows: freier Platz
                                                   der Auslagerungsdatei zaehlt
                                                   mit (Excel meldete mit 4 MB
                                                   sonst "zu wenig Speicher") */
        mi.free_kb32 += mi.swap_kb - mi.swapped_kb;
    return (mi.free_kb32 > 0x3FFFFFUL ? 0x3FFFFFUL : mi.free_kb32) << 10;
}
BOOL API IsRomModule(WORD h) { (void)h; return 0; }
WORD  API GlobalAlloc(WORD f, DWORD size);
WORD  API GlobalFree(WORD h);
DWORD API GlobalLock(WORD h);
DWORD API LockResource(WORD h) { return GlobalLock(h); }

/* ---- KEYBOARD ------------------------------------------------------- */
/* SetSpeed (KEYBOARD.7, Systemsteuerung "Tastatur"): Wert wie das Byte
   des Tastaturbefehls F3h, -1 = nur abfragen -> bisheriger Wert */
short API SetSpeed(short v)
{
    WORD o = fapi_call(NKD_KBDRATE, 0xFFFF, 0, 0);
    if (v != -1)
        fapi_call(NKD_KBDRATE, (WORD)v & 0x7F, 0, 0);
    return NK_FAILED(o) ? -1 : (short)(o & 0x7F);
}
/* Scancode <-> virtuelle Taste fuer die Tasten, die Programme nennen */
static const BYTE vk_sc[][2] = {
    { 0x08, 0x0E }, { 0x09, 0x0F }, { 0x0D, 0x1C }, { 0x10, 0x2A }, { 0x11, 0x1D },
    { 0x12, 0x38 }, { 0x1B, 0x01 }, { 0x20, 0x39 }, { 0x21, 0x49 }, { 0x22, 0x51 },
    { 0x23, 0x4F }, { 0x24, 0x47 }, { 0x25, 0x4B }, { 0x26, 0x48 }, { 0x27, 0x4D },
    { 0x28, 0x50 }, { 0x2D, 0x52 }, { 0x2E, 0x53 },
    { 0x70, 0x3B }, { 0x71, 0x3C }, { 0x72, 0x3D }, { 0x73, 0x3E }, { 0x74, 0x3F },
    { 0x75, 0x40 }, { 0x76, 0x41 }, { 0x77, 0x42 }, { 0x78, 0x43 }, { 0x79, 0x44 },
    { 0x7A, 0x57 }, { 0x7B, 0x58 }, { 0, 0 }
};
static const char sc_let[] = "QWERTZUIOP\0\0\0\0ASDFGHJKL\0\0\0\0\0YXCVBNM";
static const char sc_dig[] = "1234567890";
static WORD vk2sc(WORD vk)
{
    WORD i;
    for (i = 0; vk_sc[i][0]; i++)
        if (vk_sc[i][0] == vk)
            return vk_sc[i][1];
    for (i = 0; i < sizeof(sc_let) - 1; i++)
        if (sc_let[i] == (char)vk)
            return 0x10 + i;
    if (vk >= '1' && vk <= '9')
        return 2 + vk - '1';
    if (vk == '0')
        return 0x0B;
    return 0;
}
static WORD sc2vk(WORD sc)
{
    WORD i;
    for (i = 0; vk_sc[i][0]; i++)
        if (vk_sc[i][1] == sc)
            return vk_sc[i][0];
    if (sc >= 0x10 && sc < 0x10 + sizeof(sc_let) - 1 && sc_let[sc - 0x10])
        return (BYTE)sc_let[sc - 0x10];
    if (sc >= 2 && sc <= 0x0B)
        return (BYTE)sc_dig[sc - 2];
    return 0;
}
WORD API MapVirtualKey(WORD code, WORD type)
{
    if (type == 0)
        return vk2sc(code);
    if (type == 1)
        return sc2vk(code);
    if (type == 2) {                            /* VK -> Zeichen         */
        if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9') || code == ' ')
            return code;
        return 0;
    }
    return 0;
}
static const char *const kn[] = {
    "\x0E" "R\xFC" "cktaste", "\x0F" "Tab", "\x1C" "Eingabe", "\x2A" "Umschalt",
    "\x1D" "Strg", "\x38" "Alt", "\x01" "Esc", "\x39" "Leertaste", "\x49" "Bild auf",
    "\x51" "Bild ab", "\x4F" "Ende", "\x47" "Pos1", "\x4B" "Nach links",
    "\x48" "Nach oben", "\x4D" "Nach rechts", "\x50" "Nach unten", "\x52" "Einfg",
    "\x53" "Entf", 0
};
short API GetKeyNameText(DWORD lp, LPSTR buf, short n)
{
    WORD sc = (WORD)(lp >> 16) & 0xFF, i, vk;
    static char t[4];
    const char *s = 0;
    if (n <= 0)
        return 0;
    for (i = 0; kn[i]; i++)
        if ((BYTE)kn[i][0] == sc)
            s = kn[i] + 1;
    if (!s && sc >= 0x3B && sc <= 0x44) {       /* F1-F10                */
        t[0] = 'F'; t[1] = (char)('1' + sc - 0x3B); t[2] = 0;
        if (sc == 0x44) { t[1] = '1'; t[2] = '0'; t[3] = 0; }
        s = t;
    } else if (!s && (sc == 0x57 || sc == 0x58)) {
        t[0] = 'F'; t[1] = '1'; t[2] = (char)(sc == 0x57 ? '1' : '2'); t[3] = 0;
        s = t;
    } else if (!s && (vk = sc2vk(sc)) != 0) {
        t[0] = (char)vk; t[1] = 0;
        s = t;
    }
    if (!s) {
        buf[0] = 0;
        return 0;
    }
    fstrncpy(buf, s, n);
    AnsiUpper(buf);                             /* wie KBDGR: EINGABE ... */
    return fstrlen(buf);
}

/* ---- SHELL ---------------------------------------------------------- */
WORD API WinExec(LPCSTR cmd, WORD show);
short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
void API DragQueryPoint(WORD hd, POINT FAR *p) { (void)hd; p->x = p->y = 0; }
BOOL API RegisterShellHook(HWND h, WORD fn) { (void)h; (void)fn; return 0; }
/* Umgebungsvariablen in s ersetzen: hier unveraendert */
DWORD API DoEnvironmentSubst(LPSTR s, WORD n)
{
    (void)n;
    return MAKELONG(1, fstrlen(s));
}
static char sx_cmd[FAPI_PATHLEN + 128], sx_as[128];
static int exe_like(LPCSTR f)
{
    LPCSTR e = 0;
    for (; *f; f++)
        if (*f == '.') e = f;
        else if (*f == '\\') e = 0;
    return !e || !fstricmp(e, ".EXE") || !fstricmp(e, ".COM") || !fstricmp(e, ".BAT") ||
           !fstricmp(e, ".PIF");
}
/* Zuordnungen wie Windows 3.1: WIN.INI [Extensions] "txt=notepad.exe ^.txt"
   (^ = Dateiname ohne Endung, also steht dort der ganze Name); fehlt der
   Eintrag, die Vorgaben von Windows 3.1 */
static const char *const as_def[] = {
    "TXT", "notepad.exe ^.txt", "INI", "notepad.exe ^.ini", "LOG", "notepad.exe ^.log",
    "WRI", "write.exe ^.wri", "BMP", "pbrush.exe ^.bmp", "CRD", "cardfile.exe ^.crd",
    "HLP", "winhelp.exe ^.hlp", "TRM", "terminal.exe ^.trm", "REC", "recorder.exe ^.rec", "CAL", "calendar.exe ^.cal", 0
};
/* Endung der Datei (hinter dem Punkt), 0 = keine */
static LPCSTR ext_of(LPCSTR f)
{
    LPCSTR e = 0;
    for (; *f; f++)
        if (*f == '.') e = f + 1;
        else if (*f == '\\' || *f == ':') e = 0;
    return e && *e ? e : 0;
}
/* Zuordnung aus der Registrierung: .ext = Klasse, Klasse\shell\open\command
   -> sx_as, 1 gefunden */
static const char __far k_shop[] = "\\shell\\open\\command";
LONG API RegQueryValue(DWORD key, LPCSTR sub, LPSTR val, LONG FAR *n);
static const char __far k_dde[] = "\\shell\\open\\ddeexec";
static const char __far k_dapp[] = "\\shell\\open\\ddeexec\\application";
static const char __far k_dtop[] = "\\shell\\open\\ddeexec\\topic";
/* Wert von Klasse der Endung e + sub -> sx_as */
static int cls_val(LPCSTR e, LPCSTR sub)
{
    static LONG n;                              /* SS != DS              */
    WORD k;
    sx_cmd[0] = '.';
    fstrncpy(sx_cmd + 1, e, 16);
    n = sizeof(sx_as);
    if (RegQueryValue(1UL, sx_cmd, sx_as, &n) || !sx_as[0])
        return 0;
    fstrncpy(sx_cmd, sx_as, sizeof(sx_as));
    k = fstrlen(sx_cmd);
    fstrncpy(sx_cmd + k, sub, sizeof(sx_cmd) - k);
    n = sizeof(sx_as);
    return !RegQueryValue(1UL, sx_cmd, sx_as, &n) && sx_as[0];
}
static int assoc_reg(LPCSTR e) { return cls_val(e, k_shop); }
/* Dokument ueber DDE an das schon laufende Programm geben, wie Windows
   3.1 (Schluessel ddeexec; Excel 5 fragt dann bei derselben Mappe nach):
   1 = erledigt, 0 = nicht vorgesehen oder das Programm laeuft nicht */
int dde_exec(LPCSTR app, LPCSTR topic, LPCSTR cmd);             /* ddeprog.c */
static char __far dx_app[32], __far dx_top[32], __far dx_c[256], __far dx_f[FAPI_PATHLEN];
static int dde_doc(LPCSTR file)
{
    LPCSTR e = ext_of(file), q;
    WORD i, k;
    if (!e || !cls_val(e, k_dapp))
        return 0;
    fstrncpy(dx_app, sx_as, sizeof(dx_app));
    fstrncpy(dx_top, cls_val(e, k_dtop) ? (LPCSTR)sx_as : (LPCSTR)"System", sizeof(dx_top));
    if (!cls_val(e, k_dde))
        return 0;
    full_path(file, dx_f, sizeof(dx_f));
    for (i = k = 0; sx_as[i] && k < sizeof(dx_c) - 1; )
        if (sx_as[i] == '%' && sx_as[i + 1] == '1') {
            for (q = dx_f; *q && k < sizeof(dx_c) - 1; )
                dx_c[k++] = *q++;
            i += 2;
        } else
            dx_c[k++] = sx_as[i++];
    dx_c[k] = 0;
    return dde_exec(dx_app, dx_top, dx_c);
}
/* -> sx_cmd = Befehl fuer die Datei, 1 gefunden. Erst WIN.INI (dort steht
   der ganze Aufruf; in der Registrierung oeffnen Excel und Word die Datei
   oft nur ueber DDE), dann die Registrierung, dann die Vorgaben */
static int assoc(LPCSTR file)
{
    LPCSTR e = ext_of(file);
    WORD i, k, l;
    BYTE put = 0;
    if (!e)
        return 0;
    if ((!GetProfileString("Extensions", e, "", sx_as, sizeof(sx_as)) || !sx_as[0]) &&
        !assoc_reg(e)) {
        for (i = 0; as_def[i]; i += 2)
            if (!fstricmp(e, as_def[i]))
                break;
        if (!as_def[i])
            return 0;
        fstrncpy(sx_as, as_def[i + 1], sizeof(sx_as));
    }
    l = fstrlen(file);
    for (i = k = 0; sx_as[i] && k < sizeof(sx_cmd) - 1; ) {
        if (!put && (sx_as[i] == '^' || (sx_as[i] == '%' && sx_as[i + 1] == '1'))) {
            fstrncpy(sx_cmd + k, file, sizeof(sx_cmd) - k);
            k = fstrlen(sx_cmd);
            put = 1;
            if (sx_as[i] == '%')
                i += 2;
            else                                /* "^.xls": Endung weg   */
                while (sx_as[i] && sx_as[i] != ' ')
                    i++;
        } else
            sx_cmd[k++] = sx_as[i++];
    }
    sx_cmd[k] = 0;
    if (!put && k + l + 1 < sizeof(sx_cmd)) {
        sx_cmd[k++] = ' ';
        fstrncpy(sx_cmd + k, file, sizeof(sx_cmd) - k);
    }
    return 1;
}
/* fuer ExtractAssociatedIcon: Programm zur Datei (ohne Argumente) */
int shell_assoc(LPCSTR file, LPSTR prog, WORD n)
{
    WORD i;
    if (!assoc(file))
        return 0;
    for (i = 0; sx_cmd[i] && sx_cmd[i] != ' ' && i < n - 1; i++)
        prog[i] = sx_cmd[i];
    prog[i] = 0;
    return 1;
}
/* Befehlszeile des Programm-Managers: nennt sie ein Dokument statt eines
   Programms ("C:\EXCEL\BEISPIEL.XLS"), dafuer das zugeordnete Programm wie
   Windows 3.1 (vom Nutzer gemeldet, 24.12.2026: "Das Programm laesst sich
   nicht starten"). -> 0 = Programm, cmd unveraendert nehmen; 1 = Befehl in
   *out; 31 = Dokument ohne Zuordnung. Namen mit Leerzeichen in "" oder,
   wenn es die Datei gibt, auch ohne */
short API AnsiToOem(LPCSTR a, LPSTR o);
static const char __far k_exts[] = "EXE COM BAT PIF CMD SCR ";
static int is_file(LPCSTR f)                    /* f ANSI                */
{
    extern char fbuf[264];                      /* krnl.c, DGROUP knapp  */
    WORD h;
    fstrncpy(fbuf, f, sizeof(fbuf));
    AnsiToOem(fbuf, fbuf);
    h = DosOpen(fbuf);
    if (NK_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}
static char sd_f[FAPI_PATHLEN];         /* Datei des letzten shell_doc   */
int shell_dde(void) { return dde_doc(sd_f); }
int shell_doc(LPCSTR cmd, LPCSTR FAR *out)
{
    char *f = sd_f;
    LPCSTR e, x;
    WORD i, k;
    char q;
    while (*cmd == ' ')
        cmd++;
    q = *cmd == '"' ? '"' : ' ';
    if (q == '"')
        cmd++;
    for (i = 0; cmd[i] && cmd[i] != q && i < sizeof(sd_f) - 1; i++)
        f[i] = cmd[i];
    f[i] = 0;
    if (q == ' ' && cmd[i] == ' ' && !ext_of(f)) {
        fstrncpy(f, cmd, sizeof(sd_f));            /* C:\Eigene Dateien\... */
        if (!is_file(f))
            return 0;
    }
    if (!(e = ext_of(f)))
        return 0;
    for (x = k_exts; *x; x += 4) {
        for (k = 0; k < 3 && (e[k] & 0xDF) == x[k]; k++)
            ;
        if (k == 3 && !e[3])
            return 0;
    }
    if (assoc(f)) {
        *out = sx_cmd;
        return 1;
    }
    return is_file(f) ? 31 : 0;
}
WORD API ShellExecute(HWND h, LPCSTR op, LPCSTR file, LPCSTR par, LPCSTR dir, short show)
{
    WORD n;
    (void)h; (void)op; (void)dir;
    if (!file)
        return 2;
    if (exe_like(file)) {
        fstrncpy(sx_cmd, file, FAPI_PATHLEN);
        if (par && *par) {
            n = fstrlen(sx_cmd);
            sx_cmd[n++] = ' ';
            fstrncpy(sx_cmd + n, par, sizeof(sx_cmd) - n);
        }
    } else if (dde_doc(file))
        return HI_NONE;
    else if (!assoc(file))
        return 31;                              /* SE_ERR_NOASSOC        */
    return WinExec(sx_cmd, show);
}
WORD API FindExecutable(LPCSTR file, LPCSTR dir, LPSTR res)
{
    (void)dir;
    if (exe_like(file)) {
        fstrncpy(res, file, FAPI_PATHLEN);
        return HI_NONE;
    }
    if (!shell_assoc(file, res, FAPI_PATHLEN)) {
        res[0] = 0;
        return 31;
    }
    return HI_NONE;
}

/* SHELL.FindEnvironmentString: Wert einer Variablen (oder NULL) */
LPSTR API FindEnvironmentString(LPCSTR name)
{
    static char nm[32], val[256];
    short i;
    for (i = 0; i < 31 && name && name[i]; i++)
        nm[i] = name[i];
    nm[i] = 0;
    if (!i || NK_FAILED(DosGetEnv(nm, val, sizeof(val))))
        return 0;
    return (LPSTR)val;
}

/* ---- fuer Excel/Word (Office 4.x) ---------------------------------- */
short API GetKeyState(short vk);
void API GetKeyboardState(BYTE FAR *k)
{
    short i;
    for (i = 0; i < 256; i++)
        k[i] = (BYTE)(GetKeyState(i) >> 8 ? 0x80 : 0) | (BYTE)(GetKeyState(i) & 1);
}
/* Tastenstand des Programms selbst setzen: gilt fuer GetKeyState, bis es die
   naechste Taste oder Maustaste abholt (user_get_msg). TMaskEdit (Delphi)
   schickt sich so Umschalt+Strg+Pfeil und lief ohne in eine Endlosschleife */
static BYTE __far ks_tab[256];
extern BYTE ks_own;
short ks_get(short vk)
{
    BYTE b = vk >= 0 && vk < 256 ? ks_tab[vk] : 0;
    return ((b & 0x80) ? 0x8000 : 0) | (b & 1);
}
void API SetKeyboardState(BYTE FAR *k)
{
    if (cur_task < 0)
        return;
    fmemcpy(ks_tab, k, 256);
    ks_own = (BYTE)(cur_task + 1);
}
BOOL API GetInputState(void) { return 0; }
BOOL API IsCharUpper(BYTE c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7);
}
WORD API AnsiLowerBuff(LPSTR s, WORD n)
{
    WORD i;
    for (i = 0; i < n; i++) {
        BYTE c = s[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7))
            s[i] = c + 32;
    }
    return n;
}
short API GetRgnBox(WORD h, LPRECT r);
void API ValidateRect(HWND h, const RECT FAR *r);
void API ValidateRgn(HWND h, WORD rgn)
{
    static RECT vr;
    if (!rgn) { ValidateRect(h, 0); return; }
    if (GetRgnBox(rgn, &vr))
        ValidateRect(h, &vr);
}
BOOL API GetUpdateRect(HWND h, LPRECT r, BOOL erase);
void API SetRectRgn(WORD h, short l, short t, short r, short b);
short API GetUpdateRgn(HWND h, WORD rgn, BOOL erase)
{
    static RECT ur;
    if (!GetUpdateRect(h, &ur, erase) || ur.left >= ur.right || ur.top >= ur.bottom) {
        SetRectRgn(rgn, 0, 0, 0, 0);
        return 1;                               /* NULLREGION          */
    }
    SetRectRgn(rgn, ur.left, ur.top, ur.right, ur.bottom);
    return 2;
}
/* ungueltigen Bereich des Fensters aus der Beschneidung des DC nehmen ->
   Art des verbleibenden Ausschnitts (vorher immer SIMPLEREGION) */
short API ExcludeClipRect(HDC h, short l, short t, short r, short b);
short API GetClipBox(HDC h, LPRECT r);
BOOL  API DPtoLP(HDC h, POINT FAR *p, short n);
short API ExcludeUpdateRgn(HDC dc, HWND h)
{
    static RECT __far ur;
    if (GetUpdateRect(h, &ur, 0) && ur.left < ur.right && ur.top < ur.bottom) {
        DPtoLP(dc, (POINT FAR *)&ur, 2);
        return ExcludeClipRect(dc, ur.left, ur.top, ur.right, ur.bottom);
    }
    return GetClipBox(dc, &ur);
}
/* Tastatur: virtuelle Taste -> Zeichen (nur Buchstaben, Ziffern, Leer) */
short API ToAscii(WORD vk, WORD sc, BYTE FAR *ks, DWORD FAR *out, WORD fl)
{
    BYTE c = 0;
    int sh = ks && (ks[0x10] & 0x80), cap = ks && (ks[0x14] & 1);
    (void)sc; (void)fl;
    if (vk >= 'A' && vk <= 'Z')
        c = (BYTE)((sh != cap) ? vk : vk + 32);
    else if (vk >= '0' && vk <= '9' && !sh)
        c = (BYTE)vk;
    else if (vk == ' ' || vk == 13 || vk == 8 || vk == 27 || vk == 9)
        c = (BYTE)vk;
    if (!c)
        return 0;
    *out = c;
    return 1;
}

/* EnumProps: Rueckruf (Fenster, Name, Wert) je Eigenschaft; Name als
   Zeichenkette (fbuf) oder Atom im unteren Wort */
extern char fbuf[264];                  /* krnl.c, Arbeitspuffer         */
short API EnumProps(HWND h, DWORD proc)
{
    WORD API GlobalGetAtomName(WORD a, LPSTR s, short n);
    short r = -1;
    WORD w[4], i, k;
    if (!prop_sel || !proc || h < 0x4000u || WI(h) > NWMAX)
        return -1;
    for (i = PHEAD(WI(h)); i; i = k) {
        LPCSTR nm;
        k = PROP(i).next;               /* der Rueckruf darf entfernen   */
        if (PROP(i).atom >= 0xC000 && GlobalGetAtomName(PROP(i).atom, fbuf, 64))
            nm = (LPCSTR)fbuf;
        else
            nm = (LPCSTR)MKFP(0, PROP(i).atom);
        w[0] = h; w[1] = SELOF(nm); w[2] = OFFOF(nm); w[3] = PROP(i).val;
        r = (short)call16f((void FAR *)proc, cur_task >= 0 ? wt[cur_task].hinst : gui_ds,
                           4, (const WORD FAR *)w);
        if (!r)
            break;
    }
    return r;
}

/* aus user.c (Platz in user_TEXT) */
/* wie Windows: ein leeres Rechteck zaehlt nicht mit (PROGMAN beginnt mit
   SetRectEmpty und vereinigt dann seine Elemente) */
BOOL API UnionRect(LPRECT d, const RECT FAR *a, const RECT FAR *b)
{
    int ea = a->left >= a->right || a->top >= a->bottom;
    int eb = b->left >= b->right || b->top >= b->bottom;
    RECT r;
    if (ea && eb) {
        d->left = d->top = d->right = d->bottom = 0;
        return 0;
    }
    if (ea) { r.left = b->left; r.top = b->top; r.right = b->right; r.bottom = b->bottom; }
    else if (eb) { r.left = a->left; r.top = a->top; r.right = a->right; r.bottom = a->bottom; }
    else {
        r.left = a->left < b->left ? a->left : b->left;
        r.top = a->top < b->top ? a->top : b->top;
        r.right = a->right > b->right ? a->right : b->right;
        r.bottom = a->bottom > b->bottom ? a->bottom : b->bottom;
    }
    d->left = r.left; d->top = r.top; d->right = r.right; d->bottom = r.bottom;
    return 1;
}

/* ---- Texte (hier, weil user_TEXT auf main voll ist) ---------------- */
#define LS_N    4                       /* gemerkte Bloecke              */
static WORD __far ls_sel[LS_N];
static DWORD __far ls_id[LS_N];         /* Kennung aus w16_res_find      */
static WORD ls_next;
void ls_drop(DWORD id)                  /* Bloecke des Moduls HIWORD(id) */
{
    WORD i;
    for (i = 0; i < LS_N; i++)
        if (ls_sel[i] && HIWORD(id) == HIWORD(ls_id[i])) {
            seg_del(ls_sel[i]);
            ls_sel[i] = 0;
        }
}
short API LoadString(WORD hinst, WORD id, LPSTR buf, short n)
{
    int m = mod_of_inst(hinst);
    DWORD r;
    WORD o = 0, k, i;
    BYTE FAR *p;
    if (n <= 0)
        return 0;
    buf[0] = 0;
    r = w16_res_find(m, MKFP(0, 6), MKFP(0, (id >> 4) + 1));
    if (!r)
        return 0;
    /* die letzten Bloecke behalten: Programme holen ihre Texte beim Start
       der Reihe nach (NOTEPAD ueber 40), und jeder Aufruf oeffnete die
       Datei neu. ls_drop verwirft sie, wenn das Modul geht */
    for (i = 0; i < LS_N && (!ls_sel[i] || ls_id[i] != r); i++)
        ;
    if (i == LS_N) {
        i = ls_next;
        ls_next = (i + 1) & (LS_N - 1);
        if (ls_sel[i])
            seg_del(ls_sel[i]);
        if (!(ls_sel[i] = w16_res_load(m, r)))
            return 0;
        ls_id[i] = r;
    }
    p = MKFP(ls_sel[i], 0);
    for (k = 0; k < (id & 15); k++)
        o += p[o] + 1;
    k = p[o];
    if (k > n - 1)
        k = n - 1;
    fmemcpy(buf, p + o + 1, k);
    buf[k] = 0;
    if (w16_selfload(r))
        ls_drop(r);
    return k;
}

/* ---- Fenster aufzaehlen (aus user.c, dessen Segment ist voll) ---- */
static WORD en_w[3];
/* Rueckruf BOOL FAR PASCAL f(HWND, LPARAM) im Datensegment der Task */
static BOOL en_call(void FAR *f, HWND h, DWORD lp)
{
    WORD ds = cur_task >= 0 ? wt[cur_task].hinst : 0;
    en_w[0] = h; en_w[1] = HIWORD(lp); en_w[2] = LOWORD(lp);
    return (BOOL)call16(f, ds, 3, en_w);
}

/* oberste Fenster, vorne zuerst; aufgezaehlt wird ein Abzug der Liste,
   damit Rueckrufe Fenster anlegen oder schliessen duerfen */
static HWND __far en_list[NWMAX];
/* h nach Rang einreihen (vorne zuerst, wie GetWindow) */
static short en_add(HWND FAR *l, short n, HWND h)
{
    short k = n;
    WORD r = rk(wptr(h));
    while (k > 0 && rk(wptr(l[k - 1])) < r) {
        l[k] = l[k - 1];
        k--;
    }
    l[k] = h;
    return n + 1;
}
static short en_top(HWND FAR *l)
{
    short i, n = 0;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && !(ww[i].style & WS_CHILD) && ww[i].cls != 4)
            n = en_add(l, n, HW(i));
    return n;
}
BOOL API EnumWindows(void FAR *f, DWORD lp)
{
    short i, n = en_top(en_list);
    for (i = 0; i < n; i++)
        if (wptr(en_list[i]) && !en_call(f, en_list[i], lp))
            break;
    return 1;
}
/* DefWindowProc: Menue per Tastatur wie Windows 3.1 (R_MSG Taste.*):
   Alt+Zeichen wird WM_SYSCOMMAND/SC_KEYMENU, auch ohne eigenes Menue - der
   Editor von Delphi 1.0 reicht es an sein Hauptfenster weiter. F10 und Alt
   allein wirken erst beim Loslassen und am Hauptfenster. */
void def_key(HWND h, WORD m, WORD wp, DWORD lp)
{
    static WORD __far solo;             /* gedrueckt und nichts dazwischen */
    struct wnd FAR *w = wptr(h);
    WORD s = solo;
    solo = 0;
    if (!w)
        return;
    if (m == 0x0106) {                          /* WM_SYSCHAR            */
        if (!(lp & 0x20000000UL) || !wp || wp == 9 || wp == 27)
            return;
        if (wp == ' ' && (w->style & WS_CHILD))
            send_msg(w->parent, m, wp, lp);
        else
            send_msg(h, 0x0112, 0xF100, wp);
    } else if (m == 0x0104 && (wp == 0x12 || wp == 0x79))
        solo = wp;
    else if ((m & 1) && wp == s && s) {         /* WM_KEYUP, WM_SYSKEYUP */
        while ((w->style & WS_CHILD) && wptr(w->parent)) {
            h = w->parent;
            w = wptr(h);
        }
        send_msg(h, 0x0112, 0xF100, 0);
    }
}
DWORD mm_ticks(void);                   /* 100 Hz, mmsystem.c             */
void API GetCursorPos(POINT FAR *p);
/* Nachricht an eine Task ohne Fenster (hwnd 0), wie PostAppMessage */
BOOL API PostAppMessage(WORD task, WORD m, WORD wp, DWORD lp)
{
    struct wtask *k;
    if (!(task = task_nr(task)))
        return 0;
    k = &wt[task - 1];
    if ((WORD)(k->qt + 1) % NQ == k->qh)
        return 0;
    TQ(k)[k->qt].hwnd = 0;
    TQ(k)[k->qt].message = m;
    TQ(k)[k->qt].wParam = wp;
    TQ(k)[k->qt].lParam = lp;
    TQ(k)[k->qt].time = mm_ticks() * 10;
    GetCursorPos(&TQ(k)[k->qt].pt);
    k->qt = (k->qt + 1) % NQ;
    return 1;
}
BOOL API EnumTaskWindows(WORD task, void FAR *f, DWORD lp)
{
    short i, n = en_top(en_list);
    task = th_in(task);
    for (i = 0; i < n; i++) {
        struct wnd FAR *w = wptr(en_list[i]);
        if (w && w->task + 1 == (short)task && !en_call(f, en_list[i], lp))
            break;
    }
    return 1;
}
BOOL API EnumChildWindows(HWND par, void FAR *f, DWORD lp)
{
    short i, n = 0;
    HWND h, k;
    /* wie Windows samt Enkeln, jedes vor seinen Geschwistern darunter
       (R_USER "USER.Enum.Child"); Desktop: alle Fenster (WinSight) */
    BOOL ok = wptr(par) || (par && par == desktop);
    if (par == desktop)
        par = 0;
    for (h = ok ? sib(par, 0, 1) : 0; h && n < NWMAX; h = k) {
        en_list[n++] = h;
        if ((k = sib(h, 0, 1)) != 0)
            continue;
        while (h != par && !(k = sib(wptr(h)->parent, rk(wptr(h)), 0)))
            h = wptr(h)->parent;
        if (h == par)
            k = 0;
    }
    for (i = 0; i < n; i++)
        if (wptr(en_list[i]) && !en_call(f, en_list[i], lp))
            break;
    return 1;
}

/* ValidateRect: nur den angegebenen Teil fuer gueltig erklaeren. Der
   Aenderungsbereich ist ein Rechteck (upd): deckt r ihn ganz, ist nichts
   mehr zu zeichnen; deckt r eine ganze Seite, schrumpft er; sonst bleibt
   er (Word 6 unterklasst seine Kombinationsfelder und uebergibt dabei ein
   Rechteck in Bildschirmkoordinaten - vorher galt dann das ganze Feld als
   gezeichnet und blieb leer) */
void API ValidateRect(HWND h, const RECT FAR *r)
{
    struct wnd FAR *w = wptr(h);
    RECT FAR *u;
    if (!w || !w->need_paint)
        return;
    if (!r) {
        w->need_paint = 0;
        return;
    }
    u = &w->upd;
    if (r->left >= u->right || r->right <= u->left ||
        r->top >= u->bottom || r->bottom <= u->top)
        return;                                 /* trifft ihn nicht       */
    if (r->left <= u->left && r->right >= u->right) {
        if (r->top <= u->top && r->bottom >= u->bottom) {
            w->need_paint = 0;
            return;
        }
        if (r->top <= u->top)
            u->top = r->bottom;
        else if (r->bottom >= u->bottom)
            u->bottom = r->top;
    } else if (r->top <= u->top && r->bottom >= u->bottom) {
        if (r->left <= u->left)
            u->left = r->right;
        else if (r->right >= u->right)
            u->right = r->left;
    }
}

/* DeferWindowPos sammelt wie Windows und setzt erst in EndDeferWindowPos
   alle Lagen (vorher sofort; Excel 5 ordnet so In-Place in Word 6 seine
   Leisten und Bildlaufleisten an). Block: Anzahl, Platz, je Eintrag 7 Worte
   (Fenster, Nachfolger, x, y, cx, cy, Flags); gleiches Fenster zweimal
   wird zusammengefasst wie bei Wine (dlls/user/winpos.c, 2002) */
WORD  API GlobalReAlloc(WORD h, DWORD size, WORD flags);
WORD API BeginDeferWindowPos(short n)
{
    WORD hd, FAR *b;
    if (n < 0)
        return 0;
    if (n < 4)
        n = 4;
    if (!(hd = GlobalAlloc(0x42, 4 + (DWORD)n * 14)))
        return 0;
    b = (WORD FAR *)GlobalLock(hd);
    b[0] = 0;
    b[1] = n;
    return hd;
}
WORD API DeferWindowPos(WORD hd, HWND h, HWND after, short x, short y, short cx, short cy, WORD f)
{
    WORD FAR *b, FAR *e, i;
    if (!hd || !wptr(h) || !(b = (WORD FAR *)GlobalLock(hd)))
        return 0;
    for (i = 0; i < b[0]; i++) {
        e = b + 2 + i * 7;
        if (e[0] != h)
            continue;
        if (!(f & 0x0004)) { e[1] = after; e[6] &= ~0x0004; }   /* SWP_NOZORDER */
        if (!(f & 0x0002)) { e[2] = x; e[3] = y; e[6] &= ~0x0002; }  /* NOMOVE */
        if (!(f & 0x0001)) { e[4] = cx; e[5] = cy; e[6] &= ~0x0001; } /* NOSIZE */
        e[6] |= f & 0x00E0;                     /* FRAMECHANGED/SHOW/HIDE */
        if (!(f & 0x0010))                      /* SWP_NOACTIVATE weg  */
            e[6] &= ~0x0010;
        return hd;
    }
    if (b[0] == b[1]) {
        WORD n = b[1] + 8;
        if (!GlobalReAlloc(hd, 4 + (DWORD)n * 14, 0x42) || !(b = (WORD FAR *)GlobalLock(hd)))
            return 0;
        b[1] = n;
    }
    e = b + 2 + b[0]++ * 7;
    e[0] = h; e[1] = after; e[2] = x; e[3] = y; e[4] = cx; e[5] = cy; e[6] = f;
    return hd;
}
BOOL API EndDeferWindowPos(WORD hd)
{
    WORD FAR *b, i, n;
    if (!hd || !(b = (WORD FAR *)GlobalLock(hd)))
        return 0;
    n = b[0];
    for (i = 0; i < n; i++) {
        WORD FAR *e = (WORD FAR *)GlobalLock(hd) + 2 + i * 7;
        SetWindowPos(e[0], e[1], e[2], e[3], e[4], e[5], e[6]);
    }
    GlobalFree(hd);
    return 1;
}

/* ---- Symbol eines Fensters, Alt+Tab-Feld ---------------------------- */
WORD API GetClassWord(HWND h, short i);
WORD API LoadIcon(WORD hinst, LPCSTR nm);
BOOL API DrawIcon(HDC hdc, short x, short y, WORD ic);
BOOL API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);
HDC  API CreateCompatibleDC(HDC h);
BOOL API DeleteDC(HDC h);
HBITMAP API CreateCompatibleBitmap(HDC h, short w, short hh);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
BOOL API DeleteObject(HGDIOBJ o);
BOOL API BitBlt(HDC hd, short x, short y, short w, short h, HDC hs, short sx, short sy, DWORD rop);
BYTE rgb2c(DWORD c);
DWORD GetSysColor_c(WORD i);
#define C_FRAME 6
#define C_BTN   15

/* Klassensymbol; hat die Klasse keins, fragt Windows das Fenster mit
   WM_QUERYDRAGICON (Access 2.0 gibt sein Symbol nur so heraus). Gezeichnet
   wird aus der Hauptschleife, das Programm antwortet erst in seiner
   eigenen (DispatchMessage legt es in dicon ab und zeichnet neu) - bis
   dahin und ohne Antwort das allgemeine Symbol */
void wic_draw(HDC dc, short x, short y, struct wnd FAR *w)
{
    WORD ic = w->cls ? GetClassWord(HW(w - ww), -14) : 0;
    if (!ic && w->task >= 0)
        ic = px_icon(w->task);          /* eigenes Programm: aus der Datei */
    if (!ic) {
        if (!w->dicon && !w->internal) {
            w->dicon = 1;
            PostMessage(HW(w - ww), 0x0037, 0, 0);
        }
        ic = w->dicon;
    }
    if (ic < 2 || !DrawIcon(dc, x, y, ic))
        DrawIcon(dc, x, y, LoadIcon(0, MKFP(0, 32512)));
}

/* Fenster als Symbol: Bild und Titel in der kleinen Schrift wie Windows 3.1
   (MS Sans Serif 8; fehlt sie, die eingebaute proportionale). Lange Titel
   brechen wie dort am Leerzeichen um - bis 6.6 gab es nur eine Zeile, aus
   "Microsoft Office" wurde "Microsoft Offi" (24.12.2026). Zwei Zeilen
   passen in ICH, der Rest faellt weg. */
HFONT API CreateFont(short h, short w, short e, short o, short wt, BYTE it, BYTE ul,
                     BYTE so, BYTE cs, BYTE op, BYTE cp, BYTE q, BYTE pf, LPCSTR face);
static HFONT __far ic_font;
static const char __far ic_face[] = "MS Sans Serif";
void icon_paint(HDC dc, struct wnd FAR *w, int act)
{
    LPCSTR s = w_text(w);
    short l = w->wr.left, t = w->wr.top, n, k, z, tw, fh, i;
    int kid = (w->style & WS_CHILD) != 0;
    dc_rawfill(dc, l, t, w->wr.right, w->wr.bottom, rgb2c(GetSysColor_c(kid ? 12 : 1)));
    wic_draw(dc, (ICW - 32) / 2, 2, w);
    if (!ic_font)
        ic_font = CreateFont(-11, 0, 0, 0, 400, 0, 0, 0, 0, 0, 0, 0, 0, ic_face);
    fh = gfx_fh(ic_font);
    t += 37;
    for (z = 0; z < (dsk_wrap ? 2 : 1) && *s; z++, t += fh) {
        n = k = fstrlen(s);
        while (n > 0 && (tw = gfx_ftextw(ic_font, s, n)) > ICW - 4)
            n--;
        if (n <= 0)
            break;
        if (!z && n < k && dsk_wrap) {          /* passt nicht: Umbruch  */
            for (i = n; i > 0 && s[i] != ' ' && s[i - 1] != '-'; i--)
                ;
            if (i > 0)
                n = i, tw = gfx_ftextw(ic_font, s, n);
        }
        if (act)
            dc_rawfill(dc, l + (ICW - tw) / 2 - 2, z ? t : t - 1, l + (ICW + tw) / 2 + 2,
                       t + fh + 1, rgb2c(GetSysColor_c(2)));    /* C_ACAP */
        dc_ftext(dc, ic_font, l + (ICW - tw) / 2, t, s, n,
                 act ? rgb2c(GetSysColor_c(9)) : kid ? 0 : 15); /* C_CAPTXT */
        s += n;
        while (*s == ' ')
            s++;
    }
}

static void cs_body(HDC dc, short l, short t, short r, short b, struct wnd FAR *w)
{
    LPCSTR s = w_text(w);
    short n = fstrlen(s);
    dc_rawfill(dc, l, t, r, b, rgb2c(GetSysColor_c(C_FRAME)));
    dc_rawfill(dc, l + 2, t + 2, r - 2, b - 2, rgb2c(GetSysColor_c(C_BTN)));
    ui_bevel(dc, l + 2, t + 2, r - 2, b - 2, 0);
    wic_draw(dc, l + 16, t + (b - t - 32) / 2, w);
    while (n > 0 && gfx_ftextw(0, s, n) > r - l - 76)
        n--;
    if (n > 0)
        dc_ftext(dc, 0, l + 64, t + (b - t - gfx_fh(0)) / 2, s, n, 0);
}

/* Alt+Tab-Feld in r (Bildschirm) fuer Fenster w: im Speicher fertig
   zeichnen (neu = 1) und auf einmal kopieren. Bis 6.6 entstand es auf dem
   Bildschirm, Rahmen, Flaeche, Symbol und Text nacheinander, und das bei
   gehaltenem Alt fuenfmal je Sekunde (falls ein Programm darueber malt) -
   man sah es staendig nachzeichnen (vom Nutzer gemeldet). Fehlt der
   Speicher, wie frueher direkt. w = 0: Feld ist weg, Bitmap frei */
void cs_paint(struct wnd FAR *w, const RECT FAR *r, int neu)
{
    static HBITMAP bm;
    HDC dc, m;
    HGDIOBJ o;
    short cx, cy;
    if (!w) {
        if (bm)
            DeleteObject(bm);
        bm = 0;
        return;
    }
    if (!w->used || !(dc = GetDC(0)))
        return;
    cx = r->right - r->left;
    cy = r->bottom - r->top;
    if (!bm) {
        bm = CreateCompatibleBitmap(dc, cx, cy);
        neu = 1;
    }
    if (bm && (m = CreateCompatibleDC(dc)) != 0) {
        o = SelectObject(m, bm);
        if (neu)
            cs_body(m, 0, 0, cx, cy, w);
        BitBlt(dc, r->left, r->top, cx, cy, m, 0, 0, 0x00CC0020UL);
        SelectObject(m, o);
        DeleteDC(m);
    } else
        cs_body(dc, r->left, r->top, r->right, r->bottom, w);
    ReleaseDC(0, dc);
}

/* ---- DragObject (USER.464, wie Windows 3.1): Ziehen eines Objekts, das
   PROGMAN und der Datei-Manager benutzen. Die Schleife laeuft im Task des
   Aufrufers mit eingefangener Maus; je Bewegung fragt sie das Fenster
   unter dem Zeiger und seine Eltern bis zum Bereich (scope) mit
   WM_QUERYDROPOBJECT, das erste, das zusagt, ist das Ziel (WM_DRAGSELECT
   beim Wechsel, WM_DRAGMOVE, WM_DRAGLOOP an die Quelle); Loslassen schickt
   WM_DROPOBJECT an das Ziel, dessen Antwort zurueckkommt. Esc bricht ab.
   DRAGINFO: hWnd, hScope, wFlags, hList, hOfStruct, pt, l (18 Byte). ---- */
WORD API GlobalAlloc(WORD flags, DWORD size);
WORD API GlobalFree(WORD h);
#define WM_KEYDOWN       0x0100
#define WM_MOUSEMOVE     0x0200
#define WM_LBUTTONUP     0x0202
#define WM_DROPOBJECT    0x022A
#define WM_QUERYDROPOBJECT 0x022B
#define WM_DRAGLOOP      0x022D
#define WM_DRAGSELECT    0x022E
#define WM_DRAGMOVE      0x022F
HWND API WindowFromPoint(POINT p);
void API GetCursorPos(POINT FAR *p);
HWND cap_set(HWND h);                           /* user.c                */
static int under(HWND h, HWND scope)             /* h liegt in scope      */
{
    struct wnd FAR *w = wptr(h);
    while (w) {
        if (HW(w - ww) == scope)
            return 1;
        if (!(w->style & WS_CHILD))
            return !scope;
        w = wptr(w->parent);
    }
    return 0;
}
static HWND drag_query(HWND scope, WORD di, short x, short y)
{
    POINT p;
    HWND h;
    struct wnd FAR *w;
    WORD FAR *d = MKFP(di, 0);
    p.x = x; p.y = y;
    h = WindowFromPoint(p);
    if (!under(h, scope))
        return 0;
    for (w = wptr(h); w; ) {
        HWND q = HW(w - ww);
        int nc = x < w->cr.left || x >= w->cr.right || y < w->cr.top || y >= w->cr.bottom;
        d[5] = x - w->cr.left;
        d[6] = y - w->cr.top;
        if (send_msg(q, WM_QUERYDROPOBJECT, nc, MAKELONG(0, di)))
            return q;
        if (q == scope || !(w->style & WS_CHILD) || !(w = wptr(w->parent)))
            break;
    }
    return 0;
}
DWORD API DragObject(HWND scope, HWND h, WORD fmt, WORD hlist, WORD hof, WORD cur)
{
    static MSG msg;
    WORD di = GlobalAlloc(0x40, 18);
    WORD FAR *d;
    HWND tgt = 0, oc;
    DWORD r = 0;
    (void)cur;
    if (!di || !wptr(h))
        return 0;
    d = MKFP(di, 0);
    d[0] = h; d[1] = scope; d[2] = fmt; d[3] = hlist; d[4] = hof;
    oc = cap_set(h);
    for (;;) {
        if (!user_get_msg(&msg, 0, 0, 0, 1, 1)) {
            PostQuitMessage(msg.wParam);
            break;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == 0x1B) {     /* Esc */
            tgt = 0;
            break;
        }
        if (msg.message == WM_MOUSEMOVE || msg.message == WM_LBUTTONUP) {
            HWND n;
            static POINT p;
            GetCursorPos(&p);
            n = drag_query(scope, di, p.x, p.y);
            if (n != tgt) {
                if (tgt) send_msg(tgt, WM_DRAGSELECT, 0, MAKELONG(0, di));
                if (n) send_msg(n, WM_DRAGSELECT, 1, MAKELONG(0, di));
                tgt = n;
            }
            if (tgt)
                send_msg(tgt, WM_DRAGMOVE, 0, MAKELONG(0, di));
            send_msg(h, WM_DRAGLOOP, tgt != 0, MAKELONG(0, di));
            if (msg.message == WM_LBUTTONUP)
                break;
            continue;
        }
        if (msg.message >= 0x0100 && msg.message <= 0x0108)
            continue;                           /* Tasten verschlucken   */
        DispatchMessage(&msg);
    }
    cap_set(wptr(oc) ? oc : 0);
    if (tgt) {
        send_msg(tgt, WM_DRAGSELECT, 0, MAKELONG(0, di));
        r = send_msg(tgt, WM_DROPOBJECT, h, MAKELONG(0, di));
    }
    GlobalFree(di);
    return r;
}

#define WS_DISABLED 0x08000000UL
HWND API GetActiveWindow(void);
/* oberstes Fenster, dem h (mit allen Besitzern) gehoert */
static struct wnd FAR *root_of(HWND h)
{
    struct wnd FAR *w = wptr(h), FAR *o;
    short n;
    for (n = 0; w && n < 16; n++, w = o) {
        o = wptr((w->style & WS_CHILD) ? w->parent : w->owner);
        if (!o)
            break;
    }
    return w;
}
/* h ist aktiv geworden: beim obersten Besitzer merken (zl gilt sonst nur
   fuer Kinder) - wie "last active popup" unter Windows 3.1 */
void pop_note(HWND h)
{
    struct wnd FAR *r = root_of(h);
    if (r)
        r->zl = h;
}
static struct wnd FAR *pop_last(HWND h)
{
    struct wnd FAR *r = wptr(h), FAR *w;
    if (!r || (r->style & WS_CHILD) || r->owner)
        return 0;
    w = wptr(r->zl);
    return w && w != r && w->visible && !(w->style & (WS_CHILD | WS_DISABLED)) &&
           root_of(r->zl) == r ? w : 0;
}
/* Programm mit Hauptfenster h nach vorn holen (Alt+Tab, Task-Manager, Klick):
   aktiv wird wie unter Windows 3.1 der Dialog, der es zuletzt war, sonst
   bekam das gesperrte Hauptfenster die Tastatur, und Enter, Esc und Alt+F4
   blieben ohne Wirkung. Der Besitzer kommt mit, wird aber nicht aktiv:
   Excel holte sich dabei den Fokus aus seiner Meldung.
   -> das Fenster, das aktiv werden soll */
HWND pop_up(HWND h)
{
    struct wnd FAR *w = pop_last(h);
    HWND p;
    if (!w)
        return h;
    p = HW(w - ww);
    if (p != GetActiveWindow())         /* SWP_NOSIZE|NOMOVE|NOACTIVATE   */
        SetWindowPos(h, 0, 0, 0, 0, 0, 0x0013);
    return p;
}
/* Klick ins gesperrte Hauptfenster h -> das Fenster, das aktiv werden soll.
   Ist schon ein Fenster desselben Win16-Programms aktiv, tut Windows 3.1
   nichts weiter (R_MSG "Oben.Klick.gesperrt*"): Words offene Aufklappliste
   (ohne Besitzer) blieb sonst hinter dem Dialog liegen (30.12.2026) */
HWND pop_click(HWND h)
{
    struct wnd FAR *a = wptr(GetActiveWindow());
    MessageBeep_c();
    if (a && !(a->style & WS_DISABLED) && a->task >= 0 && a->task == wptr(h)->task)
        return 0;
    return pop_up(h);
}
HWND API GetLastActivePopup(HWND h)
{
    struct wnd FAR *w = pop_last(h);
    return w ? HW(w - ww) : h;
}
/* SetFocus(h) lehnt Windows 3.1 ab, wenn h oder ein Fenster darueber (bis
   zum obersten) gesperrt oder ein Symbol ist (in Windows 3.11 geprueft).
   Excel ruft es beim Zurueckkommen (WM_ACTIVATEAPP) fuer ein Feld seines
   gesperrten Hauptfensters - seine Meldung verlor dadurch die Tastatur */
int foc_off(struct wnd FAR *w)
{
    short n;
    for (n = 0; w && n < 64; n++) {
        if (w->style & (WS_DISABLED | 0x20000000UL))    /* WS_MINIMIZE */
            return 1;
        if (!(w->style & WS_CHILD))
            break;
        w = wptr(w->parent);
    }
    return 0;
}
/* Symbol h wiederherstellen, aus der Hauptschleife (Alt+Tab, Strg+Umschalt+
   Esc): wie beim Doppelklick bittet WM_SYSCOMMAND das Programm darum.
   ShowWindow geht hier nicht: ohne laufenden Task wird WM_QUERYOPEN nur
   eingereiht, die Antwort 0 galt als Ablehnung, und das Symbol blieb ein
   Symbol -> 1, wenn h eines war */
int icon_open(HWND h)
{
    struct wnd FAR *w = wptr(h);
    if (!w || !(w->style & 0x20000000UL))
        return 0;
    PostMessage(h, 0x0112, 0xF120, 0);          /* SC_RESTORE            */
    return 1;
}

/* Strg+Umschalt+Esc (KEY_TASKMGR vom Kernel): Task-Manager nach vorn
   oder starten. Liest die GUI die Taste nicht binnen 3 s (haengt), nimmt
   der Kernel den Text-Task-Manager TASKMAN */
static const char __far k_tmcls[] = "TaskMgr";
static const char __far k_tmexe[] = "TASKMGR.EXE";
short API GetClassName(HWND h, LPSTR s, short n);
BOOL API BringWindowToTop(HWND h);
BOOL API ShowWindow(HWND h, short cmd);
WORD API WinExec(LPCSTR cmd, WORD show);
void taskmgr_key(void)
{
    short k;
    char cn[12];
    for (k = 0; k < ww_top; k++) {
        struct wnd FAR *w = &ww[k];
        if (w->used && !(w->style & WS_CHILD) && GetClassName(HW(k), cn, sizeof(cn)) &&
            !fstricmp(cn, k_tmcls)) {
            if (icon_open(HW(k)))
                return;
            BringWindowToTop(HW(k));
            return;
        }
    }
    WinExec(k_tmexe, 1);
}

/* Rechtecke (aus user.c, dessen Segment ist voll) */
/* ---- Schlange (aus user.c, dessen Segment ist voll) ----------------- */
void API PostQuitMessage(short code)
{
    if (cur_task >= 0) {
        wt[cur_task].quit = 1;
        wt[cur_task].quitcode = code;
    }
}
/* warten, bis eine Nachricht da ist (ohne sie zu nehmen) */
void API WaitMessage(void)
{
    static MSG wm_tmp;
    user_get_msg(&wm_tmp, 0, 0, 0, 0, 1);
}
/* Bits wie GetQueueStatus: Hochwort = was in der Schlange liegt; ohne
   eigene Buchfuehrung je Art: liegt etwas an, alle erfragten Bits */
DWORD API GetQueueStatus(WORD fl)
{
    int t = cur_task;
    if (t < 0)
        return 0;
    if (wt[t].qh != wt[t].qt || user_task_has_work(t))
        return ((DWORD)fl << 16) | fl;
    return 0;
}

/* ---- Rechtecke, Zeichen (aus user.c, dessen Segment ist voll) ------- */
void API SetRect(LPRECT r, short l, short t, short rr, short b) { r->left = l; r->top = t; r->right = rr; r->bottom = b; }
void API SetRectEmpty(LPRECT r) { r->left = r->top = r->right = r->bottom = 0; }
void API CopyRect(LPRECT d, const RECT FAR *s) { *d = *s; }
BOOL API IsRectEmpty(const RECT FAR *r) { return r->left >= r->right || r->top >= r->bottom; }
BOOL API PtInRect(const RECT FAR *r, POINT p) { return p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom; }
void API OffsetRect(LPRECT r, short x, short y) { r->left += x; r->right += x; r->top += y; r->bottom += y; }
void API InflateRect(LPRECT r, short x, short y) { r->left -= x; r->right += x; r->top -= y; r->bottom += y; }
BOOL API IntersectRect(LPRECT d, const RECT FAR *a, const RECT FAR *b)
{
    d->left = a->left > b->left ? a->left : b->left;
    d->top = a->top > b->top ? a->top : b->top;
    d->right = a->right < b->right ? a->right : b->right;
    d->bottom = a->bottom < b->bottom ? a->bottom : b->bottom;
    if (d->left >= d->right || d->top >= d->bottom) {
        d->left = d->top = d->right = d->bottom = 0;
        return 0;
    }
    return 1;
}
/* Fenster geht: seine wartenden Nachrichten verfallen (Windows raeumt die
   Schlange beim Zerstoeren). Die Platznummer - und damit der Griff - wird
   gleich wieder vergeben: Firm Plan 32 schloss den naechsten Dialog mit dem
   CM_RELEASE des vorigen (26.12.2026). Griff 1 verwirft user_get_msg.
   Ebenso seine Zeitgeber: der des beendeten Objekt-Managers traf den
   naechsten und schloss ihn mitten in der Arbeit */
void q_purge(HWND h)
{
    struct wnd FAR *w = wptr(h);
    int t = w ? w->task : -1;
    struct wtask *k;
    WORD i;
    for (i = 0; h && i < NTIM; i++)
        if (utm[i].h == h)
            utm[i].ms = 0;
    if (t < 0 || !wt[t].used)
        return;
    k = &wt[t];
    for (i = k->qh; i != k->qt; i = (i + 1) % NQ)
        if (TQ(k)[i].hwnd == h) {
            if (TQ(k)[i].message == 0x0012 && !k->quit) {
                k->quit = 1;            /* WM_QUIT an das eigene Haupt-  */
                k->quitcode = TQ(k)[i].wParam;  /* fenster gilt trotzdem  */
            }                           /* (News Xpress endete nie)       */
            TQ(k)[i].hwnd = 1;
            TQ(k)[i].message = 0;
        }
}

/* DrawText wie Windows 3.1: mit der Schrift des DC gemessen, mehrere
   Zeilen (CR/LF), DT_WORDBREAK bricht an Leerzeichen um, DT_CALCRECT
   liefert Breite und Hoehe aller Zeilen (Word baut seine Meldungen damit
   - vorher immer eine Zeile, die Meldung ragte ueber den Bildschirm),
   '&' unterstreicht den naechsten Buchstaben (ausser DT_NOPREFIX),
   Tabulatoren (DT_EXPANDTABS) auf 8 Zeichen */
DWORD API GetTextExtent(HDC h, LPCSTR s, short n);
BOOL  API GetTextMetrics(HDC h, void FAR *tm);
DWORD API MoveTo(HDC h, short x, short y);
BOOL  API LineTo(HDC h, short x, short y);
#define DTL_MAX 1024                    /* laengste Zeile (vorher 160)   */
DWORD API GetTabbedTextExtent(HDC dc, LPCSTR s, short n, short nt, short FAR *tabs);
static short dt_line(LPCSTR s, short n, WORD fmt, char FAR *o, short FAR *ul)
{
    short i, k = 0;
    *ul = -1;
    for (i = 0; i < n && k < DTL_MAX - 8; i++) {
        char c = s[i];
        if (c == '&' && !(fmt & 0x800)) {
            if (i + 1 < n && s[i + 1] == '&') { o[k++] = '&'; i++; }
            else *ul = k;
            continue;
        }
        o[k++] = c;
    }
    return k;
}
/* Breite einer Zeile; tw > 0: Tabulatoren alle tw Punkte */
static short dt_ext(HDC dc, LPCSTR s, short n, short tw)
{
    return LOWORD(tw ? GetTabbedTextExtent(dc, s, n, 1, (short FAR *)&tw) : GetTextExtent(dc, s, n));
}
/* Zeile ausgeben, Stuecke zwischen Tabulatoren je einzeln (beschnitten) */
static void dt_out(HDC dc, short x, short y, LPCSTR s, short n, short tw, WORD opt, LPRECT r)
{
    short a = 0, i;
    for (i = 0; i <= n; i++)
        if (i == n || (tw && s[i] == '\t')) {
            if (i > a)
                ExtTextOut(dc, x + dt_ext(dc, s, a, tw), y, opt, r, s + a, i - a, 0);
            a = i + 1;
        }
}
/* DrawText wie Windows 3.1 (R_TXT): DT_EXPANDTABS alle 8 (DT_TABSTOP:
   Hochbyte) mittlere Zeichenbreiten. DT_WORDBREAK: passt das Leerzeichen
   am Umbruch noch in die Zeile, gehoert es zu ihr, sonst beginnt die
   naechste Zeile damit (DT_CALCRECT zaehlt es dann trotzdem zur Breite);
   ein zu langes Wort wird nicht geteilt. Zentriert wird abgerundet. */
short API DrawText(HDC dc, LPCSTR s, short n, LPRECT r, WORD fmt)
{
    static char __far lb[DTL_MAX];
    short tm[16], lh, y, wmax = 0, maxw = r->right - r->left, total = 0, tw = 0;
    BYTE single, wrap;
    if (fmt & 0x80) {                           /* DT_TABSTOP: Hochbyte  */
        tw = fmt >> 8;                          /* = Zeichen je Stopp     */
        fmt &= 0xFF;
    }
    single = (fmt & 0x20) != 0;
    wrap = (fmt & 0x10) && !single;
    if (n < 0)
        n = fstrlen(s);
    GetTextMetrics(dc, (void FAR *)tm);
    if (fmt & 0x40)                             /* DT_EXPANDTABS         */
        tw = (tw ? tw : 8) * tm[5];
    else
        tw = 0;
    lh = tm[0] + ((fmt & 0x200) ? tm[4] : 0);  /* DT_EXTERNALLEADING */
    y = r->top;
    if (single) {                               /* senkrecht nur so      */
        if (fmt & 4) y = (r->top + r->bottom - lh) / 2;
        else if (fmt & 8) y = r->bottom - lh;
    }
    do {
        short len = 0, br = -1, k, ul, w, x, spc = 0, amp = 0;
        BYTE esc = 0;
        if (single)
            len = n;
        else {
            while (len < n && s[len] != '\r' && s[len] != '\n') {
                /* '&' vor einem Buchstaben ist nicht zu sehen und zaehlt
                   nicht mit (R_TXT "calc.und*") */
                if (wrap && s[len] == '&' && !(fmt & 0x800) && !esc) {
                    amp += LOWORD(GetTextExtent(dc, "&", 1));
                    esc = 1;
                } else
                    esc = 0;
                if (wrap && len && dt_ext(dc, s, len + 1, tw) - amp > maxw) {
                    if (s[len] == ' ') {        /* passt nicht: naechste */
                        spc = LOWORD(GetTextExtent(dc, " ", 1));
                        break;                  /* Zeile beginnt damit   */
                    }
                    if (br > 0) {
                        len = br + 1;           /* mit dem Leerzeichen   */
                        break;
                    }
                }
                if (s[len] == ' ')
                    br = len;
                len++;
            }
        }
        k = dt_line(s, len, fmt, (char FAR *)lb, (short FAR *)&ul);
        w = dt_ext(dc, (LPCSTR)lb, k, tw);
        if (w + spc > wmax)
            wmax = w + spc;
        if (!(fmt & 0x400)) {
            x = (fmt & 1) ? (r->left + r->right - w) >> 1 : (fmt & 2) ? r->right - w : r->left;
            dt_out(dc, x, y, (LPCSTR)lb, k, tw, (fmt & 0x100) ? 0 : 4, r);
            if (ul >= 0 && ul < k) {
                short u0 = x + dt_ext(dc, (LPCSTR)lb, ul, tw);
                short u1 = x + dt_ext(dc, (LPCSTR)lb, ul + 1, tw);
                MoveTo(dc, u0, y + tm[1] + 1);
                LineTo(dc, u1, y + tm[1] + 1);
            }
        }
        y += lh;
        total += lh;
        s += len; n -= len;
        if (n && *s == '\r') { s++; n--; }
        if (n && *s == '\n') { s++; n--; }
    } while (n > 0 && !single);
    if (fmt & 0x400) {                          /* DT_CALCRECT           */
        r->right = r->left + wmax;              /* breiteste Zeile       */
        r->bottom = r->top + total;
    }
    return total;
}
/* WM_ACTIVATE & Co. schickt Windows an ein anderes Programm sofort, hier
   liegen sie in dessen Schlange (act_msg in user.c). Wartet es mit einem
   Filter oder in einem OLE-Aufruf, bekaeme es sie erst danach: Delphi hielt
   sein Formular fuer aktiv, gab nach "Objekt einfuegen" dem neuen Objekt
   den Fokus und deckte damit den Server zu, der sich gerade gezeigt hatte
   (Objekt-Manager, unter Windows 3.11 mitgelesen). Zustellen wie gesendet;
   Veraltetes entfaellt wie in user_get_msg */
void act_flush(int t)
{
    struct wtask *k = &wt[t];
    WORD i = k->qh, j;
    while (i != k->qt) {
        MSG FAR *q = &TQ(k)[i];
        WORD m = q->message, wp = q->wParam;
        HWND h = q->hwnd;
        DWORD lp = q->lParam;
        /* WM_ACTIVATE, WM_SETFOCUS, WM_KILLFOCUS, WM_ACTIVATEAPP, WM_NCACTIVATE */
        if (m != 0x0006 && m != 0x0007 && m != 0x0008 && m != 0x001C && m != 0x0086) {
            i = (i + 1) % NQ;
            continue;
        }
        for (j = i; j != k->qh; j = (j + NQ - 1) % NQ)
            TQ(k)[j] = TQ(k)[(j + NQ - 1) % NQ];
        k->qh = (k->qh + 1) % NQ;
        if (wptr(h) && !(m == 0x0006 && (wp ? h != GetActiveWindow() : h == GetActiveWindow())) &&
            !(m == 0x0007 && h != GetFocus()))
            send_msg(h, m, wp, lp);
        i = k->qh;
    }
}
/* Liegt noch ein WM_ACTIVATEAPP in der Schlange, bekommt das Programm es,
   bevor es selbst ein Fenster aktiviert: unter Windows kaeme es sofort. Die
   Kurzuebersicht von PowerPoint 4 hielt sich sonst fuer aktiv und gleich
   danach fuer abgemeldet (Farben weg, 31.12.2026) */
void act_apps(int t)
{
    struct wtask *k = &wt[t];
    WORD i;
    for (i = k->qh; i != k->qt; i = (i + 1) % NQ)
        if (TQ(k)[i].message == 0x001C) {
            act_flush(t);
            return;
        }
}

/* Farbnummer des Desktops; neu = 1: jetzt so gezeichnet, 0: 1, wenn das
   Gezeichnete nicht mehr stimmt. Ein Programm, das seine Palette realisiert,
   belegt auch den Platz der Desktopfarbe (PowerPoint 4 mit 256 Farben: der
   Hintergrund war gelbgruen, bis ihn etwas neu zeichnete, 31.12.2026) */
BYTE scr_mode(void);                    /* gdi.c: 1 = 256 Farben         */
static BYTE __far desk_ix, __far desk_md = 0xFF;
static DWORD __far desk_rgb, __far desk_key;
BYTE desk_chg(BYTE neu)
{
    DWORD k = GetSysColor(1);           /* COLOR_BACKGROUND              */
    BYTE m = scr_mode();
    if (!neu) {                         /* auch: naehere Farbe da (Excel */
        if (pal_rgb(desk_ix) == desk_rgb && pal_rgb(rgb2c(k)) == desk_rgb)
            return 0;                   /* mit voller Palette beendet)   */
        desk_md = 0xFF;                 /* beim Zeichnen neu waehlen     */
        return 1;
    }
    if (m != desk_md || k != desk_key || pal_rgb(desk_ix) != desk_rgb) {
        desk_md = m;
        desk_key = k;
        desk_ix = rgb2c(k);
        desk_rgb = pal_rgb(desk_ix);
    }
    return desk_ix;
}
/* pal_realize will den Platz der Desktopfarbe belegen: der Desktop zieht vor
   dem Laden des DAC auf den Platz to um (dieselbe oder naechste Farbe), sonst
   blitzte er in den Farben des Programms auf, bis er neu gezeichnet war.
   Windows 3.11 rastert ihn aus den festen Farben, dort bleibt er ohnehin
   (gemessen, 31.12.2026). desk_slot: sein
   Platz, -1: keiner (mit Muster malt ein Pinsel) */
int desk_pat(void);                     /* desk.c */
void desk_move(BYTE col);
int desk_slot(void) { return desk_md == 1 && scr_mode() == 1 && !desk_pat() ? desk_ix : -1; }
void desk_to(BYTE to)
{
    desk_ix = to;
    desk_rgb = pal_rgb(to);
    desk_move(to);
}

/* Programm des aktiven Fensters, -1: keins (WinExec in krnl.c)            */
int user_active_task(void)
{
    struct wnd FAR *w = wptr(GetActiveWindow());
    return w ? w->task : -1;
}
