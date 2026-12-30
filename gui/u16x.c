/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - USER-Ergaenzungen nach dem Umfang von Wine (docs/GUI-WIN16.md
 * "Win16 nach Wine"; Liste aus Wine-20020228 dlls/user/user.spec, X11-
 * Lizenz, nur nachgelesen - der Code ist eigener).
 *
 * Modell large mit -zc -zt0 wie k16x.c: nichts in DGROUP. Rueckrufe nur
 * ueber call16f (Argumente aus einem fernen Feld).
 *
 * Inhalt: COMM-Aufrufe (OpenComm ... ueber die COM-Geraete des Kernels),
 * die Zeichenhilfen aus dem USER von Windows 95, die 16-Bit-Programme
 * fuer Windows 95 schon benutzen (DrawEdge, DrawFrameControl, DrawState,
 * Get/SetScrollInfo, LoadImage, RegisterClassEx ...), Fenster-Kleinkram
 * und die Aufrufe, die unter Windows 3.1 nur noch nichts taten.
 */
#include "gui.h"
#include "journal.h"

/* USER/GDI, die hier gerufen werden (Definition in user*.c/gdi.c) */
WORD  API SetTimer(HWND h, WORD id, WORD ms, DWORD proc);
BOOL  API KillTimer(HWND h, WORD id);
void  API GetClientRect(HWND h, LPRECT r);
short API FillRect(HDC dc, const RECT FAR *r, HBRUSH b);
LONG  API SendMessage(HWND h, WORD m, WORD wp, DWORD lp);
HDC   API GetDC(HWND h);
HDC   API GetWindowDC(HWND h);
short API ReleaseDC(HWND h, HDC dc);
BOOL  API IsClipboardFormatAvailable(WORD fmt);
short API CountClipboardFormats(void);
void  API AdjustWindowRect(RECT FAR *r, DWORD style, BOOL menu);
WORD  API RegisterClass(void FAR *wcp);
BOOL  API GetClassInfo(WORD hinst, LPCSTR nm, void FAR *wcp);
BOOL  API InsertMenu(HMENU h, WORD pos, WORD fl, WORD id, LPCSTR s);
BOOL  API CheckMenuItem(HMENU h, WORD id, WORD fl);
HBITMAP API LoadBitmap(WORD hinst, LPCSTR name);
WORD  API LoadCursor(WORD hinst, LPCSTR id);
WORD  API CopyIcon(WORD hinst, WORD h);
WORD  API CopyCursor(WORD hinst, WORD c);
BOOL  API DestroyIcon(WORD h);
BOOL  API DestroyCursor(WORD c);
void  API SetScrollRange(HWND h, short bar, short lo, short hi, BOOL redraw);
void  API GetScrollRange(HWND h, short bar, short FAR *lo, short FAR *hi);
short API SetScrollPos(HWND h, short bar, short pos, BOOL redraw);
short API GetScrollPos(HWND h, short bar);
HWND  API GetActiveWindow(void);
HWND  API SetActiveWindow(HWND h);
BOOL  API TextOut(HDC h, short x, short y, LPCSTR s, short n);
BOOL  API BitBlt(HDC hd, short x, short y, short w, short h, HDC hs, short sx, short sy, DWORD rop);
HDC   API CreateCompatibleDC(HDC h);
BOOL  API DeleteDC(HDC h);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
HBRUSH API CreateSolidBrush(DWORD color);
DWORD API SetTextColor(HDC h, DWORD c);
short API DrawText(HDC dc, LPCSTR s, short n, LPRECT r, WORD fmt);
DWORD API GetSysColor(short i);
DWORD API MoveTo(HDC h, short x, short y);
BOOL  API LineTo(HDC h, short x, short y);
HPEN  API CreatePen(short style, short width, DWORD color);
BOOL  API DeleteObject(HGDIOBJ o);
short API GetObject(HGDIOBJ o, short n, void FAR *buf);
HBITMAP API CreateCompatibleBitmap(HDC h, short w, short hh);
HWND  API ChildWindowFromPoint(HWND h, POINT p);
short API GetWindowText(HWND h, LPSTR s, short n);
short API GetClassName(HWND h, LPSTR s, short n);
BOOL  API IsWindowVisible(HWND h);
BOOL  API IsWindowEnabled(HWND h);
HWND  API GetWindow(HWND h, WORD cmd);
void  API GetWindowRect(HWND h, LPRECT r);
short API DlgDirList(HWND d, LPSTR spec, short idl, short ids, WORD attr);
BOOL  API DlgDirSelect(HWND d, LPSTR out, short idl);
short API GetSystemMetrics(short i);
BOOL  API WriteProfileString(LPCSTR sec, LPCSTR key, LPCSTR val);
BOOL  API Polygon(HDC h, POINT FAR *p, short n);
BOOL  API Ellipse(HDC h, short l, short t, short r, short b);
BOOL  API Rectangle(HDC h, short l, short t, short r, short b);
short API SetBkMode(HDC h, short m);
WORD  API GetDlgItem(HWND p, short id);
BOOL  API ScrollWindow(HWND h, short dx, short dy, const RECT FAR *r, const RECT FAR *clip);
BOOL  API DrawIcon(HDC hdc, short x, short y, WORD h);
BOOL  API GetWindowPlacement(HWND h, void FAR *p);
BOOL  API SetWindowPlacement(HWND h, const void FAR *p);
short API GetDeviceCaps(HDC h, short i);
BOOL  API EnableMenuItem(HMENU h, WORD id, WORD fl);
BOOL  API Yield(void);
HWND  API GetTopWindow(HWND h);
WORD  API LoadIcon(WORD hinst, LPCSTR name);
HWND  API GetDesktopWindow(void);
void  API OffsetRect(LPRECT r, short dx, short dy);

static char up(char c) { return (char)(c >= 'a' && c <= 'z' ? c - 32 : c); }

/* ---- Zeitgeber, Kleinkram ------------------------------------------------ */
WORD API SetSystemTimer(HWND h, WORD id, WORD ms, DWORD proc) { return SetTimer(h, id, ms, proc); }
BOOL API KillSystemTimer(HWND h, WORD id) { return KillTimer(h, id); }
DWORD API GetTimerResolution(void) { return 1000; }
DWORD API IconSize(void) { return MAKELONG(32, 32); }
void API EndMenu(void) { if (track_busy()) track_off(); }
DWORD API UserSeeUserDo(WORD a, WORD b, WORD c, WORD d) { (void)a; (void)b; (void)c; (void)d; return 0; }
HMENU API LookupMenuHandle(HMENU h, short id) { (void)id; return h; }
WORD API GetSystemDebugState(void) { return 0; }
BOOL API ControlPanelInfo(WORD a, WORD b, LPSTR c) { (void)a; (void)b; (void)c; return 0; }
HWND API GetDesktopHwnd(void) { return desktop; }
void API SetSystemMenu(HWND h, HMENU m)
{
    struct wnd FAR *w = wptr(h);
    if (w)
        w->sysm = m;
}
WORD API SignalProc(WORD a, WORD b, WORD c, WORD d, WORD e) { (void)a; (void)b; (void)c; (void)d; (void)e; return 0; }
WORD API SignalProc32(DWORD a, DWORD b, DWORD c, WORD d) { (void)a; (void)b; (void)c; (void)d; return 0; }
void API SetEventHook(DWORD p) { (void)p; }
BOOL API EnableHardwareInput(BOOL on) { (void)on; return 1; }
void API UserYield(void) { Yield(); }
BOOL API IsUserIdle(void) { return 1; }
DWORD API GetMouseEventProc(void) { return 0; }
WORD API LoadCursorIconHandler(WORD a, WORD b, WORD c) { (void)a; (void)b; (void)c; return 0; }
WORD API LoadDIBCursorHandler(WORD a, WORD b, WORD c) { (void)a; (void)b; (void)c; return 0; }
WORD API LoadDIBIconHandler(WORD a, WORD b, WORD c) { (void)a; (void)b; (void)c; return 0; }
WORD API LoadIconHandler(WORD a, BOOL b) { (void)a; (void)b; return 0; }
BOOL API DCHook(HDC h, WORD c, DWORD d, DWORD l) { (void)h; (void)c; (void)d; (void)l; return 0; }
void API FinalUserInit(void) { }
BOOL API InitThreadInput(WORD a, WORD b) { (void)a; (void)b; return 1; }
BOOL API DrawAnimatedRects(HWND h, short id, const RECT FAR *a, const RECT FAR *b) { (void)h; (void)id; (void)a; (void)b; return 1; }
BOOL API SetWindowRgn(HWND h, WORD rgn, BOOL redraw) { (void)h; (void)rgn; (void)redraw; return 1; }
BOOL API SetMenuContextHelpId(HMENU m, DWORD id) { (void)m; (void)id; return 1; }
DWORD API GetMenuContextHelpId(HMENU m) { (void)m; return 0; }
BOOL API GetMenuItemRect(HWND h, HMENU m, WORD i, LPRECT r) { (void)h; (void)m; (void)i; (void)r; return 0; }

BOOL API AnyPopup(void)
{
    short i;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && ww[i].visible && !ww[i].internal &&
            (ww[i].style & 0x80000000UL) && ww[i].owner)
            return 1;
    return 0;
}
HWND API GetShellWindow(void) { return 0; }        /* keine Shell (vorher desktop = 0) */
HWND API GetForegroundWindow(void) { return GetActiveWindow(); }
BOOL API SetForegroundWindow(HWND h) { SetActiveWindow(h); return 1; }
BOOL API DestroyIcon32(WORD h, WORD flags)
{
    return (flags & 1) ? DestroyCursor(h) : DestroyIcon(h);
}

/* ---- Fensterrahmen, Lage ------------------------------------------------- */
void API AdjustWindowRectEx(RECT FAR *r, DWORD style, BOOL menu, DWORD ex)
{
    AdjustWindowRect(r, style, menu);
    if (ex & 0x0001UL) {                        /* WS_EX_DLGMODALFRAME    */
        r->left -= 3; r->top -= 3; r->right += 3; r->bottom += 3;
    }
}
struct wpl16 { WORD len, flags, show; POINT mn, mx; RECT nr; };
WORD API GetInternalWindowPos(HWND h, LPRECT r, POINT FAR *ic)
{
    struct wpl16 p;
    p.len = sizeof(p);
    if (!GetWindowPlacement(h, (void FAR *)&p))
        return 0;
    if (r) *r = p.nr;
    if (ic) *ic = p.mn;
    return p.show;
}
void API SetInternalWindowPos(HWND h, WORD show, LPRECT r, POINT FAR *ic)
{
    struct wpl16 p;
    p.len = sizeof(p);
    if (!GetWindowPlacement(h, (void FAR *)&p))
        return;
    p.show = show;
    if (r) p.nr = *r;
    if (ic) { p.mn = *ic; p.flags |= 1; }
    SetWindowPlacement(h, (const void FAR *)&p);
}
HWND API ChildWindowFromPointEx(HWND h, POINT p, WORD flags)
{
    HWND c = ChildWindowFromPoint(h, p);
    if (c && c != h && (((flags & 1) && !IsWindowVisible(c)) ||
                        ((flags & 2) && !IsWindowEnabled(c))))
        return h;
    return c;
}
/* naechstes Kind von parent hinter after mit Klasse/Titel (0 = egal) */
HWND API FindWindowEx(HWND parent, HWND after, LPCSTR cls, LPCSTR title)
{
    static char b[80];
    HWND c;
    if (!parent)
        parent = desktop;
    c = after ? GetWindow(after, 2) : GetWindow(parent, 5);     /* NEXT/CHILD */
    if (!after && parent == desktop)
        c = GetTopWindow(0);
    for (; c; c = GetWindow(c, 2)) {
        if (cls) {
            if (!SELOF(cls))
                ;                               /* Atom: nicht geprueft   */
            else {
                GetClassName(c, b, sizeof(b));
                if (fstricmp(b, cls))
                    continue;
            }
        }
        if (title) {
            GetWindowText(c, b, sizeof(b));
            if (fstricmp(b, title))
                continue;
        }
        return c;
    }
    return 0;
}
/* MDI anordnen (an das MDI-Client-Fenster) */
WORD API CascadeChildWindows(HWND h, WORD f) { (void)f; SendMessage(h, 0x0227, 0, 0); return 1; }
WORD API TileChildWindows(HWND h, WORD f) { SendMessage(h, 0x0226, f, 0); return 1; }
/* WM_HSCROLL/WM_VSCROLL eines MDI-Clients: Kinder verschieben */
void API ScrollChildren(HWND h, WORD msg, WORD wp, DWORD lp)
{
    short bar = msg == 0x0114 ? 0 : 1, lo, hi, pos, np, d;
    RECT r;
    GetScrollRange(h, bar, &lo, &hi);
    pos = GetScrollPos(h, bar);
    GetClientRect(h, &r);
    switch (wp) {
    case 0: np = pos - 8; break;                /* SB_LINEUP              */
    case 1: np = pos + 8; break;
    case 2: np = pos - (bar ? r.bottom : r.right); break;
    case 3: np = pos + (bar ? r.bottom : r.right); break;
    case 4: case 5: np = LOWORD(lp); break;     /* THUMB                  */
    case 6: np = lo; break;
    case 7: np = hi; break;
    default: return;
    }
    if (np < lo) np = lo;
    if (np > hi) np = hi;
    d = pos - np;
    if (!d)
        return;
    SetScrollPos(h, bar, np, 1);
    ScrollWindow(h, bar ? 0 : d, bar ? d : 0, 0, 0);
}

/* ---- Pinsel/Steuerelemente ----------------------------------------------- */
static HBRUSH sysbr[21];
HBRUSH API GetSysColorBrush(WORD i)
{
    if (i > 20)
        return 0;
    if (!sysbr[i])
        sysbr[i] = CreateSolidBrush(GetSysColor(i));
    return sysbr[i];
}
HBRUSH API GetControlBrush(HWND h, HDC dc, WORD type)
{
    HWND p = GetParent(h);
    return (HBRUSH)SendMessage(p ? p : h, 0x0019, dc, MAKELONG(h, type));  /* WM_CTLCOLOR */
}
void API FillWindow(HWND parent, HWND h, HDC dc, HBRUSH b)
{
    RECT r;
    (void)parent;
    GetClientRect(h, &r);
    FillRect(dc, &r, b);
}
void API PaintRect(HWND parent, HWND h, HDC dc, HBRUSH b, const RECT FAR *r)
{
    (void)parent; (void)h;
    FillRect(dc, r, b);
}
HDC API GetDCEx(HWND h, WORD rgn, DWORD flags)
{
    (void)rgn;
    return (flags & 1) ? GetWindowDC(h) : GetDC(h);   /* DCX_WINDOW    */
}
BOOL API SubtractRect(LPRECT d, const RECT FAR *a, const RECT FAR *b)
{
    RECT r = *a;
    if (b->top <= r.top && b->bottom >= r.bottom) {         /* ganze Hoehe */
        if (b->left <= r.left && b->right > r.left && b->right < r.right)
            r.left = b->right;
        else if (b->right >= r.right && b->left > r.left && b->left < r.right)
            r.right = b->left;
        else if (b->left <= r.left && b->right >= r.right)
            r.right = r.left;
    } else if (b->left <= r.left && b->right >= r.right) {  /* ganze Breite */
        if (b->top <= r.top && b->bottom > r.top && b->bottom < r.bottom)
            r.top = b->bottom;
        else if (b->bottom >= r.bottom && b->top > r.top && b->top < r.bottom)
            r.bottom = b->top;
    }
    *d = r;
    return r.left < r.right && r.top < r.bottom;
}

/* ---- Zwischenablage ------------------------------------------------------ */
short API GetPriorityClipboardFormat(WORD FAR *list, short n)
{
    short i, any = 0;
    for (i = 0; i < n; i++)
        if (IsClipboardFormatAvailable(list[i]))
            return list[i];
    any = CountClipboardFormats() > 0;
    return any ? -1 : 0;
}

/* ---- Dialoge: Verzeichnislisten in Kombinationsfeldern -------------------- */
/* Kombinationsfeld ueber CB_* - Win16-Nummern WM_USER + n (0x0400 + n),
   nicht die von Win32 (0x0140 + n; vorher hier benutzt, das Feld blieb
   leer) */
short API DlgDirListComboBox(HWND d, LPSTR spec, short idc, short ids, WORD attr)
{
    return dir_list(d, spec, idc, ids, attr, 1);
}
BOOL API DlgDirSelectComboBox(HWND d, LPSTR out, short idc)
{
    WORD c = GetDlgItem(d, idc);
    short i;
    if (!c || (i = (short)SendMessage(c, 0x0407, 0, 0)) < 0)   /* CB_GETCURSEL */
        return 0;
    SendMessage(c, 0x0408, i, (DWORD)out);              /* CB_GETLBTEXT    */
    if (out[0] == '[') {                                /* Verzeichnis     */
        short k;
        if (out[1] == '-') {                            /* [-c-] -> c:     */
            out[0] = out[2]; out[1] = ':'; out[2] = 0;
            return 1;
        }
        for (k = 0; out[k + 1] && out[k + 1] != ']'; k++)
            out[k] = out[k + 1];                        /* [abc] -> abc\   */
        out[k++] = '\\';
        out[k] = 0;
        return 1;
    }
    return 0;
}
BOOL API DlgDirSelectEx(HWND d, LPSTR out, short n, short idl)
{
    static char b[128];
    BOOL r = DlgDirSelect(d, b, idl);
    fstrncpy(out, b, n);
    return r;
}
BOOL API DlgDirSelectComboBoxEx(HWND d, LPSTR out, short n, short idc)
{
    static char b[128];
    BOOL r = DlgDirSelectComboBox(d, b, idc);
    fstrncpy(out, b, n);
    return r;
}

/* ---- Treiber (DefDriverProc wie die Vorgabe in Windows) ------------------ */
LONG API DefDriverProc(DWORD id, WORD h, WORD msg, DWORD a, DWORD b)
{
    (void)id; (void)h; (void)a; (void)b;
    switch (msg) {
    case 1: case 2: case 3: case 4: case 5: case 6:     /* LOAD..DISABLE   */
        return 1;
    case 9: case 10:                                    /* INSTALL/REMOVE  */
        return 1;                                       /* DRVCNF_OK       */
    }
    return 0;
}

/* ---- Klassen (WNDCLASSEX: cbSize, WNDCLASS, hIconSm) --------------------- */
WORD API RegisterClassEx(const BYTE FAR *p)
{
    return RegisterClass((void FAR *)(p + 2));
}
BOOL API GetClassInfoEx(WORD hinst, LPCSTR nm, BYTE FAR *p)
{
    if (!GetClassInfo(hinst, nm, (void FAR *)(p + 2)))
        return 0;
    *(WORD FAR *)(p + 28) = *(WORD FAR *)(p + 2 + 12);   /* hIconSm = hIcon */
    return 1;
}

/* ---- Menues -------------------------------------------------------------- */
struct mii16 { WORD cb, mask, type, state, id; HMENU sub; WORD chk, unchk; DWORD data; LPSTR text; WORD cch; };
BOOL API InsertMenuItem(HMENU m, WORD item, BOOL bypos, const struct mii16 FAR *mi)
{
    WORD fl = bypos ? 0x0400 : 0, id = 0;
    LPCSTR s = 0;
    if (mi->mask & 0x10) {                              /* MIIM_TYPE       */
        fl |= mi->type & 0x0F00;                        /* SEPARATOR, BITMAP... */
        if (!(mi->type & 0x0800))
            s = mi->text;
    }
    if (mi->mask & 1)                                   /* MIIM_STATE      */
        fl |= mi->state & 0x008B;                       /* GRAYED|DISABLED|CHECKED|HILITE */
    if (mi->mask & 2)                                   /* MIIM_ID         */
        id = mi->id;
    if ((mi->mask & 4) && mi->sub) {                    /* MIIM_SUBMENU    */
        fl |= 0x0010;                                   /* MF_POPUP        */
        id = mi->sub;
    }
    return InsertMenu(m, item, fl, id, s);
}
BOOL API CheckMenuRadioItem(HMENU m, WORD first, WORD last, WORD check, WORD bypos)
{
    WORD i, fl = bypos ? 0x0400 : 0;
    for (i = first; i <= last; i++)
        CheckMenuItem(m, i, fl | (i == check ? 0x0008 : 0));
    return 1;
}

/* ---- Bilder (LoadImage/CopyImage aus USER von Windows 95) ---------------- */
WORD API LoadImage(WORD hinst, LPCSTR name, WORD type, short cx, short cy, WORD fl)
{
    (void)cx; (void)cy; (void)fl;
    switch (type) {
    case 0: return LoadBitmap(hinst, name);             /* IMAGE_BITMAP    */
    case 1: return LoadIcon(hinst, name);
    case 2: return LoadCursor(hinst, name);
    }
    return 0;
}
WORD API CopyImage(WORD h, WORD type, short cx, short cy, WORD fl)
{
    (void)cx; (void)cy; (void)fl;
    if (type == 1)
        return CopyIcon(0, h);
    if (type == 2)
        return CopyCursor(0, h);
    if (type == 0) {                                    /* Bitmap kopieren */
        struct { short type, w, h, wb; BYTE planes, bits; DWORD bits_p; } bm;
        HDC s, d;
        HBITMAP n, os, od;
        if (!GetObject(h, sizeof(bm), (void FAR *)&bm))
            return 0;
        s = CreateCompatibleDC(0);
        d = CreateCompatibleDC(0);
        os = SelectObject(s, h);
        n = CreateCompatibleBitmap(s, bm.w, bm.h);
        od = SelectObject(d, n);
        BitBlt(d, 0, 0, bm.w, bm.h, s, 0, 0, 0x00CC0020UL);
        SelectObject(s, os);
        SelectObject(d, od);
        DeleteDC(s);
        DeleteDC(d);
        return n;
    }
    return 0;
}
BOOL API DrawIconEx(HDC dc, short x, short y, WORD ic, short cx, short cy,
                    WORD step, HBRUSH br, WORD fl)
{
    (void)cx; (void)cy; (void)step; (void)br; (void)fl;
    return DrawIcon(dc, x, y, ic);
}
struct icinfo { BOOL icon; WORD xh, yh; HBITMAP mask, color; };
BOOL API GetIconInfo(WORD ic, struct icinfo FAR *ii)
{
    if (!ic)
        return 0;
    ii->icon = 1;
    ii->xh = ii->yh = 16;
    ii->mask = ii->color = 0;
    return 1;
}
WORD API GetIconID(WORD h, DWORD type) { (void)h; (void)type; return 1; }
/* bestes Bild aus einem Symbolverzeichnis (NEWHEADER + RESDIR): wie
   LookupIconIdFromDirectory - das erste mit passender Groesse, sonst das
   erste */
WORD API LookupIconIdFromDirectoryEx(const BYTE FAR *dir, BOOL icon, short cx, short cy, WORD fl)
{
    WORD n, i;
    const BYTE FAR *e;
    (void)icon; (void)fl;
    if (!dir)
        return 0;
    n = *(const WORD FAR *)(dir + 4);
    if (!cx) cx = 32;
    if (!cy) cy = 32;
    for (i = 0; i < n; i++) {
        e = dir + 6 + i * 14;
        if (e[0] == cx && (e[1] == cy || e[1] == cy * 2))
            return *(const WORD FAR *)(e + 12);
    }
    return n ? *(const WORD FAR *)(dir + 6 + 12) : 0;
}

/* ---- Bildlaufleisten (SCROLLINFO) ---------------------------------------- */
struct sinfo { WORD cb, mask; short mn, mx; WORD page; short pos, track; };
short API SetScrollInfo(HWND h, short bar, const struct sinfo FAR *si, BOOL redraw)
{
    if (si->mask & 1)                                   /* SIF_RANGE       */
        SetScrollRange(h, bar, si->mn, si->mx, (si->mask & 4) ? 0 : redraw);
    if (si->mask & 4)                                   /* SIF_POS         */
        SetScrollPos(h, bar, si->pos, redraw);
    return GetScrollPos(h, bar);
}
BOOL API GetScrollInfo(HWND h, short bar, struct sinfo FAR *si)
{
    if (si->mask & 1)
        GetScrollRange(h, bar, &si->mn, &si->mx);
    if (si->mask & 2)                                   /* SIF_PAGE        */
        si->page = 0;
    if (si->mask & 0x14)                                /* POS/TRACKPOS    */
        si->pos = si->track = GetScrollPos(h, bar);
    return 1;
}

/* ---- Zeichnen wie Windows 95 --------------------------------------------- */
static void hline(HDC dc, short x0, short x1, short y, short col)
{
    RECT r;
    r.left = x0; r.right = x1; r.top = y; r.bottom = y + 1;
    if (x1 > x0)
        FillRect(dc, &r, GetSysColorBrush(col));
}
static void vline(HDC dc, short x, short y0, short y1, short col)
{
    RECT r;
    r.left = x; r.right = x + 1; r.top = y0; r.bottom = y1;
    if (y1 > y0)
        FillRect(dc, &r, GetSysColorBrush(col));
}
/* Farben: 20 hell (BTNHIGHLIGHT), 15 Flaeche, 16 Schatten, 7/6 dunkel
   (3.1 kennt COLOR_3DDKSHADOW nicht: Fensterrahmen = schwarz) */
#define C_HI 20
#define C_FACE 15
#define C_SH 16
#define C_DK 6
BOOL API DrawEdge(HDC dc, LPRECT rc, WORD edge, WORD fl)
{
    RECT r = *rc;
    short k;
    for (k = 0; k < 2; k++) {                   /* aussen, dann innen     */
        BYTE e = (BYTE)(k ? edge >> 2 : edge) & 3;
        short tl, br;
        if (!e)
            continue;
        if (k == 0) { tl = (e & 1) ? C_FACE : C_SH; br = (e & 1) ? C_DK : C_HI; }
        else        { tl = (e & 1) ? C_HI : C_DK; br = (e & 1) ? C_SH : C_FACE; }
        if (fl & 0x4000)                        /* BF_FLAT                */
            tl = br = C_SH;
        if (fl & 2) hline(dc, r.left, r.right, r.top, tl);
        if (fl & 1) vline(dc, r.left, r.top, r.bottom, tl);
        if (fl & 8) hline(dc, r.left, r.right, r.bottom - 1, br);
        if (fl & 4) vline(dc, r.right - 1, r.top, r.bottom, br);
        if (fl & 1) r.left++;
        if (fl & 2) r.top++;
        if (fl & 4) r.right--;
        if (fl & 8) r.bottom--;
    }
    if (fl & 0x0800)                            /* BF_MIDDLE              */
        FillRect(dc, &r, GetSysColorBrush(C_FACE));
    if (fl & 0x2000)                            /* BF_ADJUST              */
        *rc = r;
    return 1;
}
static void tri(HDC dc, short cx, short cy, short s, short dir, DWORD col)
{
    POINT p[3];
    HBRUSH b = CreateSolidBrush(col), ob;
    HPEN pn = CreatePen(0, 1, col), op;
    switch (dir) {
    case 0: p[0].x = cx - s; p[0].y = cy + s / 2; p[1].x = cx + s; p[1].y = cy + s / 2; p[2].x = cx; p[2].y = cy - s / 2; break;
    case 1: p[0].x = cx - s; p[0].y = cy - s / 2; p[1].x = cx + s; p[1].y = cy - s / 2; p[2].x = cx; p[2].y = cy + s / 2; break;
    case 2: p[0].x = cx + s / 2; p[0].y = cy - s; p[1].x = cx + s / 2; p[1].y = cy + s; p[2].x = cx - s / 2; p[2].y = cy; break;
    default: p[0].x = cx - s / 2; p[0].y = cy - s; p[1].x = cx - s / 2; p[1].y = cy + s; p[2].x = cx + s / 2; p[2].y = cy; break;
    }
    ob = SelectObject(dc, b);
    op = SelectObject(dc, pn);
    Polygon(dc, p, 3);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    DeleteObject(pn);
}
BOOL API DrawFrameControl(HDC dc, LPRECT rc, WORD type, WORD st)
{
    RECT r = *rc;
    short cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, s;
    DWORD fg = (st & 0x0100) ? GetSysColor(17) : 0;     /* INACTIVE: GRAYTEXT */
    s = (r.right - r.left < r.bottom - r.top ? r.right - r.left : r.bottom - r.top) / 4;
    if (s < 2) s = 2;
    if (type == 4 && (st & 0x1F) == 0x10) {             /* DFCS_BUTTONPUSH */
        DrawEdge(dc, &r, (st & 0x0600) ? 0x0A : 0x05, 0x080F);
        return 1;
    }
    if (type == 4 && ((st & 0x1F) == 0 || (st & 0x1F) == 1 || (st & 0x1F) == 8)) {
        HBRUSH w = GetSysColorBrush(5);                 /* Kaestchen (WINDOW) */
        DrawEdge(dc, &r, 0x0A, 0x200F);
        FillRect(dc, &r, w);
        if (st & 0x0400) {                              /* DFCS_CHECKED    */
            HPEN pn = CreatePen(0, 2, fg), op = SelectObject(dc, pn);
            MoveTo(dc, r.left + 2, cy);
            LineTo(dc, cx - 1, r.bottom - 3);
            LineTo(dc, r.right - 2, r.top + 2);
            SelectObject(dc, op);
            DeleteObject(pn);
        }
        return 1;
    }
    if (type == 4 && (st & 0x1F) == 4) {                /* Optionsfeld     */
        HBRUSH ob = SelectObject(dc, GetSysColorBrush(5));
        Ellipse(dc, r.left, r.top, r.right, r.bottom);
        if (st & 0x0400) {
            HBRUSH b = CreateSolidBrush(fg);
            SelectObject(dc, b);
            Ellipse(dc, cx - s, cy - s, cx + s, cy + s);
            SelectObject(dc, ob);
            DeleteObject(b);
        } else
            SelectObject(dc, ob);
        return 1;
    }
    DrawEdge(dc, &r, (st & 0x0200) ? 0x0A : 0x05, 0x080F);
    if (st & 0x0200) { cx++; cy++; }
    if (type == 3) {                                    /* DFC_SCROLL      */
        tri(dc, cx, cy, s, st & 3, fg);
        return 1;
    }
    if (type == 1) {                                    /* DFC_CAPTION     */
        HPEN pn = CreatePen(0, 1, fg), op = SelectObject(dc, pn);
        switch (st & 0x0F) {
        case 0:                                         /* SCHLIESSEN      */
            MoveTo(dc, cx - s, cy - s); LineTo(dc, cx + s + 1, cy + s + 1);
            MoveTo(dc, cx + s, cy - s); LineTo(dc, cx - s - 1, cy + s + 1);
            break;
        case 1:                                         /* MIN             */
            MoveTo(dc, cx - s, cy + s); LineTo(dc, cx + s, cy + s);
            break;
        case 2:                                         /* MAX             */
            Rectangle(dc, cx - s, cy - s, cx + s, cy + s);
            break;
        case 3:                                         /* WIEDERHERSTELLEN */
            Rectangle(dc, cx - s + 2, cy - s, cx + s, cy + s - 2);
            Rectangle(dc, cx - s, cy - s + 2, cx + s - 2, cy + s);
            break;
        default:
            TextOut(dc, cx - 3, cy - 7, "?", 1);
        }
        SelectObject(dc, op);
        DeleteObject(pn);
        return 1;
    }
    if (type == 2)                                      /* DFC_MENU: Pfeil */
        tri(dc, cx, cy, s, 3, fg);
    return 1;
}
BOOL API DrawCaption(HWND h, HDC dc, const RECT FAR *rc, WORD fl)
{
    static char t[80];
    RECT r = *rc;
    FillRect(dc, &r, GetSysColorBrush((fl & 1) ? 2 : 3));   /* (IN)ACTIVECAPTION */
    if (fl & 8) {                                           /* DC_TEXT       */
        GetWindowText(h, t, sizeof(t));
        SetBkMode(dc, 1);
        SetTextColor(dc, GetSysColor((fl & 1) ? 9 : 19));
        r.left += 4;
        DrawText(dc, t, -1, &r, 0x0024);                    /* VCENTER|SINGLELINE */
    }
    return 1;
}
BOOL API DrawCaptionTemp(HWND h, HDC dc, const RECT FAR *rc, WORD font, WORD icon, LPCSTR s, WORD fl)
{
    (void)font; (void)icon; (void)s;
    return DrawCaption(h, dc, rc, fl);
}
/* DrawState: Text, Bild, Symbol oder Rueckruf, ggf. grau */
BOOL API DrawState(HDC dc, HBRUSH br, DWORD proc, DWORD lp, WORD wp,
                   short x, short y, short cx, short cy, WORD fl)
{
    WORD ty = fl & 0x0F;
    (void)br;
    if (ty == 0 && proc) {                              /* DST_COMPLEX     */
        WORD w[6];
        w[0] = dc; w[1] = HIWORD(lp); w[2] = LOWORD(lp); w[3] = wp; w[4] = cx; w[5] = cy;
        return (BOOL)call16f((void FAR *)proc, cur_task >= 0 ? wt[cur_task].hinst : gui_ds, 6, w);
    }
    if (ty == 1 || ty == 2) {                           /* Text            */
        RECT r;
        short n = wp ? (short)wp : (short)fstrlen((LPCSTR)lp);
        r.left = x; r.top = y;
        r.right = x + (cx ? cx : 2000); r.bottom = y + (cy ? cy : 100);
        SetBkMode(dc, 1);
        if (fl & 0x0020) {                              /* DSS_DISABLED    */
            OffsetRect(&r, 1, 1);
            SetTextColor(dc, GetSysColor(C_HI));
            DrawText(dc, (LPCSTR)lp, n, &r, ty == 1 ? 0x0800 : 0);
            OffsetRect(&r, -1, -1);
            SetTextColor(dc, GetSysColor(C_SH));
        }
        DrawText(dc, (LPCSTR)lp, n, &r, ty == 1 ? 0x0800 : 0);  /* NOPREFIX */
        return 1;
    }
    if (ty == 3)
        return DrawIcon(dc, x, y, LOWORD(lp));
    if (ty == 4) {                                      /* Bitmap          */
        HDC m = CreateCompatibleDC(dc);
        HGDIOBJ o = SelectObject(m, LOWORD(lp));
        BitBlt(dc, x, y, cx, cy, m, 0, 0, 0x00CC0020UL);
        SelectObject(m, o);
        DeleteDC(m);
        return 1;
    }
    return 0;
}

/* ---- Meldungen ----------------------------------------------------------- */
struct mbp16 { WORD cb; HWND owner; WORD hinst; LPCSTR text, cap; DWORD style; LPCSTR icon; DWORD help, cbk, lang; };
short API MessageBoxIndirect(const struct mbp16 FAR *p)
{
    return MessageBox(p->owner, p->text, p->cap, (WORD)p->style);
}
/* FormatMessage aus einer Zeichenkette (FORMAT_MESSAGE_FROM_STRING 400h)
   mit %1..%9 (Feld von Fernzeigern), %n Zeilenende, %% */
WORD API FormatMessage(DWORD fl, LPCSTR src, WORD id, WORD lang, LPSTR buf, WORD n, DWORD FAR *args)
{
    WORD k = 0;
    (void)id; (void)lang;
    if (!(fl & 0x400) || !src || !buf || (fl & 0x100))  /* ALLOCATE_BUFFER */
        return 0;
    while (*src && k + 1 < n) {
        if (*src == '%' && src[1] >= '1' && src[1] <= '9') {
            LPCSTR a = args && !(fl & 0x200) ? (LPCSTR)args[src[1] - '1'] : 0;
            src += 2;
            if (*src == '!')                    /* !s! u. Ae. ueberspringen */
                for (src++; *src && *src != '!'; src++)
                    ;
            if (*src == '!')
                src++;
            while (a && *a && k + 1 < n)
                buf[k++] = *a++;
            continue;
        }
        if (*src == '%' && (src[1] == 'n' || src[1] == 'N')) {
            if (k + 2 < n) { buf[k++] = '\r'; buf[k++] = '\n'; }
            src += 2;
            continue;
        }
        if (*src == '%' && src[1]) {
            buf[k++] = src[1];
            src += 2;
            continue;
        }
        buf[k++] = *src++;
    }
    buf[k] = 0;
    return k;
}
BOOL API GetKeyboardLayoutName(LPSTR s)
{
    fstrncpy(s, "00000407", 9);
    return 1;
}

/* ---- Anzeige (DEVMODE ab Byte 104: Bits, Breite, Hoehe, -, Frequenz) ----- */
BOOL API EnumDisplaySettings(LPCSTR dev, DWORD i, BYTE FAR *dm)
{
    HDC dc;
    (void)dev;
    if (i)
        return 0;
    dc = GetDC(0);
    *(DWORD FAR *)(dm + 104) = (DWORD)GetDeviceCaps(dc, 12) * GetDeviceCaps(dc, 14);
    ReleaseDC(0, dc);
    *(DWORD FAR *)(dm + 108) = SCR_W;
    *(DWORD FAR *)(dm + 112) = SCR_H;
    *(DWORD FAR *)(dm + 116) = 0;
    *(DWORD FAR *)(dm + 120) = 60;
    *(DWORD FAR *)(dm + 40) = 0x5C0000UL;               /* Felder: BITS|W|H|FREQ */
    return 1;
}
LONG API ChangeDisplaySettings(const BYTE FAR *dm, DWORD fl)
{
    (void)dm; (void)fl;
    return -1;                                          /* DISP_CHANGE_FAILED */
}

/* ---- Netz (WNet: Benutzer aus LOGON, Druckwarteschlangen nicht) ---------- */
/* zwei Zeiger wie Windows 3.1 (gemessen: raeumt 8 Byte vom Stapel); mit
   drei wie in Win32 stuerzte StarOffice 4.0 beim Laden ab */
WORD API WNetGetUser(LPSTR user, WORD FAR *n)
{
    static struct { char nm[10]; char u[40]; } e;   /* ein Segment: DosGetEnv */
    WORD r;
    fstrncpy(e.nm, "USERNAME", sizeof(e.nm));
    r = fapi_sel(FAPI_GETENV, SELOF((void FAR *)&e), OFFOF((void FAR *)e.nm),
                 OFFOF((void FAR *)e.u), sizeof(e.u));
    if (NK_FAILED(r) || !e.u[0])
        return 2;                                       /* nicht angemeldet */
    if (fstrlen(e.u) + 1 > *n) {
        *n = fstrlen(e.u) + 1;
        return 3;                                       /* WN_MORE_DATA    */
    }
    fstrncpy(user, e.u, *n);
    return 0;
}
#define WN_NS 1                                         /* WN_NOT_SUPPORTED */
WORD API WNetOpenJob(LPSTR q, LPSTR t, WORD c, short FAR *h) { (void)q; (void)t; (void)c; (void)h; return WN_NS; }
WORD API WNetCloseJob(WORD h, short FAR *id, LPSTR q) { (void)h; (void)id; (void)q; return WN_NS; }
WORD API WNetAbortJob(LPSTR q, WORD id) { (void)q; (void)id; return WN_NS; }
WORD API WNetHoldJob(LPSTR q, WORD id) { (void)q; (void)id; return WN_NS; }
WORD API WNetReleaseJob(LPSTR q, WORD id) { (void)q; (void)id; return WN_NS; }
WORD API WNetCancelJob(LPSTR q, WORD id) { (void)q; (void)id; return WN_NS; }
WORD API WNetSetJobCopies(LPSTR q, WORD id, WORD c) { (void)q; (void)id; (void)c; return WN_NS; }
WORD API WNetWatchQueue(HWND h, LPSTR a, LPSTR b, WORD c) { (void)h; (void)a; (void)b; (void)c; return WN_NS; }
WORD API WNetUnwatchQueue(LPSTR q) { (void)q; return WN_NS; }
WORD API WNetLockQueueData(LPSTR a, LPSTR b, LPVOID c) { (void)a; (void)b; (void)c; return WN_NS; }
WORD API WNetUnlockQueueData(LPSTR a) { (void)a; return WN_NS; }
WORD API WNetWriteJob(WORD h, LPVOID d, WORD FAR *n) { (void)h; (void)d; (void)n; return WN_NS; }
WORD API WNetViewQueueDialog(HWND h, LPSTR d) { (void)h; (void)d; return WN_NS; }

/* ---- COMM ueber die COM-Geraete des Kernels ------------------------------ */
/* Kennung = Nummer 0-8 (COM1-9). Lesen wartet nicht (fapi_comcfg.retry
   Bit 1); der Kernel puffert nicht - was ankommt, solange niemand liest,
   haelt nur der UART (wie ohne Interrupt-Treiber). LPT ueber DosOpen. */
#define NCOMM 9                             /* ab COM5: Treiber (6.7)   */
struct dcb16 {
    BYTE id;
    WORD baud;
    BYTE bytesize, parity, stopbits;
    WORD rlstimeout, ctstimeout, dsrtimeout;
    BYTE flags1, flags2;
    char xon, xoff;
    WORD xonlim, xofflim;
    char peek, eof, evt;
    WORD txdelay;
};
static WORD cm_h[NCOMM + 3];                /* + LPT1-3 (Kennung 80h+)    */
static struct dcb16 cm_dcb[NCOMM];
static WORD cm_err[NCOMM], cm_ev[NCOMM];
static short cm_unget[NCOMM];
static struct fapi_comcfg cm_cf;
static BYTE cm_ln[NCOMM];                   /* COM_DTR | COM_RTS | COM_BREAK */

static int cm_cfg(int n, int set)
{
    return !NK_FAILED(fapi_sel(NKD_COMCTL, SELOF((void FAR *)&cm_cf), n,
                                 OFFOF((void FAR *)&cm_cf), set));
}
static int cm_ok(short id) { return id >= 0 && id < NCOMM && cm_h[id]; }
/* DTR, RTS, Break (COM_LINES, 6.8); cm_ln = was gerade gilt */
static int cm_line(short id, BYTE on, BYTE off)
{
    if (!cm_cfg(id, 0))
        return -1;
    cm_ln[id] = cm_ln[id] & ~off | on;
    cm_cf.lcr = cm_ln[id];
    return cm_cfg(id, COM_LINES) ? 0 : -1;
}

short API OpenComm(LPCSTR name, WORD inq, WORD outq)
{
    static char nm[8];
    WORD k, h, lpt;
    (void)inq; (void)outq;
    for (k = 0; k < 4 && name[k] && name[k] != ':'; k++)
        nm[k] = up(name[k]);
    nm[k] = 0;
    lpt = nm[0] == 'L';
    if (k != 4 || (nm[0] != 'C' && !lpt) || nm[3] < '1' || nm[3] > (lpt ? '3' : '9'))
        return -2;                                      /* IE_BADID        */
    k = nm[3] - '1';
    if (cm_h[lpt ? NCOMM + k : k])
        return -1;                                      /* IE_OPEN         */
    h = fapi_sel(NK_OPEN, SELOF((LPSTR)nm), OFFOF((LPSTR)nm), 0, 0);
    if (NK_FAILED(h))
        return -10;                                     /* IE_HARDWARE     */
    if (lpt) {
        cm_h[NCOMM + k] = h;
        return 0x80 + k;
    }
    cm_h[k] = h;
    cm_err[k] = cm_ev[k] = 0;
    cm_ln[k] = COM_DTR | COM_RTS;
    cm_unget[k] = -1;
    if (cm_cfg(k, 0)) {
        com_ini(k, &cm_cf.divisor, &cm_cf.lcr);         /* WIN.INI [ports] */
        cm_cf.retry = 2;                                /* Lesen ohne Warten */
        cm_cfg(k, 1);
        cm_dcb[k].id = (BYTE)k;
        cm_dcb[k].baud = cm_cf.divisor ? (WORD)(115200UL / cm_cf.divisor) : 9600;
        cm_dcb[k].bytesize = (BYTE)((cm_cf.lcr & 3) + 5);
        cm_dcb[k].stopbits = (cm_cf.lcr & 4) ? 2 : 0;
        cm_dcb[k].parity = (cm_cf.lcr & 8) ? ((cm_cf.lcr >> 4) & 3) + 1 : 0;
    }
    return k;
}
short API CloseComm(short id)
{
    WORD *p = id >= 0x80 && id < 0x83 ? &cm_h[NCOMM + id - 0x80] : cm_ok(id) ? &cm_h[id] : 0;
    if (!p || !*p)
        return -1;
    if (id < NCOMM && cm_cfg(id, 0)) {
        cm_cf.retry = 0;
        cm_cfg(id, 1);
    }
    DosClose(*p);
    *p = 0;
    return 0;
}
short API SetCommState(const struct dcb16 FAR *d)
{
    static const WORD __far cbr[16] = {                 /* CBR_110 = FF10h */
        110, 300, 600, 1200, 2400, 4800, 9600, 14400, 19200, 0, 0, 38400, 0, 0, 0, 56000 };
    WORD b = d->baud;
    if (!cm_ok(d->id) || !cm_cfg(d->id, 0))
        return -1;
    if (b >= 0xFF00u)                                   /* CBR_110 ... codes */
        b = b >= 0xFF10u && b < 0xFF20u ? cbr[b & 15] : 0;
    if (!b)
        return -12;                                     /* IE_BAUDRATE     */
    cm_cf.divisor = (WORD)(115200UL / b);
    cm_cf.lcr = (BYTE)(((d->bytesize - 5) & 3) | (d->stopbits ? 4 : 0) |
                       (d->parity && d->parity < 5 ? d->parity * 0x10 - 8 : 0));   /* O E M S */
    cm_cf.retry = 2;
    if (!cm_cfg(d->id, 1))
        return -10;
    cm_ln[d->id] = COM_DTR | COM_RTS;                   /* setzt der Kernel */
    if (d->flags1 & 0x82)                               /* fRtsDisable, fDtrDisable */
        cm_line(d->id, 0, (BYTE)((d->flags1 & 2 ? COM_RTS : 0) | (d->flags1 & 0x80 ? COM_DTR : 0)));
    cm_dcb[d->id] = *d;
    return 0;
}
short API GetCommState(short id, struct dcb16 FAR *d)
{
    if (!cm_ok(id))
        return -1;
    *d = cm_dcb[id];
    return 0;
}
struct comstat16 { BYTE status; WORD inq, outq; };
short API GetCommError(short id, struct comstat16 FAR *st)
{
    WORD e;
    if (!cm_ok(id))
        return id >= 0x80 ? 0 : -1;
    if (st) {
        st->status = 0;
        st->outq = 0;
        st->inq = cm_unget[id] >= 0;
        if (cm_cfg(id, 0) && (cm_cf.lsr & 1))
            st->inq++;
    }
    e = cm_err[id];
    cm_err[id] = 0;
    return e;
}
short API ReadComm(short id, LPSTR buf, short n)
{
    short k = 0;
    WORD r;
    if (!cm_ok(id) || n <= 0)
        return -1;
    if (cm_unget[id] >= 0) {
        buf[k++] = (char)cm_unget[id];
        cm_unget[id] = -1;
    }
    if (k < n) {
        r = fapi_sel(NK_READ, SELOF(buf), cm_h[id], OFFOF(buf) + k, n - k);
        if (NK_FAILED(r)) {
            cm_err[id] |= 0x8000;
            return -k;
        }
        k += r;
    }
    return k;
}
short API WriteComm(short id, LPCSTR buf, short n)
{
    WORD r, h = id >= 0x80 && id < 0x83 ? cm_h[NCOMM + id - 0x80] : cm_ok(id) ? cm_h[id] : 0;
    if (!h || n < 0)
        return -1;
    r = fapi_sel(NK_WRITE, SELOF(buf), h, OFFOF(buf), n);
    if (NK_FAILED(r)) {
        if (id < NCOMM) cm_err[id] |= 0x0004;           /* CE_TXFULL       */
        return -1;
    }
    return r;
}
short API TransmitCommChar(short id, char c)
{
    static char b[1];
    b[0] = c;
    return WriteComm(id, b, 1) == 1 ? 0 : -1;
}
short API UngetCommChar(short id, char c)
{
    if (!cm_ok(id))
        return -1;
    cm_unget[id] = (BYTE)c;
    return 0;
}
short API FlushComm(short id, short q)
{
    static char b[64];
    if (!cm_ok(id))
        return -1;
    if (q == 1)                                         /* Empfang leeren  */
        while (ReadComm(id, b, sizeof(b)) > 0)
            ;
    cm_unget[id] = -1;
    return 0;
}
WORD FAR * API SetCommEventMask(short id, WORD m)
{
    if (!cm_ok(id))
        return 0;
    cm_ev[id] = 0;
    (void)m;
    return &cm_ev[id];
}
WORD API GetCommEventMask(short id, WORD m)
{
    WORD e;
    if (!cm_ok(id))
        return 0;
    e = cm_ev[id] & m;
    cm_ev[id] &= ~m;
    return e;
}
short API SetCommBreak(short id) { return cm_ok(id) ? cm_line(id, COM_BREAK, 0) : -1; }
short API ClearCommBreak(short id) { return cm_ok(id) ? cm_line(id, 0, COM_BREAK) : -1; }
/* 1/2 = so tun, als waere XOFF/XON gekommen: hier haelt nie etwas an */
LONG API EscapeCommFunction(short id, short fn)
{
    if (fn == 8)
        return 0x82;                                    /* GETMAXLPT: LPT3 */
    if (fn == 9)
        return NCOMM - 1;                               /* GETMAXCOM       */
    if (!cm_ok(id))
        return 0;                                       /* wie Windows; LPT: RESETDEV */
    switch (fn) {
    case 3: return cm_line(id, COM_RTS, 0);
    case 4: return cm_line(id, 0, COM_RTS);
    case 5: return cm_line(id, COM_DTR, 0);
    case 6: return cm_line(id, 0, COM_DTR);
    case 10:                                            /* GETBASEIRQ      */
        if (id > 3 || !cm_cfg(id, 0))
            return -1;
        return MAKELONG(cm_cf.base, id & 1 ? 3 : 4);
    }
    return 0;
}
BOOL API EnableCommNotification(short id, HWND h, short in, short out)
{
    (void)h; (void)in; (void)out;
    return cm_ok(id);
}
/* "COM1:9600,n,8,1" -> DCB. Streng wie Windows (win16test comm16.c):
   COMn, dann ':' oder Leerzeichen, Baudrate Pflicht (11/15/30/60/12/24/
   48/96/19 als Kurzform wie MODE), danach Paritaet, Datenbits, Stoppbits
   durch Kommas, Leerzeichen um die Felder erlaubt, Tabulator und
   Fremdes nicht, am Ende ein Komma oder Leerzeichen. Felder, die fehlen,
   bleiben 0; fBinary und XON/XOFF wie Windows. */
static LPCSTR cd_sp(LPCSTR s)
{
    while (*s == ' ')
        s++;
    return s;
}
short API BuildCommDCB(LPCSTR s, struct dcb16 FAR *d)
{
    WORD v = 0, k;
    BYTE c, id;
    if (!s || !d)                       /* wie Windows: IE_BADID (win16test) */
        return -1;
    if (up(s[0]) != 'C' || up(s[1]) != 'O' || up(s[2]) != 'M' || s[3] < '1' || s[3] > '9'
        || (s[4] != ':' && s[4] != ' '))
        return -1;
    id = (BYTE)(s[3] - '1');
    s = cd_sp(s + 5);
    if (*s < '0' || *s > '9')
        return -1;
    for (; *s >= '0' && *s <= '9'; s++)
        v = v * 10 + (*s - '0');
    fmemset(d, 0, sizeof(*d));
    d->id = id;
    d->baud = v == 11 ? 110 : v == 15 ? 150 : v == 30 ? 300 : v == 60 ? 600 :
              v == 12 ? 1200 : v == 24 ? 2400 : v == 48 ? 4800 : v == 96 ? 9600 :
              v == 19 ? 19200 : v;
    for (k = 1; ; k++) {
        s = cd_sp(s);
        if (!*s)
            break;
        if (*s != ',')
            return -1;
        s = cd_sp(s + 1);
        if (!*s)
            break;                              /* Komma am Ende         */
        c = up(*s++);
        if (k == 1) {
            if (c == 'N') d->parity = 0;
            else if (c == 'O') d->parity = 1;
            else if (c == 'E') d->parity = 2;
            else if (c == 'M') d->parity = 3;
            else if (c == 'S') d->parity = 4;
            else return -1;
        } else if (k == 2) {
            if (c < '4' || c > '8')
                return -1;
            d->bytesize = c - '0';
        } else if (k == 3) {
            if (c == '1' && s[0] == '.' && s[1] == '5')
                d->stopbits = 1, s += 2;        /* ONE5STOPBITS          */
            else if (c == '1')
                d->stopbits = 0;
            else if (c == '2')
                d->stopbits = 2;
            else
                return -1;
        } else if (k != 4 || c != 'P')          /* ",P": Wiederholen (MODE) */
            return -1;
    }
    d->flags1 = 1;                              /* fBinary               */
    d->xon = 0x11;
    d->xoff = 0x13;
    d->xonlim = d->xofflim = 10;
    return 0;
}

/* MsgWaitForMultipleObjects (Windows 95): Objekte gibt es in Win16 nicht -
   gewartet wird auf Eingang in der Schlange oder die Frist */
DWORD API MsgWaitForMultipleObjects(DWORD n, const DWORD FAR *h, BOOL all,
                                    DWORD ms, DWORD mask)
{
    DWORD API GetQueueStatus(WORD fl);
    DWORD API GetTickCount(void);
    BOOL API Yield(void);
    DWORD t0 = GetTickCount();
    (void)h; (void)all;
    for (;;) {
        if (HIWORD(GetQueueStatus((WORD)mask)))
            return n;                           /* WAIT_OBJECT_0 + n     */
        if (ms != 0xFFFFFFFFUL && GetTickCount() - t0 >= ms)
            return 0x102;                       /* WAIT_TIMEOUT          */
        if (cur_task < 0)
            return 0x102;
        Yield();
    }
}

/* ---- Haken (SetWindowsHookEx) ----------------------------------------
   Gemerkt je Haken: Art, Prozedur, Task (0 = alle). Gerufen werden bisher
   WH_CBT mit HCBT_CREATEWND aus CreateWindowEx vor WM_NCCREATE (Access
   2.0), WH_KEYBOARD beim Abholen von Tastennachrichten (Excel 5 meldet
   ihn beim Start an) und WH_CALLWNDPROC bei jedem SendMessage (send_msg) -
   MFC 2.x
   (Cue Cards von Access 2.0) haengt so neue Fenster an ihr CWnd-Objekt;
   ohne den Aufruf fand AfxWndProc kein Objekt und lief ins Leere. Der
   zuletzt angemeldete Haken kommt zuerst, CallNextHookEx ruft den
   naechsten aelteren derselben Art. Die Kennung bleibt wie vorher
   (Excel/Word pruefen sie nur auf 0).
   Seit dem Vergleichstest R_IPC ("IPC.Hook.*", 14.12.2026) wie Windows
   3.1 auch: WH_GETMESSAGE (Get/PeekMessage, wParam = entnommen),
   WH_CBT mit ACTIVATE, SETFOCUS, MINMAX, SYSCOMMAND, DESTROYWND,
   WH_MSGFILTER/WH_SYSMSGFILTER in der Dialogschleife und CallMsgFilter,
   WH_KEYBOARD nur fuer echte Tasten (nicht fuer gepostete), WH_CALLWNDPROC
   nicht bei DispatchMessage und mit wParam 0 aus der eigenen Task;
   Unhook* melden 0 fuer unbekannte Haken. Alte Schnittstelle
   SetWindowsHook/UnhookWindowsHook ueber dieselbe Tabelle; dort gelten
   alle Haken ausser WH_MSGFILTER fuer das ganze System (24.12.2026: das
   Lernprogramm von Excel 5, CBTLIB4.DLL, sieht nur so, was Excel tut).
   own = anmeldende Task, mit ihrem Ende faellt der Haken weg. */
#define NHK 32
#define WH_CBT 5
#define HCBT_CREATEWND 3
#define WH_CALLWNDPROC 4
#define WH_KEYBOARD 2
#define WH_GETMESSAGE 3
#define WH_MSGFILTER (-1)
#define WH_SYSMSGFILTER 6
static struct { short id; WORD task, own; DWORD proc; WORD h; } __far hk[NHK];
static short hk_cur = -1;              /* gerade laufender Haken (DefHookProc) */
#define WH_JOURNALPLAYBACK 1
#define WH_JOURNALRECORD 0
extern WORD __far hk_cwp;                     /* WH_CALLWNDPROC-Haken angemeldet */
extern WORD __far hk_jr;                      /* WH_JOURNAL*-Haken angemeldet */
static WORD jp_n, jc_n;                 /* Haken PLAYBACK, RECORD             */
static DWORD jr_due;                   /* naechstes Ereignis nicht vorher (ms) */
static WORD jr_in;                     /* laeuft gerade (Task + 1)            */
static WORD hk_seq = 0x6000;

DWORD API SetWindowsHookEx(short id, DWORD proc, WORD hinst, WORD task)
{
    short i;
    (void)hinst;
    if (task && !(task = task_nr(task)))
        return 0;
    for (i = 0; i < NHK && hk[i].h; i++)
        ;
    if (i < NHK && proc) {
        hk[i].id = id;
        hk[i].task = task;
        hk[i].own = (WORD)(cur_task + 1);
        hk[i].proc = proc;
        hk[i].h = ++hk_seq;
        if (id == WH_CALLWNDPROC)
            hk_cwp++;
        if (id == WH_JOURNALPLAYBACK) {
            hk_jr++;
            jp_n++;
            jr_due = 0;
        }
        if (id == WH_JOURNALRECORD) {
            hk_jr++;
            jc_n++;
            jnl_hook_set(1);
        }
        return MAKELONG(hk[i].h, 0x6000);
    }
    return MAKELONG(++hk_seq, 0x6000);          /* voll: nur angenommen  */
}

static void hk_drop(short i)
{
    if (hk[i].id == WH_CALLWNDPROC && hk_cwp)
        hk_cwp--;
    if (hk[i].id == WH_JOURNALPLAYBACK && jp_n) {
        jp_n--;
        hk_jr--;
    }
    if (hk[i].id == WH_JOURNALRECORD && jc_n) {
        hk_jr--;
        if (!--jc_n)
            jnl_hook_set(0);
    }
    hk[i].h = 0;
}

BOOL API UnhookWindowsHookEx(DWORD hh)
{
    short i;
    for (i = 0; i < NHK; i++)
        if (hk[i].h && hk[i].h == LOWORD(hh) && HIWORD(hh) == 0x6000) {
            hk_drop(i);
            return 1;
        }
    return 0;
}

/* Task t endet: ihre Haken fallen weg wie bei Windows 3.1 (USER raeumt
   die Haken der Task beim Ende ab). Sonst blieb z. B. der WH_CBT-Haken
   von CTL3DV2 stehen, den Systeminfo (MSINFO aus Office) fuer seine
   Task anmelden kann: die naechste Task im selben Platz haette ihn
   beim Anlegen ihrer Dialoge gerufen (vermutete Ursache der
   Schutzverletzung in Systemsteuerung > Klang nach Systeminfo, vom
   Nutzer gemeldet 17.12.2026; hier nicht nachgestellt). */
void tm_task_end(int t);                /* user2.c                       */
void hook_task_end(int t)
{
    short i;
    tm_task_end(t);
    for (i = 0; i < NHK; i++)
        if (hk[i].h && (hk[i].task == (WORD)(t + 1) || hk[i].own == (WORD)(t + 1)))
            hk_drop(i);
    if (jr_in == (WORD)(t + 1))         /* im Haken beendet */
        jr_in = 0;
}

/* alte Schnittstelle (Windows 3.0): Rueckgabe wie gemessen 0 beim ersten
   Haken der Art, bei WH_MSGFILTER aber die Kennung (R_IPC, MAKEAPP bricht
   sonst ab). Gueltig wie Windows fuer alle Tasks, nur WH_MSGFILTER allein
   fuer die eigene */
DWORD API SetWindowsHook(short id, DWORD proc)
{
    DWORD h = SetWindowsHookEx(id, proc, 0,
                               id == WH_MSGFILTER ? (WORD)(cur_task + 1) : 0);
    return id == WH_MSGFILTER ? h : 0;
}

BOOL API UnhookWindowsHook(short id, DWORD proc)
{
    short i;
    for (i = 0; i < NHK; i++)
        if (hk[i].h && hk[i].id == id && hk[i].proc == proc) {
            hk_drop(i);
            return 1;
        }
    return 0;
}

/* naechster Haken der Art id, der fuer die laufende Task gilt und aelter
   ist als Kennung vor (0 = der juengste) -> Platz, -1 */
static short hk_find(short id, WORD vor)
{
    short i, b = -1;
    WORD t = (WORD)(cur_task + 1);
    for (i = 0; i < NHK; i++)
        if (hk[i].h && hk[i].id == id && (!hk[i].task || hk[i].task == t) &&
            (!vor || hk[i].h < vor) && (b < 0 || hk[i].h > hk[b].h))
            b = i;
    return b;
}

static DWORD hk_call(short i, short code, WORD wp, DWORD lp)
{
    static WORD w[4];
    WORD t = hk[i].task ? hk[i].task - 1 : (WORD)cur_task;
    short v = hk_cur;
    DWORD r;
    w[0] = (WORD)code; w[1] = wp; w[2] = HIWORD(lp); w[3] = LOWORD(lp);
    hk_cur = i;
    r = (DWORD)call16f((void FAR *)hk[i].proc,
                       t < NWT && wt[t].used ? wt[t].hinst : 0, 4, w);
    hk_cur = v;
    return r;
}

/* DefHookProc: weiter an den naechsten aelteren Haken derselben Art */
DWORD hook_next(short code, WORD wp, DWORD lp)
{
    short j;
    if (hk_cur < 0 || !hk[hk_cur].h)
        return 0;
    j = hk_find(hk[hk_cur].id, hk[hk_cur].h);
    return j >= 0 ? hk_call(j, code, wp, lp) : 0;
}

DWORD API CallNextHookEx(DWORD hh, short code, WORD wp, DWORD lp)
{
    short i, j;
    for (i = 0; i < NHK; i++)
        if (hk[i].h && hk[i].h == LOWORD(hh)) {
            j = hk_find(hk[i].id, hk[i].h);
            return j >= 0 ? hk_call(j, code, wp, lp) : 0;
        }
    return 0;
}

/* CreateWindowEx: HCBT_CREATEWND, lParam -> CBT_CREATEWND {lpcs,
   hwndInsertAfter}. Nicht 0 = Fenster nicht anlegen */
BOOL hook_cbt_create(HWND h, void FAR *cs)
{
    struct { DWORD lpcs; WORD after; } cbt_cw;
    short i = hk_find(WH_CBT, 0);
    if (i < 0)
        return 0;
    cbt_cw.lpcs = (DWORD)cs;
    cbt_cw.after = 0;
    return (WORD)hk_call(i, HCBT_CREATEWND, h, (DWORD)(void FAR *)&cbt_cw) != 0;
}

/* GetMessage/PeekMessage: WH_KEYBOARD fuer WM_KEYDOWN..WM_SYSKEYUP,
   wParam = virtuelle Taste, lParam wie die Nachricht; Code HC_ACTION (0)
   beim Entnehmen, HC_NOREMOVE (3) beim Nachsehen. Nicht 0 = Nachricht
   verwerfen (nur beim Entnehmen wirksam) */
/* gepostete Tasten (PostMessage des Programms) gehen nicht durch
   WH_KEYBOARD: ihre Zeiten merken (user.c post_msg vergibt sie je Taste
   eindeutig) */
static DWORD ak_time[8];
static BYTE ak_pos;
void hook_kbd_posted(DWORD t)
{
    ak_time[ak_pos++ & 7] = t;
}
BOOL hook_kbd(MSG FAR *msg, BOOL rem)
{
    short i;
    WORD m = msg->message;
    if (m < 0x0100 || m > 0x0105 || m == 0x0102 || m == 0x0103 ||
        (i = hk_find(WH_KEYBOARD, 0)) < 0)
        return 0;
    for (m = 0; m < 8; m++)
        if (ak_time[m] && ak_time[m] == msg->time)
            return 0;
    /* nur AX zaehlt: der Haken von WordStar fuer Windows liefert BOOL und
       laesst in DX Reste stehen - sonst galt jede Taste als verworfen */
    return (WORD)hk_call(i, rem ? 0 : 3, msg->wParam, msg->lParam) != 0 && rem;
}

/* GetMessage/PeekMessage: WH_GETMESSAGE, lParam = MSG des Programms
   (der Haken darf sie aendern), wParam = entnommen */
void hook_getmsg(MSG FAR *m, BOOL rem)
{
    short i = hk_find(WH_GETMESSAGE, 0);
    if (i >= 0)
        hk_call(i, 0, rem ? 1 : 0, (DWORD)m);
    if (rem)
        ole_menu_getmsg(m);                     /* OLE: Menuebefehl des Servers */
}

/* WH_CBT allgemein: Rueckgabe nicht 0 = verhindern */
BOOL hook_cbt(short code, WORD wp, DWORD lp)
{
    short i = hk_find(WH_CBT, 0);
    return i >= 0 && (WORD)hk_call(i, code, wp, lp) != 0;  /* nur AX   */
}

/* WH_JOURNALPLAYBACK (Lernprogramme: Microsoft CBT in Excel 5): hat die
   Task des aktiven Fensters nichts mehr in ihrer Schlange, kommt die
   naechste Eingabe vom Haken statt von Tastatur und Maus. HC_GETNEXT
   fuellt EVENTMSG und liefert die Wartezeit bis dahin (0 = jetzt),
   HC_SKIP geht zum naechsten Ereignis. WM_QUEUESYNC wird keine Nachricht,
   sondern meldet WH_CBT HCBT_QS: bis hierher ist alles verarbeitet. Echte
   Eingaben bleiben - anders als unter Windows - daneben moeglich, damit
   ein haengendes Lernprogramm die Oberflaeche nicht sperrt. */
#define HC_GETNEXT 1
#define HC_SKIP 2
#define HCBT_QS 2
#define WM_QUEUESYNC 0x0023
DWORD API GetTickCount(void);
WORD  win_task(HWND h);
void API GetCursorPos(POINT FAR *p);
extern WORD rg_ss, rg_sp;
void rg_keybd(void);
void rg_mouse(void);

/* WH_JOURNALRECORD: der juengste Haken bekommt, was die Hauptschleife an
   Tasten und Maus verteilt hat (journal.c), HC_ACTION mit EVENTMSG, in der
   Task, die ihn angemeldet hat; aeltere ruft er selbst (CallNextHookEx) */
static int rec_task(void)
{
    short i, b = -1;
    for (i = 0; i < NHK; i++)
        if (hk[i].h && hk[i].id == WH_JOURNALRECORD && (b < 0 || hk[i].h > hk[b].h))
            b = i;
    return b < 0 ? -1 : (int)hk[b].own - 1;
}
static BOOL hook_record(void)
{
    struct jnl_em ev;
    short i;
    static BYTE in;                     /* Haken holt selbst Nachrichten  */
    if (!jc_n || in || rec_task() != cur_task || !jnl_hook_next((struct jnl_em FAR *)&ev))
        return 0;
    if ((i = hk_find(WH_JOURNALRECORD, 0)) >= 0) {
        in = 1;
        hk_call(i, 0, 0, (DWORD)(void FAR *)&ev);       /* HC_ACTION      */
        in = 0;
    }
    return 1;
}

/* user_task_has_work: Task t soll ihr naechstes Ereignis abholen */
BOOL hook_jr_due(int t)
{
    HWND a = GetActiveWindow();
    if (jc_n && rec_task() == t && jnl_hook_more())
        return 1;
    return jp_n && (!a || win_task(a) == (WORD)(t + 1)) &&
           (long)(GetTickCount() - jr_due) >= 0;
}

/* user_get_msg bei leerer Schlange; 1 = Ereignis eingespeist */
BOOL hook_journal(void)
{
    struct { WORD msg, pl, ph; DWORD time; } ev;
    WORD rg[10], m;
    POINT p;
    DWORD r;
    short i = hk_find(WH_JOURNALPLAYBACK, 0);
    if (jc_n && hook_record())
        return 1;
    if (i < 0 || jr_in || !hook_jr_due(cur_task))
        return 0;
    ev.msg = ev.pl = ev.ph = 0;
    ev.time = GetTickCount();
    jr_in = (WORD)(cur_task + 1);
    r = hk_call(i, HC_GETNEXT, 0, (DWORD)(void FAR *)&ev);
    jr_in = 0;
    if (r) {
        jr_due = GetTickCount() + r;
        return 0;
    }
    jr_due = GetTickCount();
    m = ev.msg;
    for (i = 0; i < 10; i++)
        rg[i] = 0;
    rg_ss = SELOF((void FAR *)rg);
    rg_sp = OFFOF((void FAR *)rg);
    if (m >= 0x0100 && m <= 0x0105 && (m & 2) == 0) {   /* Taste */
        rg[9] = (ev.pl & 0xFF) | ((m & 1) ? 0x8000 : 0);
        rg[6] = (ev.pl >> 8) | ((ev.ph & 0x8000) ? 0x0100 : 0);
        rg_keybd();
    } else if (m >= 0x0200 && m <= 0x0209) {
        static const BYTE __far mf[10] = { 0, 2, 4, 2, 8, 0x10, 8, 0x20, 0x40, 0x20 };
        GetCursorPos(&p);
        rg[9] = 1 | mf[m - 0x0200];
        rg[6] = ev.pl - p.x;
        rg[8] = ev.ph - p.y;
        rg_mouse();
    } else if (m == WM_QUEUESYNC)
        hook_cbt(HCBT_QS, ev.pl, 0);
    if ((i = hk_find(WH_JOURNALPLAYBACK, 0)) >= 0) {
        jr_in = (WORD)(cur_task + 1);
        hk_call(i, HC_SKIP, 0, 0);
        jr_in = 0;
    }
    return 1;
}

/* Dialogschleife (MSGF_DIALOGBOX 0) und CallMsgFilter: erst
   WH_SYSMSGFILTER, dann WH_MSGFILTER; nicht 0 = erledigt */
BOOL hook_msgf(MSG FAR *m, short code)
{
    short i = hk_find(WH_SYSMSGFILTER, 0);
    if (i >= 0 && hk_call(i, code, 0, (DWORD)m))
        return 1;
    i = hk_find(WH_MSGFILTER, 0);
    return i >= 0 && hk_call(i, code, 0, (DWORD)m) != 0;
}
BOOL API CallMsgFilter(MSG FAR *m, short code) { return hook_msgf(m, code); }

/* SendMessage: WH_CALLWNDPROC mit CWPSTRUCT {lParam, wParam, message,
   hwnd}; der Haken darf die Werte aendern */
static BYTE __far cwp_in[NWT + 1];      /* je Task: laeuft gerade im Haken */
extern BYTE __far hk_cwp_skip;                       /* DispatchMessage: kein Haken   */
void hook_cwp(HWND FAR *h, WORD FAR *m, WORD FAR *wp, DWORD FAR *lp)
{
    struct { DWORD lp; WORD wp, msg, hwnd; } cwp;   /* je Task: Haken darf abgeben */
    short i;
    BYTE FAR *in = &cwp_in[cur_task + 1];
    if (hk_cwp_skip) {
        hk_cwp_skip = 0;
        return;
    }
    ole_menu_cwp(*h, *m, *wp, *lp);             /* OLE: gemeinsames Menue */
    if (!hk_cwp || *in || (i = hk_find(WH_CALLWNDPROC, 0)) < 0)
        return;
    *in = 1;                            /* Haken sendet selbst: nicht nochmal */
    cwp.lp = *lp; cwp.wp = *wp; cwp.msg = *m; cwp.hwnd = *h;
    hk_call(i, 0, 0, (DWORD)(void FAR *)&cwp);
    *lp = cwp.lp; *wp = cwp.wp; *m = cwp.msg; *h = cwp.hwnd;
    *in = 0;
}



