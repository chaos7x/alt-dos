/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s, Stufe W3 (docs/WIN32S.md): COMCTL32.DLL. Schreibt W32VTEST.LOG
 * ins aktuelle Verzeichnis; tests/win32/soll-v.txt ist dieselbe Datei aus
 * Wine 9.0 (vergleich.py). Zeilen mit # davor haengen vom System ab
 * (Schriftgroessen). Mit /S bleibt das Fenster zum Ansehen stehen.
 */
#define _WIN32_IE 0x0400
#define WINCOMMCTRLAPI
#include <stdarg.h>
#include <stddef.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>
#include <prsht.h>
#include <winver.h>

static HANDLE lf;
static HWND win;
static char last[300];                  /* Meldungen an das Hauptfenster  */

static void put(const char *s)
{
    DWORD n;
    WriteFile(lf, s, lstrlenA(s), &n, 0);
}
static void __cdecl val(const char *f, ...)
{
    char b[600];
    va_list a;
    va_start(a, f);
    wvsprintfA(b, f, a);
    va_end(a);
    lstrcatA(b, "\r\n");
    put(b);
}
static void note(const char *f, int a, int b, int c)
{
    char t[80];
    wsprintfA(t, f, a, b, c);
    if (lstrlenA(last) + lstrlenA(t) < sizeof(last) - 1)
        lstrcatA(last, t);
}
static void said(const char *n)
{
    val("%s:%s", n, last);
    last[0] = 0;
}
static void pump(void)
{
    MSG m;
    while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
}
#define S(h, m, w, l) SendMessageA(h, m, (WPARAM)(w), (LPARAM)(l))

static void sheetmsg(HWND s);
static void wizmsg(HWND s);
static LRESULT CALLBACK Main(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_COMMAND:
        note(" cmd(%d,%d)", LOWORD(w), HIWORD(w), 0);
        return 0;
    case WM_HSCROLL: case WM_VSCROLL:
        note(m == WM_HSCROLL ? " h(%d,%d)" : " v(%d,%d)", LOWORD(w), HIWORD(w), 0);
        return 0;
    case WM_NOTIFY: {
        NMHDR *n = (NMHDR *)l;
        if (n->code == UDN_DELTAPOS)
            note(" delta(%d,%d)", ((NMUPDOWN *)l)->iPos, ((NMUPDOWN *)l)->iDelta, 0);
        if (n->code == TTN_NEEDTEXTA)
            wsprintfA(((TOOLTIPTEXTA *)l)->szText, "Knopf %d", n->idFrom);
        return 0;
    }
    case WM_DRAWITEM:
        note(" draw(%d,%x)", ((DRAWITEMSTRUCT *)l)->itemID, ((DRAWITEMSTRUCT *)l)->itemData, 0);
        return TRUE;
    case WM_USER + 77:
        sheetmsg((HWND)l);
        return 0;
    case WM_USER + 78:
        wizmsg((HWND)l);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}
static void rect(const char *n, const RECT *r) { val("%s %d,%d,%d,%d", n, r->left, r->top, r->right, r->bottom); }

static HWND status(void)
{
    HWND h = CreateStatusWindowA(WS_CHILD | WS_VISIBLE | CCS_BOTTOM, "Bereit", win, 100);
    int p[3] = { 100, 180, -1 }, q[3] = { 0, 0, 0 };
    char b[64];
    RECT r, c;
    LONG x;
    GetClientRect(win, &c);
    GetWindowRect(h, &r);
    MapWindowPoints(0, win, (POINT *)&r, 2);
    val("status.lage %d %d %d", r.left, r.right == c.right, r.bottom == c.bottom);
    val("status.parts %d", S(h, SB_GETPARTS, 0, 0));
    x = S(h, SB_GETTEXTA, 0, b);
    val("status.text %x %s", x, b);
    val("status.setparts %d", S(h, SB_SETPARTS, 3, p));
    x = S(h, SB_GETPARTS, 3, q);
    val("status.getparts %d %d %d %d", x, q[0], q[1], q[2]);
    val("status.set %d %d %d", S(h, SB_SETTEXTA, 1, "Zeile 1"), S(h, SB_SETTEXTA, 2 | SBT_POPOUT, "\tMitte\trechts"),
        S(h, SB_SETTEXTA, 7, "x"));
    x = S(h, SB_GETTEXTA, 2, b);
    val("status.get %x %s", x, b);
    val("status.len %x", S(h, SB_GETTEXTLENGTHA, 1, 0));
    x = S(h, SB_GETBORDERS, 0, q);
    val("status.borders %d %d %d %d", x, q[0], q[1], q[2]);
    val("status.simple %d", S(h, SB_ISSIMPLE, 0, 0));
    S(h, SB_SIMPLE, 1, 0);
    val("status.simple2 %d %d", S(h, SB_ISSIMPLE, 0, 0), S(h, SB_SETTEXTA, 255, "Einfach"));
    S(h, SB_SIMPLE, 0, 0);
    S(h, SB_GETRECT, 0, &r);
    val("status.rect0 %d %d %d", r.left, r.top, r.right);
    S(h, SB_GETRECT, 1, &r);
    val("status.rect1 %d %d %d", r.left, r.top, r.right);
    GetWindowTextA(h, b, sizeof(b));
    val("status.wtext %s", b);
    UpdateWindow(h);
    last[0] = 0;
    S(h, SB_SETTEXTA, 0 | SBT_OWNERDRAW, 0x1234);
    UpdateWindow(h);
    said("status.owner");
    S(h, SB_SETTEXTA, 0, "Bereit");
    return h;
}
static HWND toolbar(void)
{
    static TBBUTTON b[6] = {
        { STD_FILENEW, 10, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0, 0, 0 },
        { STD_FILEOPEN, 11, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0, 0, 0 },
        { 0, 0, TBSTATE_ENABLED, TBSTYLE_SEP, 0, 0, 0, 0 },
        { STD_CUT, 12, 0, TBSTYLE_BUTTON, 0, 0, 0, 0 },
        { STD_COPY, 13, TBSTATE_ENABLED | TBSTATE_CHECKED, TBSTYLE_CHECKGROUP, 0, 0, 0, 0 },
        { STD_PASTE, 14, TBSTATE_ENABLED, TBSTYLE_CHECKGROUP, 0, 0, 0, 0 },
    };
    TBBUTTON x;
    RECT r;
    int i;
    HWND h = CreateToolbarEx(win, WS_CHILD | WS_VISIBLE | TBSTYLE_TOOLTIPS, 200, 15, HINST_COMMCTRL, IDB_STD_SMALL_COLOR,
                             b, 6, 0, 0, 16, 15, sizeof(TBBUTTON));
    val("tool.count %d", S(h, TB_BUTTONCOUNT, 0, 0));
    x.idCommand = 0;
    val("tool.size %x", S(h, TB_GETBUTTONSIZE, 0, 0));
    for (i = 0; i < 6; i++) {
        S(h, TB_GETITEMRECT, i, &r);
        rect("tool.rect", &r);
    }
    GetWindowRect(h, &r);
    val("tool.hoehe %d", r.bottom - r.top);
    val("tool.state %d %d %d", S(h, TB_GETSTATE, 10, 0), S(h, TB_GETSTATE, 12, 0), S(h, TB_GETSTATE, 99, 0));
    val("tool.index %d %d", S(h, TB_COMMANDTOINDEX, 13, 0), S(h, TB_COMMANDTOINDEX, 99, 0));
    val("tool.check %d %d %d %d", S(h, TB_CHECKBUTTON, 14, 1), S(h, TB_ISBUTTONCHECKED, 13, 0), S(h, TB_ISBUTTONCHECKED, 14, 0),
        S(h, TB_CHECKBUTTON, 99, 1));
    val("tool.enable %d %d", S(h, TB_ENABLEBUTTON, 12, 1), S(h, TB_ISBUTTONENABLED, 12, 0));
    S(h, TB_ENABLEBUTTON, 12, 0);
    val("tool.hide %d %d", S(h, TB_HIDEBUTTON, 11, 1), S(h, TB_ISBUTTONHIDDEN, 11, 0));
    S(h, TB_GETITEMRECT, 3, &r);
    rect("tool.rect3", &r);
    val("tool.rectversteckt %d", S(h, TB_GETITEMRECT, 1, &r));
    S(h, TB_HIDEBUTTON, 11, 0);
    i = S(h, TB_GETBUTTON, 3, &x);
    val("tool.getbutton %d %d %d", i, x.idCommand, x.iBitmap);
    val("tool.getbutton9 %d", S(h, TB_GETBUTTON, 9, &x));
    x.idCommand = 77;
    x.iBitmap = STD_HELP;
    x.fsState = TBSTATE_ENABLED;
    x.fsStyle = 0;
    x.dwData = 5;
    x.iString = -1;
    val("tool.insert %d %d %d", S(h, TB_INSERTBUTTONA, 1, &x), S(h, TB_BUTTONCOUNT, 0, 0), S(h, TB_COMMANDTOINDEX, 11, 0));
    val("tool.delete %d %d %d", S(h, TB_DELETEBUTTON, 1, 0), S(h, TB_DELETEBUTTON, 40, 0), S(h, TB_BUTTONCOUNT, 0, 0));
    val("tool.bitmap %d %d %d", S(h, TB_GETBITMAP, 13, 0), S(h, TB_CHANGEBITMAP, 13, STD_UNDO), S(h, TB_GETBITMAP, 13, 0));
    S(h, TB_CHANGEBITMAP, 13, STD_COPY);
    val("tool.rows %d", S(h, TB_GETROWS, 0, 0));
    val("tool.tips %d", S(h, TB_GETTOOLTIPS, 0, 0) != 0);
    val("tool.tipzahl %d", SendMessageA((HWND)S(h, TB_GETTOOLTIPS, 0, 0), TTM_GETTOOLCOUNT, 0, 0));
    pump();
    last[0] = 0;
    S(h, TB_GETITEMRECT, 0, &r);
    S(h, WM_LBUTTONDOWN, 1, MAKELONG(r.left + 5, r.top + 5));
    val("tool.unten %d", S(h, TB_GETSTATE, 10, 0) & TBSTATE_ENABLED);
    S(h, WM_LBUTTONUP, 0, MAKELONG(r.left + 5, r.top + 5));
    pump();
    said("tool.klick");
    S(h, TB_GETITEMRECT, 3, &r);
    S(h, WM_LBUTTONDOWN, 1, MAKELONG(r.left + 5, r.top + 5));
    S(h, WM_LBUTTONUP, 0, MAKELONG(r.left + 5, r.top + 5));
    said("tool.grau");
    S(h, TB_GETITEMRECT, 4, &r);
    S(h, WM_LBUTTONDOWN, 1, MAKELONG(r.left + 5, r.top + 5));
    S(h, WM_LBUTTONUP, 0, MAKELONG(r.left + 5, r.top + 5));
    said("tool.gruppe");
    val("tool.gruppe2 %d %d", S(h, TB_ISBUTTONCHECKED, 13, 0), S(h, TB_ISBUTTONCHECKED, 14, 0));
    val("tool.strings %d %d", S(h, TB_ADDSTRINGA, 0, "eins\0zwei\0"), S(h, TB_ADDSTRINGA, 0, "drei\0"));
    return h;
}
static void updown(void)
{
    HWND e = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE, 10, 60, 80, 24, win, (HMENU)300, 0, 0), u;
    RECT r;
    char b[32];
    UDACCEL a[2] = { { 0, 5 }, { 3, 50 } };
    u = CreateUpDownControl(WS_CHILD | WS_VISIBLE | UDS_SETBUDDYINT | UDS_ALIGNRIGHT | UDS_ARROWKEYS, 0, 0, 0, 0, win, 301, 0,
                            e, 1500, 0, 998);
    GetWindowTextA(e, b, sizeof(b));
    val("ud.text %s", b);
    val("ud.pos %x", S(u, UDM_GETPOS, 0, 0));
    val("ud.range %x", S(u, UDM_GETRANGE, 0, 0));
    val("ud.setpos %d", S(u, UDM_SETPOS, 0, 1499));
    GetWindowTextA(e, b, sizeof(b));
    val("#ud.text2 %s", b);
    GetClientRect(u, &r);
    last[0] = 0;
    S(u, WM_LBUTTONDOWN, 1, MAKELONG(3, 3));
    S(u, WM_LBUTTONUP, 0, MAKELONG(3, 3));
    S(u, WM_LBUTTONDOWN, 1, MAKELONG(3, 3));
    S(u, WM_LBUTTONUP, 0, MAKELONG(3, 3));
    said("ud.hoch");
    S(u, WM_LBUTTONDOWN, 1, MAKELONG(3, r.bottom - 3));
    S(u, WM_LBUTTONUP, 0, MAKELONG(3, r.bottom - 3));
    said("ud.runter");
    S(e, WM_KEYDOWN, VK_DOWN, 1);
    said("ud.taste");
    val("ud.clip %d %x", S(u, UDM_SETPOS, 0, 5000), S(u, UDM_GETPOS, 0, 0));
    val("ud.base %d %d %d", S(u, UDM_SETBASE, 16, 0), S(u, UDM_GETBASE, 0, 0), S(u, UDM_SETBASE, 7, 0));
    S(u, UDM_SETPOS, 0, 255);
    GetWindowTextA(e, b, sizeof(b));
    val("ud.hex %s", b);
    S(u, UDM_SETBASE, 10, 0);
    val("ud.accel %d", S(u, UDM_SETACCEL, 2, a));
    a[0].nInc = 0;
    r.left = S(u, UDM_GETACCEL, 2, a);
    val("ud.accel2 %d %d", r.left, a[0].nInc);
    val("ud.buddy %d", (HWND)S(u, UDM_GETBUDDY, 0, 0) == e);
}
static void progress(void)
{
    HWND h = CreateWindowExA(0, PROGRESS_CLASSA, 0, WS_CHILD | WS_VISIBLE, 10, 95, 200, 16, win, (HMENU)310, 0, 0);
    PBRANGE r;
    val("pb.set %d %d %d", S(h, PBM_SETPOS, 30, 0), S(h, PBM_SETPOS, 40, 0), S(h, PBM_GETPOS, 0, 0));
    val("pb.range %x", S(h, PBM_SETRANGE, 0, MAKELONG(10, 60)));
    val("pb.step %d %d", S(h, PBM_SETSTEP, 15, 0), S(h, PBM_STEPIT, 0, 0));
    val("pb.nach %d", S(h, PBM_GETPOS, 0, 0));
    S(h, PBM_STEPIT, 0, 0);
    val("pb.ueber %d", S(h, PBM_GETPOS, 0, 0));
    val("pb.delta %d", S(h, PBM_DELTAPOS, 100, 0));
    val("pb.ende %d", S(h, PBM_GETPOS, 0, 0));
    S(h, PBM_GETRANGE, 1, &r);
    val("pb.getrange %d %d", r.iLow, r.iHigh);
    S(h, PBM_SETPOS, 45, 0);
}
static void track(void)
{
    HWND h = CreateWindowExA(0, TRACKBAR_CLASSA, 0, WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS, 10, 120, 200, 30, win, (HMENU)320, 0, 0);
    RECT r;
    val("tk.vor %d %d %d %d", S(h, TBM_GETRANGEMIN, 0, 0), S(h, TBM_GETRANGEMAX, 0, 0), S(h, TBM_GETPAGESIZE, 0, 0),
        S(h, TBM_GETLINESIZE, 0, 0));
    S(h, TBM_SETRANGE, 1, MAKELONG(0, 10));
    S(h, TBM_SETPOS, 1, 4);
    val("tk.pos %d", S(h, TBM_GETPOS, 0, 0));
    S(h, TBM_SETPOS, 1, 40);
    val("tk.klemmt %d", S(h, TBM_GETPOS, 0, 0));
    val("tk.ticks %d", S(h, TBM_GETNUMTICS, 0, 0));
    val("tk.page %d %d", S(h, TBM_SETPAGESIZE, 0, 3), S(h, TBM_GETPAGESIZE, 0, 0));
    S(h, TBM_SETPOS, 1, 5);
    last[0] = 0;
    S(h, WM_KEYDOWN, VK_RIGHT, 1);
    S(h, WM_KEYUP, VK_RIGHT, 1);
    said("tk.rechts");
    S(h, WM_KEYDOWN, VK_PRIOR, 1);
    S(h, WM_KEYUP, VK_PRIOR, 1);
    said("tk.bild");
    S(h, WM_KEYDOWN, VK_END, 1);
    S(h, WM_KEYDOWN, VK_END, 1);
    said("tk.ende");
    val("tk.nach %d", S(h, TBM_GETPOS, 0, 0));
    S(h, TBM_GETCHANNELRECT, 0, &r);
    val("#tk.bahn %d %d %d %d", r.left, r.top, r.right, r.bottom);
    S(h, TBM_GETTHUMBRECT, 0, &r);
    val("#tk.schieber %d %d %d %d", r.left, r.top, r.right, r.bottom);
    S(h, TBM_SETPOS, 1, 5);
}
static void images(HDC dc)
{
    HIMAGELIST a = ImageList_Create(16, 16, ILC_COLOR | ILC_MASK, 2, 2), b;
    HDC m = CreateCompatibleDC(dc);
    HBITMAP bm = CreateCompatibleBitmap(dc, 48, 16);
    HGDIOBJ o = SelectObject(m, bm);
    RECT r;
    int i, x, y;
    IMAGEINFO f;
    HICON ic;
    SetRect(&r, 0, 0, 48, 16);          /* nicht WHITENESS: Wine setzt damit auch Alpha */
    FillRect(m, &r, GetStockObject(WHITE_BRUSH));
    for (i = 0; i < 3; i++) {
        SetRect(&r, i * 16 + 2, 2, i * 16 + 14, 14);
        FillRect(m, &r, GetStockObject(i == 1 ? BLACK_BRUSH : GRAY_BRUSH));
    }
    SelectObject(m, o);
    val("il.masked %d", ImageList_AddMasked(a, bm, RGB(255, 255, 255)));
    val("il.count %d", ImageList_GetImageCount(a));
    i = ImageList_GetIconSize(a, &x, &y);
    val("il.size %d %d %d", i, x, y);
    val("il.bk %x %x", ImageList_SetBkColor(a, RGB(0, 0, 255)), ImageList_GetBkColor(a));
    ImageList_SetBkColor(a, CLR_NONE);
    val("il.icon %d", ImageList_ReplaceIcon(a, -1, LoadIconA(0, IDI_EXCLAMATION)));
    i = ImageList_GetImageInfo(a, 1, &f);
    val("il.info %d %d %d", i, f.rcImage.right - f.rcImage.left, f.rcImage.bottom - f.rcImage.top);
    val("il.info9 %d", ImageList_GetImageInfo(a, 9, &f));
    bm = CreateCompatibleBitmap(dc, 64, 16);
    o = SelectObject(m, bm);
    SetRect(&r, 0, 0, 64, 16);
    FillRect(m, &r, GetStockObject(LTGRAY_BRUSH));
    ImageList_Draw(a, 0, m, 0, 0, ILD_NORMAL);
    ImageList_Draw(a, 1, m, 16, 0, ILD_TRANSPARENT);
    ImageList_DrawEx(a, 2, m, 32, 0, 0, 0, RGB(255, 0, 0), CLR_DEFAULT, ILD_NORMAL);
    ImageList_Draw(a, 1, m, 48, 0, ILD_MASK);
    for (i = 0; i < 4; i++)
        val("il.punkte%d %06x %06x %06x", i, GetPixel(m, i * 16, 0), GetPixel(m, i * 16 + 3, 3), GetPixel(m, i * 16 + 15, 15));
    val("il.remove %d %d %d", ImageList_Remove(a, 0), ImageList_GetImageCount(a), ImageList_Remove(a, 12));
    FillRect(m, &r, GetStockObject(LTGRAY_BRUSH));
    ImageList_Draw(a, 0, m, 0, 0, ILD_NORMAL);
    val("il.rueckt %06x %06x", GetPixel(m, 0, 0), GetPixel(m, 3, 3));
    b = ImageList_Merge(a, 0, a, 1, 8, 8);
    i = ImageList_GetIconSize(b, &x, &y);
    val("il.merge %d %d %d", i, x, y);
    ic = ImageList_GetIcon(a, 0, 0);
    val("il.geticon %d", ic != 0);
    DestroyIcon(ic);
    val("il.destroy %d %d", ImageList_Destroy(a), ImageList_Destroy(b));
    val("il.null %d", ImageList_GetImageCount(0));
    SelectObject(m, o);
    DeleteDC(m);
}
static void tips(void)
{
    HWND h = CreateWindowExA(0, TOOLTIPS_CLASSA, 0, TTS_ALWAYSTIP, 0, 0, 0, 0, win, 0, 0, 0);
    TOOLINFOA t;
    char b[80];
    t.cbSize = sizeof(t);
    t.uFlags = 0;
    t.hwnd = win;
    t.uId = 5;
    SetRect(&t.rect, 0, 0, 20, 20);
    t.hinst = 0;
    t.lpszText = "Hinweis";
    t.lParam = 0;
    val("tt.add %d", S(h, TTM_ADDTOOLA, 0, &t));
    t.uId = 6;
    val("tt.add2 %d %d", S(h, TTM_ADDTOOLA, 0, &t), S(h, TTM_GETTOOLCOUNT, 0, 0));
    t.lpszText = b;
    b[0] = 0;
    S(h, TTM_GETTEXTA, 0, &t);
    val("tt.text %s", b);
    t.lpszText = "Neu";
    S(h, TTM_UPDATETIPTEXTA, 0, &t);
    t.lpszText = b;
    S(h, TTM_GETTEXTA, 0, &t);
    val("tt.neu %s", b);
    val("tt.sichtbar %d", IsWindowVisible(h));
    S(h, TTM_DELTOOLA, 0, &t);
    val("tt.del %d", S(h, TTM_GETTOOLCOUNT, 0, 0));
    DestroyWindow(h);
}
static void misc(HWND st)
{
    static int id[6] = { 0, 0, 0, 100, 0, 0 };
    RECT r, c;
    HWND lb;
    POINT p;
    GetClientRect(win, &c);
    GetEffectiveClientRect(win, &r, id + 2);
    val("eff %d %d %d", r.left, r.top, r.right == c.right);
    lb = CreateWindowExA(0, "LISTBOX", 0, WS_CHILD | WS_VISIBLE | WS_BORDER, 230, 60, 80, 60, win, (HMENU)330, 0, 0);
    S(lb, LB_ADDSTRING, 0, "a");
    S(lb, LB_ADDSTRING, 0, "b");
    p.x = 5;
    p.y = 3;
    ClientToScreen(lb, &p);
    val("lb.item %d", LBItemFromPt(lb, p, FALSE));
    val("lb.drag %d", MakeDragList(lb));
    val("status.id %d", GetDlgCtrlID(st));
}
/* PropertySheet: zwei Seiten, ferngesteuert ueber PSM_* */
static const WORD ptpl[] = {
    0x0040, 0x40C8, 0, 0, 1, 0, 0, 120, 60, 0, 0, 'S', 'e', 'i', 't', 'e', 0, 8, 'H', 'e', 'l', 'v', 0, 0,
    0, 0x5081, 0, 0, 10, 10, 60, 12, 100, 0xFFFF, 0x81, 0, 0
};
static int plan, abl;                   /* Ablauf; Seite 2 lehnt ab       */
static BOOL CALLBACK Page(HWND h, UINT m, WPARAM w, LPARAM l)
{
    int id = (int)GetWindowLongA(h, DWL_USER);
    if (m == WM_INITDIALOG) {
        const PROPSHEETPAGEA *p = (const PROPSHEETPAGEA *)l;
        SetWindowLongA(h, DWL_USER, id = (int)p->lParam);
        val("ps.init %d fl %lx kind %d feld %d", id, p->dwFlags & 0xFF, (GetWindowLongA(h, GWL_STYLE) & WS_CHILD) != 0,
            GetDlgItem(h, 100) != 0);
        if (id == 1) {
            HWND s = GetParent(h);
            PostMessageA(s, PSM_CHANGED, (WPARAM)h, 0);
            PostMessageA(win, WM_USER + 77, 0, (LPARAM)s);
        }
        return TRUE;
    }
    if (m == WM_NOTIFY) {
        const PSHNOTIFY *n = (const PSHNOTIFY *)l;
        val("ps.note %d %d l %d", id, (int)n->hdr.code, n->hdr.code == PSN_APPLY ? (int)n->lParam : 0);
        if (n->hdr.code == PSN_APPLY && id == 2 && abl) {
            abl--;
            SetWindowLongA(h, DWL_MSGRESULT, PSNRET_INVALID);
            return TRUE;
        }
    }
    return FALSE;
}
static UINT CALLBACK pagecb(HWND h, UINT m, LPPROPSHEETPAGEA p)
{
    val("ps.cb %d %d", (int)p->lParam, m);
    return 1;
}
static void sheetmsg(HWND s)            /* aus WM_USER + 77               */
{
    HWND a = (HWND)SendMessageA(s, PSM_GETCURRENTPAGEHWND, 0, 0);
    val("ps.seite %d", a != 0);
    val("ps.sichtbar %d", IsWindowVisible(s) != 0);
    if (plan == 0) {
        val("ps.setcur %d", (int)SendMessageA(s, PSM_SETCURSEL, 1, 0));
        val("ps.andere %d", (HWND)SendMessageA(s, PSM_GETCURRENTPAGEHWND, 0, 0) != a);
        val("ps.titel %d", (int)SendMessageA(s, PSM_SETTITLEA, 0, (LPARAM)"Neu") * 0);
        val("ps.apply %d", (int)SendMessageA(s, PSM_APPLY, 0, 0));
        val("ps.apply %d", (int)SendMessageA(s, PSM_APPLY, 0, 0));
        PostMessageA(s, PSM_PRESSBUTTON, PSBTN_OK, 0);
    } else
        PostMessageA(s, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
}
#define P(i) ((PROPSHEETPAGEA *)(pb + 40 * (i)))
static void sheet(void)
{
    static BYTE pb[40 + sizeof(PROPSHEETPAGEA)];     /* Abstand = dwSize       */
    static PROPSHEETHEADERA h;
    HPROPSHEETPAGE hp[2];
    int i;
    for (i = 0; i < 2; i++) {
        P(i)->dwSize = 40;                /* wie Win32s 1.2x                */
        P(i)->dwFlags = PSP_DLGINDIRECT | PSP_USECALLBACK | (i ? PSP_USETITLE : 0);
        P(i)->hInstance = GetModuleHandleA(0);
        P(i)->pResource = (LPCDLGTEMPLATEA)ptpl;
        P(i)->pszTitle = "Zwei";
        P(i)->pfnDlgProc = (DLGPROC)Page;
        P(i)->lParam = i + 1;
        P(i)->pfnCallback = pagecb;
    }
    h.dwSize = 40;
    h.dwFlags = PSH_PROPSHEETPAGE;
    h.hwndParent = win;
    h.hInstance = GetModuleHandleA(0);
    h.pszCaption = "Blatt";
    h.nPages = 2;
    h.ppsp = P(0);
    abl = 1;
    val("ps.ok %d", (int)PropertySheetA(&h) > 0);
    val("ps.frei %d", IsWindowEnabled(win) != 0);
    plan = 1;
    h.dwFlags = 0;
    for (i = 0; i < 2; i++)
        hp[i] = CreatePropertySheetPageA(P(i));
    h.phpage = hp;
    val("ps.cancel %d", (int)PropertySheetA(&h));
    val("ps.destroy %d", DestroyPropertySheetPage(CreatePropertySheetPageA(P(0))));
}
/* Assistent (PSH_WIZARD): vier Seiten; 2 lehnt Weiter einmal ab, 3 laesst sich
   ueberspringen, 4 springt mit Zurueck auf Seite 1 */
static BOOL CALLBACK Wiz(HWND h, UINT m, WPARAM w, LPARAM l)
{
    int id = (int)GetWindowLongA(h, DWL_USER);
    LONG r = 0;
    if (m == WM_INITDIALOG) {
        SetWindowLongA(h, DWL_USER, id = (int)((const PROPSHEETPAGEA *)l)->lParam);
        val("wz.init %d feld %d", id, GetDlgItem(h, 100) != 0);
        if (id == 1)
            PostMessageA(win, WM_USER + 78, 0, (LPARAM)GetParent(h));
        return TRUE;
    }
    if (m != WM_NOTIFY)
        return FALSE;
    val("wz.note %d %d", id, (int)((NMHDR *)l)->code);
    switch (((NMHDR *)l)->code) {
    case PSN_SETACTIVE:
        if (id == 3)
            r = -1;
        else
            PostMessageA(GetParent(h), PSM_SETWIZBUTTONS, 0, id == 1 ? PSWIZB_NEXT : id == 4 ? PSWIZB_BACK | PSWIZB_FINISH :
                         PSWIZB_BACK | PSWIZB_NEXT);
        break;
    case PSN_WIZNEXT:
        if (id == 2 && abl) {
            abl--;
            r = -1;
        }
        break;
    case PSN_WIZBACK:
        if (id == 4)
            r = 201;
        break;
    case PSN_WIZFINISH:
        r = abl;                        /* 1 = noch nicht fertig          */
        abl = 0;
        break;
    }
    SetWindowLongA(h, DWL_MSGRESULT, r);
    return TRUE;
}
static void wstand(HWND s, const char *n)
{
    static const WORD id[] = { 0x3023, 0x3024, 0x3025, IDCANCEL, IDHELP, IDOK, 0x3021 };
    char b[60], k[16];
    MSG m;
    int i;
    while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE))        /* PSM_SETWIZBUTTONS  */
        DispatchMessageA(&m);
    for (i = 0; i < 7; i++) {
        HWND b1 = GetDlgItem(s, id[i]);
        k[i] = !b1 || !(GetWindowLongA(b1, GWL_STYLE) & WS_VISIBLE) ? '-' : IsWindowEnabled(b1) ? 'a' : 'g';
    }
    k[i] = 0;
    b[0] = 0;
    GetWindowTextA(s, b, sizeof(b));
    val("wz.%s: Seite %d '%s' Knoepfe %s Vorgabe %x", n, (int)GetWindowLongA((HWND)SendMessageA(s, PSM_GETCURRENTPAGEHWND, 0, 0),
        DWL_USER), b, k, LOWORD(SendMessageA(s, DM_GETDEFID, 0, 0)));
}
static void wizmsg(HWND s)              /* aus WM_USER + 78               */
{
    RECT a, b;
    if (plan == 2)                      /* /S: von Hand bedienen          */
        return;
    wstand(s, "start");
    if (plan == 1) {
        PostMessageA(s, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
        return;
    }
    SendMessageA(s, PSM_PRESSBUTTON, PSBTN_NEXT, 0);
    wstand(s, "weiter");
    abl = 1;
    SendMessageA(s, PSM_PRESSBUTTON, PSBTN_NEXT, 0);
    wstand(s, "abgelehnt");
    SendMessageA(s, PSM_PRESSBUTTON, PSBTN_BACK, 0);
    wstand(s, "zurueck");
    SendMessageA(s, PSM_SETCURSEL, 1, 0);
    wstand(s, "setcursel");
    GetClientRect((HWND)SendMessageA(s, PSM_GETCURRENTPAGEHWND, 0, 0), &a);
    SetRect(&b, 0, 0, 200, 90);
    MapDialogRect((HWND)SendMessageA(s, PSM_GETCURRENTPAGEHWND, 0, 0), &b);
    val("wz.gross %d", a.right >= b.right && a.bottom >= b.bottom);
    SendMessageA(s, WM_COMMAND, 0x3024, (LPARAM)GetDlgItem(s, 0x3024));
    wstand(s, "ende");
    SendMessageA(s, PSM_PRESSBUTTON, PSBTN_BACK, 0);
    wstand(s, "sprung");
    SendMessageA(s, PSM_SETCURSELID, 0, 204);
    wstand(s, "kennung");
    abl = 1;
    SendMessageA(s, PSM_PRESSBUTTON, PSBTN_FINISH, 0);
    wstand(s, "nochnicht");
    SendMessageA(s, PSM_SETFINISHTEXTA, 0, (LPARAM)"Los");
    wstand(s, "text");
    PostMessageA(s, PSM_PRESSBUTTON, PSBTN_FINISH, 0);
}
static void wizard(int show)
{
    static PROPSHEETPAGEA p;
    static PROPSHEETHEADERA h;
    HPROPSHEETPAGE hp[4];
    int i;
    for (plan = 0; plan < 2 + show; plan++) {
        for (i = 0; i < 4; i++) {
            p.dwSize = 40;
            p.dwFlags = i == 3 ? PSP_USETITLE : 0;
            p.hInstance = GetModuleHandleA(0);
            p.pszTemplate = MAKEINTRESOURCEA(201 + i);
            p.pszTitle = "Schluss";
            p.pfnDlgProc = (DLGPROC)Wiz;
            p.lParam = i + 1;
            hp[i] = CreatePropertySheetPageA(&p);
        }
        h.dwSize = 40;
        h.dwFlags = PSH_WIZARD | (plan ? PSH_HASHELP : 0);
        h.hwndParent = win;
        h.hInstance = p.hInstance;
        h.pszCaption = "Assistent";
        h.nPages = 4;
        h.phpage = hp;
        abl = 0;
        val("wz.ergebnis %d", (int)PropertySheetA(&h));
    }
}
/* VERSION.DLL an der eigenen Datei */
static void version(void)
{
    static char f[260];
    static BYTE b[2048];
    DWORD h = 1, n;
    UINT k = 0;
    void *q = 0;
    GetModuleFileNameA(0, f, sizeof(f));
    n = GetFileVersionInfoSizeA(f, &h);
    val("ver.size %d h %ld", n > 100 && n < sizeof(b), h);
    val("ver.info %d", GetFileVersionInfoA(f, 0, sizeof(b), b) != 0);
    if (VerQueryValueA(b, "\\", &q, &k)) {
        const VS_FIXEDFILEINFO *v = q;
        val("ver.fix %d %lx %lx %lx %lx", k, v->dwSignature, v->dwFileVersionMS, v->dwFileVersionLS, v->dwFileType);
    }
    if (VerQueryValueA(b, "\\VarFileInfo\\Translation", &q, &k))
        val("ver.trans %d %lx", k, *(DWORD *)q);
    if (VerQueryValueA(b, "\\StringFileInfo\\040704E4\\FileDescription", &q, &k))
        val("ver.text %d '%s'", k, q);
    if (VerQueryValueA(b, "\\stringfileinfo\\040704e4\\PRODUCTVERSION", &q, &k))
        val("ver.klein %d '%s'", k, q);
    val("ver.fehlt %d", VerQueryValueA(b, "\\StringFileInfo\\040704E4\\Nix", &q, &k) != 0);
    val("ver.ohne %d", (int)GetFileVersionInfoSizeA("gibtsnet.exe", &h));
}
void WINAPI start(void)
{
    static WNDCLASSA c;
    HWND st;
    HDC dc;
    MSG m;
    const char *l = GetCommandLineA();
    int show = 0;
    for (; *l; l++)
        if (l[0] == '/' && l[1] == 'S')
            show = 1;
    lf = CreateFileA("W32VTEST.LOG", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    InitCommonControls();
    c.lpfnWndProc = Main;
    c.hInstance = GetModuleHandleA(0);
    c.hCursor = LoadCursorA(0, IDC_ARROW);
    c.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    c.lpszClassName = "W32V";
    RegisterClassA(&c);
    win = CreateWindowExA(0, "W32V", "COMCTL32", WS_OVERLAPPEDWINDOW, 20, 20, 400, 300, 0, 0, c.hInstance, 0);
    ShowWindow(win, SW_SHOW);
    st = status();
    toolbar();
    updown();
    progress();
    track();
    dc = GetDC(win);
    images(dc);
    ReleaseDC(win, dc);
    tips();
    misc(st);
    sheet();
    wizard(show);
    version();
    CloseHandle(lf);
    if (show)
        while (GetMessageA(&m, 0, 0, 0)) {
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
    ExitProcess(0);
}
