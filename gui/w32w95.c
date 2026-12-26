/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - USER32 und GDI32: was Programme fuer Windows 95 ausserdem
 * brauchen und was die 16-Bit-Seite kann (docs/WIN32S.md "Stand C1"). Den
 * Rest stellt win32/k32w95.c bzw. W32GDI.DLL.
 */
#include "w32.h"

WORD  API CreateRectRgn(short l, short t, short r, short b);
WORD  API GetClipRgn(HDC h);
short API CombineRgn(WORD d, WORD a, WORD b, short mode);
short API ExtSelectClipRgn(HDC h, WORD rgn, short mode);
WORD  API IsGDIObject(WORD h);
BOOL  API DeleteObject(WORD h);
HGDIOBJ API GetStockObject(short i);
HBITMAP API CreateBitmap(short w, short h, BYTE planes, BYTE bpp, const void FAR *bits);
WORD  API SelectPalette(HDC h, WORD p, WORD bg);
BOOL  API InsertMenuItem(HMENU m, WORD item, BOOL bypos, const void FAR *mi);
short API DlgDirList(HWND d, LPSTR spec, short idl, short ids, WORD attr);
short API DlgDirListComboBox(HWND d, LPSTR spec, short idc, short ids, WORD attr);
short API GetClipBox(HDC h, RECT FAR *r);
short API SaveDC(HDC h);
BOOL  API RestoreDC(HDC h, short lvl);
short API SelectClipRgn(HDC h, WORD rgn);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
HDC API ResetDC(HDC h, const void FAR *dm);
BOOL API SetMenuItemBitmaps(HMENU m, WORD pos, WORD fl, WORD bu, WORD bc);
HMENU API GetSubMenu(HMENU h, short pos);
BOOL API CheckMenuItem(HMENU h, WORD id, WORD fl);
BOOL API EnableMenuItem(HMENU h, WORD id, WORD fl);
WORD API GetMenuItemID(HMENU h, short pos);
BOOL API ModifyMenu(HMENU h, WORD pos, WORD fl, WORD id, LPCSTR s);
HDC API GetDC(HWND h);
HDC API CreateCompatibleDC(HDC h);
HBITMAP API CreateCompatibleBitmap(HDC h, short w, short hh);
BOOL API PatBlt(HDC h, short x, short y, short w, short hh, DWORD rop);
BOOL API BitBlt(HDC hd, short x, short y, short w, short h, HDC hs, short sx, short sy, DWORD rop);
DWORD API SetBkColor(HDC h, DWORD c);
BOOL API DeleteDC(HDC h);
BOOL API SetProp(HWND h, LPCSTR name, WORD v);
WORD API GetProp(HWND h, LPCSTR name);
WORD API GetMenuState(HMENU h, WORD id, WORD fl);
BOOL API DrawIcon(HDC hdc, short x, short y, WORD h);
short API GetMenuString(HMENU h, WORD id, LPSTR s, short n, WORD fl);
short API ReleaseDC(HWND w, HDC h);
BOOL  API ExitWindows(DWORD rc, WORD res);
WORD  API GetObject(HGDIOBJ o, short n, void FAR *buf);

/* ---- GDI32 -------------------------------------------------------------------- */
/* Pfade (win32/gdi/gdipath.c): nur fuer W32GDI.DLL. op wie gx_path; op 2
   liefert die Zahl der Worte in p (Platz fuer 64 KB) */
DWORD API GlobalLock(WORD h);
WORD API GlobalAlloc(WORD fl, DWORD n);
WORD API GlobalFree(WORD h);
int gx_ismf(HDC h);
int gx_isemf(HDC h);
WORD gx_path(HDC h, WORD op, WORD FAR *n);
static DWORD __far __cdecl g_W32Path(DWORD dc, DWORD op, DWORD p)
{
    WORD n = own_task(), m;
    if (op == 7) {                      /* p: Zahl der Worte, Worte       */
        GET(p, &n, 2);
        if (n > 0x7FF0 || !(m = GlobalAlloc(0x42, n * 2 + 2)))
            return 0;
        GET(p, (void FAR *)GlobalLock(m), n * 2 + 2);
        n = gx_path(LOWORD(dc), 7, (WORD FAR *)GlobalLock(m));
        GlobalFree(m);
        return n;
    }
    if (op == 8) {
        long v[2];
        WORD k[2];
        GET(p, v, 8);
        k[0] = w32_co(v[0]); k[1] = w32_co(v[1]);
        return gx_path(LOWORD(dc), 8, k);
    }
    m = gx_path(LOWORD(dc), (WORD)op, &n);
    if ((op != 2 && op != 5) || !m)
        return m;
    if (n)
        PUT(p, (void FAR *)GlobalLock(m), n * 2);
    if (op == 5) {
        GlobalFree(m);
        return n | 0x10000UL;           /* auch ein leerer Block zaehlt   */
    }
    return n;
}
/* gewaehltes Objekt: kurz ein anderes waehlen */
static DWORD __far __cdecl g_GetCurrentObject(DWORD dc, DWORD type)
{
    static const BYTE __far st[] = { 0xFF, 7, 0, 0xFF, 0xFF, 15, 13 };  /* Stift, Pinsel, Palette, Schrift */
    HDC h = LOWORD(dc);
    WORD o, t;
    if (type == 7) {                    /* Bitmap: nur Speicher-DC        */
        t = CreateBitmap(1, 1, 1, 1, 0);
        if ((o = SelectObject(h, t)) != 0)
            SelectObject(h, o);
        DeleteObject(t);
        return o;
    }
    if (type > 6 || st[(WORD)type] == 0xFF)
        return 0;
    t = GetStockObject(st[(WORD)type]);
    if (type == 5) {
        o = SelectPalette(h, t, 1);
        SelectPalette(h, o, 1);
    } else {
        o = SelectObject(h, t);
        SelectObject(h, o);
    }
    return o;
}
static DWORD __far __cdecl g_GetObjectType(DWORD h)
{
    static const BYTE __far ob[] = { 0, 1, 2, 6, 5, 7, 8, 3 };
    WORD t;
    if (HIWORD(h))
        return 13;                      /* EMF: Adresse (gdiemf.c)        */
    t = IsGDIObject(LOWORD(h));
    if (gx_ismf(LOWORD(h)))
        return gx_isemf(LOWORD(h)) ? 12 : 4;    /* OBJ_ENHMETADC, OBJ_METADC */
    if (t == 7 && g_GetCurrentObject(h, 7))
        return 10;                      /* OBJ_MEMDC                      */
    return t < 8 ? ob[t] : 0;
}
/* Clipping als umschliessendes Rechteck */
static DWORD __far __cdecl g_GetClipRgn(DWORD dc, DWORD rgn)
{
    HDC h = LOWORD(dc);
    RECT a, b;
    WORD r;
    GetClipBox(h, &a);                  /* ohne Region: derselbe Bereich  */
    if (SaveDC(h)) {
        SelectClipRgn(h, 0);
        GetClipBox(h, &b);
        RestoreDC(h, -1);
        if (a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom)
            return 0;
    }
    if (!(r = GetClipRgn(h)))
        return 0xFFFFFFFFUL;
    CombineRgn(LOWORD(rgn), r, r, 5);
    DeleteObject(r);
    return 1;
}
static DWORD __far __cdecl g_ResetDC(DWORD dc, DWORD dm)
{
    WORD n[2], s;
    HDC r;
    GET(dm + 36, n, 4);                 /* dmSize, dmDriverExtra          */
    if (n[0] > 0x400 || n[1] > 0x7000 || !(s = seg_new(n[0] + n[1] + 8)))
        return 0;
    GET(dm, MKFP(s, 0), n[0] + n[1]);
    r = ResetDC(LOWORD(dc), MKFP(s, 0));
    seg_del(s);
    return r;
}

/* ---- Menues: MENUITEMINFO --------------------------------------------------------- */
struct mii { DWORD cb, mask, type, state, id, sub, chk, unchk, data, text, cch; };
struct mii16 { WORD cb, mask, type, state, id; HMENU sub; WORD chk, unchk; DWORD data; LPSTR text; WORD cch; };
static void mii_in(DWORD p, struct mii16 FAR *o, char FAR *b, WORD n)
{
    struct mii m;
    GET(p, &m, sizeof(m));
    o->cb = sizeof(*o);
    o->mask = LOWORD(m.mask);
    o->type = LOWORD(m.type);
    o->state = LOWORD(m.state);
    o->id = LOWORD(m.id);
    o->sub = LOWORD(m.sub);
    o->chk = LOWORD(m.chk);
    o->unchk = LOWORD(m.unchk);
    o->data = m.data;
    if (o->mask & 0x40)                 /* MIIM_STRING (98)               */
        o->mask |= 0x10;
    o->text = 0;
    if (!(o->mask & 0x10))
        return;
    if (o->type & 4)
        o->text = (LPSTR)(DWORD)LOWORD(m.text);
    else if (o->type & 0x900)
        o->text = (LPSTR)m.text;
    else if (m.text)
        o->text = (LPSTR)w32_text(m.text, b, n);
}
static DWORD __far __cdecl u_InsertMenuItem(DWORD h, DWORD it, DWORD pos, DWORD p)
{
    struct mii16 m;
    char b[256];
    mii_in(p, &m, b, sizeof(b));
    if (m.type & 0x100)                 /* selbst gezeichnet: eigene Zahl */
        m.text = (LPSTR)m.data;
    if (!InsertMenuItem(LOWORD(h), LOWORD(it), LOWORD(pos), &m))
        return 0;
    if (m.mask & 8)
        SetMenuItemBitmaps(LOWORD(h), LOWORD(it), LOWORD(pos) ? 0x400 : 0, m.unchk, m.chk);
    return 1;
}
/* aendern: was fehlt, vom alten Eintrag */
static DWORD __far __cdecl u_SetMenuItemInfo(DWORD h, DWORD it, DWORD pos, DWORD p)
{
    struct mii16 m;
    char b[256];
    WORD by = LOWORD(pos) ? 0x400 : 0, st, id, fl, sub;
    mii_in(p, &m, b, sizeof(b));
    st = GetMenuState(LOWORD(h), LOWORD(it), by);
    if (st == 0xFFFF)
        return 0;
    sub = by ? GetSubMenu(LOWORD(h), LOWORD(it)) : 0;
    if (!(m.mask & (0x10 | 4 | 2))) {
        if (m.mask & 1) {
            CheckMenuItem(LOWORD(h), LOWORD(it), by | (m.state & 8));
            EnableMenuItem(LOWORD(h), LOWORD(it), by | (m.state & 3));
        }
    } else {
        fl = by;
        if (m.mask & 0x10)
            fl |= m.type & 0x0F04;
        else {
            fl |= sub ? st & 0x860 : st & 0x964;
            GetMenuString(LOWORD(h), LOWORD(it), b, sizeof(b), by);
            m.text = b;
        }
        fl |= m.mask & 1 ? m.state & 0x8B : sub ? st & 3 : st & 0x8B;
        id = m.mask & 2 ? m.id : by ? GetMenuItemID(LOWORD(h), LOWORD(it)) : LOWORD(it);
        if (m.mask & 4)
            sub = m.sub;
        if (sub) {
            fl |= 0x10;
            id = sub;
        }
        if (!ModifyMenu(LOWORD(h), LOWORD(it), fl, id, m.text))
            return 0;
    }
    if (m.mask & 8)
        SetMenuItemBitmaps(LOWORD(h), LOWORD(it), by, m.unchk, m.chk);
    return 1;
}
static DWORD __far __cdecl u_GetMenuItemInfo(DWORD h, DWORD it, DWORD pos, DWORD p)
{
    struct mii m;
    char b[256];
    WORD by = LOWORD(pos) ? 0x400 : 0, st, sub, n;
    GET(p, &m, sizeof(m));
    st = GetMenuState(LOWORD(h), LOWORD(it), by);
    if (st == 0xFFFF)
        return 0;
    sub = by ? GetSubMenu(LOWORD(h), LOWORD(it)) : 0;
    if (m.mask & 1)
        m.state = (sub ? st & 3 : st & 0x8B) | ((st & 3) ? 3 : 0);
    if (m.mask & 2)
        m.id = by ? GetMenuItemID(LOWORD(h), LOWORD(it)) : LOWORD(it);
    if (m.mask & 4)
        m.sub = sub;
    if (m.mask & 8)
        m.chk = m.unchk = 0;
    if (m.mask & 0x20)
        m.data = 0;
    if (m.mask & 0x50) {
        m.type = sub ? 0 : st & 0x964;
        if (m.type & 0x800)             /* Trennstrich: nicht grau        */
            m.state &= ~3UL;
        if (!(m.type & 0x904)) {
            n = GetMenuString(LOWORD(h), LOWORD(it), b, sizeof(b), by);
            if (m.text && m.cch) {
                if (n >= LOWORD(m.cch))
                    b[n = LOWORD(m.cch) - 1] = 0;
                PUT(m.text, b, n + 1);
            }
            m.cch = n;
        }
    }
    PUT(p, &m, sizeof(m));
    return 1;
}
static DWORD __far __cdecl u_GetMenuDefaultItem(DWORD h, DWORD pos, DWORD fl) { (void)h; (void)pos; (void)fl; return 0xFFFFFFFFUL; }

/* ---- Fenster, Bilder ------------------------------------------------------------------ */
static DWORD __far __cdecl u_SetWindowRgn(DWORD h, DWORD rgn, DWORD re)
{
    (void)h; (void)re;                  /* Fenster bleiben rechteckig; die */
    if (LOWORD(rgn))                    /* Region gehoert dem System       */
        DeleteObject(LOWORD(rgn));
    return 1;
}
static DWORD __far __cdecl u_null(DWORD a, DWORD b) { (void)a; (void)b; return 0; }
static DWORD __far __cdecl u_one(DWORD a, DWORD b, DWORD c) { (void)a; (void)b; (void)c; return 1; }
/* Farbbild und Maske: das Symbol auf Schwarz und auf Weiss gezeichnet; wo
   beide gleich sind, deckt es */
static DWORD __far __cdecl u_GetIconInfo(DWORD ic, DWORD p)
{
    DWORD o[5];
    HDC s = GetDC(0), a, b;
    WORD c, w, m, oa, ob;
    if (!LOWORD(ic)) {
        ReleaseDC(0, s);
        return 0;
    }
    a = CreateCompatibleDC(s);
    b = CreateCompatibleDC(s);
    c = CreateCompatibleBitmap(s, 32, 32);
    w = CreateCompatibleBitmap(s, 32, 32);
    m = CreateBitmap(32, 32, 1, 1, 0);
    ReleaseDC(0, s);
    if (a && b && c && w && m) {
        oa = SelectObject(a, c);
        ob = SelectObject(b, w);
        PatBlt(a, 0, 0, 32, 32, 0x00000042UL);
        PatBlt(b, 0, 0, 32, 32, 0x00FF0062UL);
        DrawIcon(a, 0, 0, LOWORD(ic));
        DrawIcon(b, 0, 0, LOWORD(ic));
        BitBlt(b, 0, 0, 32, 32, a, 0, 0, 0x00660046UL); /* SRCINVERT: durchsichtig = weiss */
        SelectObject(a, m);
        SetBkColor(b, 0xFFFFFFUL);
        BitBlt(a, 0, 0, 32, 32, b, 0, 0, 0x00CC0020UL);
        SelectObject(a, oa);
        SelectObject(b, ob);
        o[0] = 1;
        o[1] = o[2] = 16;
        o[3] = m;
        o[4] = c;
        PUT(p, o, 20);
        m = c = 0;
    } else
        p = 0;
    if (a) DeleteDC(a);
    if (b) DeleteDC(b);
    if (c) DeleteObject(c);
    if (w) DeleteObject(w);
    if (m) DeleteObject(m);
    return p != 0;
}
static DWORD dirlist(DWORD h, DWORD spec, DWORD id, DWORD st, DWORD at, BOOL combo)
{
    char b[260];
    DWORD r;
    w32_text(spec, b, sizeof(b));
    r = combo ? DlgDirListComboBox(LOWORD(h), b, LOWORD(id), LOWORD(st), LOWORD(at)) :
                DlgDirList(LOWORD(h), b, LOWORD(id), LOWORD(st), LOWORD(at));
    if (r && spec)
        PUT(spec, b, fstrlen(b) + 1);
    return r;
}
static DWORD __far __cdecl u_DlgDirList(DWORD h, DWORD s, DWORD id, DWORD st, DWORD at)
{
    return dirlist(h, s, id, st, at, 0);
}
static DWORD __far __cdecl u_DlgDirListComboBox(DWORD h, DWORD s, DWORD id, DWORD st, DWORD at)
{
    return dirlist(h, s, id, st, at, 1);
}
/* Hilfenummer eines Fensters: zwei Eigenschaften */
static const char __far hx1[] = "W95HelpLo", __far hx2[] = "W95HelpHi";
static DWORD __far __cdecl u_SetWindowContextHelpId(DWORD h, DWORD id)
{
    return SetProp(LOWORD(h), hx1, LOWORD(id)) && SetProp(LOWORD(h), hx2, HIWORD(id));
}
static DWORD __far __cdecl u_GetWindowContextHelpId(DWORD h)
{
    return GetProp(LOWORD(h), hx1) | (DWORD)GetProp(LOWORD(h), hx2) << 16;
}
static DWORD __far __cdecl u_ExitWindowsEx(DWORD fl, DWORD res) { (void)fl; (void)res; return ExitWindows(0, 0); }

#define F(name, fn, n) { name, (W32FN)fn, n }
const struct w32imp __far w32_g95tab[] = {      /* GDI32                  */
    F("GetCurrentObject", g_GetCurrentObject, 2),
    F("GetObjectType", g_GetObjectType, 1),
    F("GetClipRgn", g_GetClipRgn, 2),
    F("ResetDCA", g_ResetDC, 2),
    F("W32Path", g_W32Path, 3),
    { 0, 0, 0 }
};
const struct w32imp __far w32_u95tab[] = {      /* USER32                 */
    F("InsertMenuItemA", u_InsertMenuItem, 4),
    F("SetMenuItemInfoA", u_SetMenuItemInfo, 4),
    F("GetMenuItemInfoA", u_GetMenuItemInfo, 4),
    F("SetMenuDefaultItem", u_one, 3),
    F("GetMenuDefaultItem", u_GetMenuDefaultItem, 3),
    F("SetWindowRgn", u_SetWindowRgn, 3),
    F("GetWindowRgn", u_null, 2),
    F("GetIconInfo", u_GetIconInfo, 2),
    F("DlgDirListA", u_DlgDirList, 5),
    F("DlgDirListComboBoxA", u_DlgDirListComboBox, 5),
    F("SetWindowContextHelpId", u_SetWindowContextHelpId, 2),
    F("GetWindowContextHelpId", u_GetWindowContextHelpId, 1),
    F("UnregisterHotKey", u_null, 2),
    F("ExitWindowsEx", u_ExitWindowsEx, 2),
    { 0, 0, 0 }
};
