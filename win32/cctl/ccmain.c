/* SPDX-License-Identifier: GPL-2.0-or-later */
/* COMCTL32.DLL - Start, Klassen, Hilfen (win32/cctl/cc.h) */
#include "cc.h"

HINSTANCE cc_inst;
static HFONT font;

void cc_copy(void *d, const void *s, UINT n)
{
    u8 *a = d;
    const u8 *b = s;
    while (n--)
        *a++ = *b++;
}
void cc_zero(void *d, UINT n)
{
    u8 *a = d;
    while (n--)
        *a++ = 0;
}
void *cc_alloc(UINT n) { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n); }
void cc_free(void *p)
{
    if (p)
        HeapFree(GetProcessHeap(), 0, p);
}
void *cc_grow(void *p, UINT n)
{
    return p ? HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p, n) : cc_alloc(n);
}
char *cc_dup(const char *s)
{
    char *d;
    if (!s)
        return 0;
    if ((d = cc_alloc(lstrlenA(s) + 1)) != 0)
        lstrcpyA(d, s);
    return d;
}
HFONT cc_font(void)
{
    if (!font)
        font = CreateFontA(-11, 0, 0, 0, FW_NORMAL, 0, 0, 0, ANSI_CHARSET, 0, 0, 0,
                           VARIABLE_PITCH | FF_SWISS, "MS Sans Serif");
    return font ? font : (HFONT)GetStockObject(ANSI_VAR_FONT);
}
LRESULT cc_notify(HWND to, HWND from, UINT code, NMHDR *n)
{
    NMHDR x;
    if (!n)
        n = &x;
    n->hwndFrom = from;
    n->idFrom = GetWindowLongA(from, GWL_ID);
    n->code = code;
    return SendMessageA(to, WM_NOTIFY, n->idFrom, (LPARAM)n);
}
void cc_align(HWND h, int cy)
{
    LONG st = GetWindowLongA(h, GWL_STYLE);
    HWND p = GetParent(h);
    RECT c, w;
    int x, y, cx;
    if (!p || (st & CCS_NORESIZE) && (st & CCS_NOPARENTALIGN))
        return;
    GetClientRect(p, &c);
    GetWindowRect(h, &w);
    MapWindowPoints(0, p, (POINT *)&w, 2);
    x = w.left;
    y = w.top;
    cx = w.right - w.left;
    if (!(st & CCS_NOPARENTALIGN)) {
        x = 0;
        cx = c.right;
        if ((st & 3) == CCS_TOP)
            y = 0;
        else if ((st & 3) == CCS_BOTTOM)
            y = c.bottom - cy;
    }
    if (st & CCS_NORESIZE) {
        cx = w.right - w.left;
        cy = w.bottom - w.top;
    }
    if (x != w.left || y != w.top || cx != w.right - w.left || cy != w.bottom - w.top)
        SetWindowPos(h, 0, x, y, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE);
}

/* ---- Klassen --------------------------------------------------------------------------------- */
static void reg(const char *name, WNDPROC p, UINT st, HBRUSH b)
{
    WNDCLASSA c;
    if (GetClassInfoA(cc_inst, name, &c))
        return;
    cc_zero(&c, sizeof(c));
    c.style = st | CS_DBLCLKS | CS_GLOBALCLASS;
    c.lpfnWndProc = p;
    c.cbWndExtra = 4;
    c.hInstance = cc_inst;
    c.hCursor = LoadCursorA(0, IDC_ARROW);
    c.hbrBackground = b;
    c.lpszClassName = name;
    RegisterClassA(&c);
}
CC_(17) CC void WINAPI InitCommonControls(void) {}
CC BOOL WINAPI InitCommonControlsEx(const INITCOMMONCONTROLSEX *i)
{
    return i && i->dwSize == sizeof(*i);
}
BOOL WINAPI CcMain(HINSTANCE h, DWORD why, LPVOID r)
{
    (void)r;
    if (why == DLL_PROCESS_ATTACH) {
        cc_inst = h;
        reg(STATUSCLASSNAMEA, StatusProc, CS_HREDRAW | CS_VREDRAW, (HBRUSH)(COLOR_BTNFACE + 1));
        reg(TOOLBARCLASSNAMEA, ToolProc, 0, (HBRUSH)(COLOR_BTNFACE + 1));
        reg(TOOLTIPS_CLASSA, TipProc, CS_SAVEBITS, 0);
        reg(UPDOWN_CLASSA, UpDownProc, CS_HREDRAW | CS_VREDRAW, 0);
        reg(PROGRESS_CLASSA, ProgProc, CS_HREDRAW | CS_VREDRAW, (HBRUSH)(COLOR_BTNFACE + 1));
        reg(TRACKBAR_CLASSA, TrackProc, CS_HREDRAW | CS_VREDRAW, 0);
        reg(WC_HEADERA, HeadProc, 0, (HBRUSH)(COLOR_BTNFACE + 1));
        reg(WC_TABCONTROLA, TabProc, CS_HREDRAW | CS_VREDRAW, (HBRUSH)(COLOR_BTNFACE + 1));
        reg(WC_LISTVIEWA, ListProc, 0, 0);
        reg(WC_TREEVIEWA, TreeProc, 0, 0);
    } else if (why == DLL_PROCESS_DETACH && font)
        DeleteObject(font);
    return TRUE;
}

/* ---- Menuehilfe ------------------------------------------------------------------------------- */
CC_(2) CC void WINAPI MenuHelp(UINT m, WPARAM w, LPARAM l, HMENU main, HINSTANCE inst, HWND st, UINT *ids)
{
    char b[256];
    UINT id = LOWORD(w), k;
    b[0] = 0;
    if (m == WM_COMMAND || m != WM_MENUSELECT) {
        SendMessageA(st, SB_SIMPLE, 0, 0);
        return;
    }
    if (HIWORD(w) == 0xFFFF && !l) {    /* Menue geschlossen              */
        SendMessageA(st, SB_SIMPLE, 0, 0);
        return;
    }
    if (HIWORD(w) & MF_POPUP) {         /* Paare: Kennung, Untermenue     */
        HMENU sub = GetSubMenu((HMENU)l, id);
        if ((HMENU)l == main)
            id += ids[1];
        else {
            for (k = 2; ids[k] && (HMENU)ids[k + 1] != sub; k += 2)
                ;
            id = ids[k];
        }
        if (id)
            LoadStringA(inst, id, b, sizeof(b));
    } else if (!(HIWORD(w) & MF_SEPARATOR))
        LoadStringA(inst, id + ids[0], b, sizeof(b));
    SendMessageA(st, SB_SETTEXTA, 255 | SBT_NOBORDERS, (LPARAM)b);
    SendMessageA(st, SB_SIMPLE, 1, 0);
}
CC_(3) CC BOOL WINAPI ShowHideMenuCtl(HWND h, UINT_PTR id, INT *t)
{
    HMENU m = (HMENU)t[1];
    HWND c;
    int k;
    BOOL an;
    for (k = 2; t[k] && t[k] != (int)id; k += 2)
        ;
    if (!t[k])
        return FALSE;
    an = !(GetMenuState(m, id, MF_BYCOMMAND) & MF_CHECKED);
    CheckMenuItem(m, id, MF_BYCOMMAND | (an ? MF_CHECKED : MF_UNCHECKED));
    if (t[k] == t[0])                   /* das Menue selbst               */
        SetMenu(h, an ? m : 0);
    else if ((c = GetDlgItem(h, t[k + 1])) != 0)
        ShowWindow(c, an ? SW_SHOW : SW_HIDE);
    return TRUE;
}
CC_(4) CC void WINAPI GetEffectiveClientRect(HWND h, RECT *r, const INT *t)
{
    RECT c;
    HWND k;
    int i;
    GetClientRect(h, r);
    for (i = 2; t[i]; i += 2)
        if ((k = GetDlgItem(h, t[i + 1])) != 0 && (GetWindowLongA(k, GWL_STYLE) & WS_VISIBLE)) {
            GetWindowRect(k, &c);
            MapWindowPoints(0, h, (POINT *)&c, 2);
            if (c.top <= r->top)        /* am oberen oder unteren Rand    */
                r->top = c.bottom > r->top ? c.bottom : r->top;
            else if (c.bottom >= r->bottom)
                r->bottom = c.top;
        }
}

/* ---- Listen mit Ziehen ------------------------------------------------------------------------ */
static const char dl_name[] = "CCDragProc";
static UINT dl_msg;
static LRESULT dl_send(HWND h, UINT code, POINT p)
{
    DRAGLISTINFO d;
    d.uNotification = code;
    d.hWnd = h;
    d.ptCursor = p;
    return SendMessageA(GetParent(h), dl_msg, GetDlgCtrlID(h), (LPARAM)&d);
}
static LRESULT CALLBACK DragProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    static int state;                   /* 1 gedrueckt, 2 zieht           */
    static POINT start;
    WNDPROC old = (WNDPROC)GetPropA(h, dl_name);
    POINT p;
    LRESULT r;
    p.x = (short)LOWORD(l);
    p.y = (short)HIWORD(l);
    if (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST)
        ClientToScreen(h, &p);
    switch (m) {
    case WM_LBUTTONDOWN:
        r = CallWindowProcA(old, h, m, w, l);
        if (dl_send(h, DL_BEGINDRAG, p)) {
            SetCapture(h);
            state = 1;
            start = p;
            SetTimer(h, 0xCC, 100, 0);
        }
        return r;
    case WM_TIMER:
        if (w != 0xCC)
            break;
        GetCursorPos(&p);               /* und weiter wie Bewegung        */
    case WM_MOUSEMOVE:
        if (!state)
            break;
        if (state == 1 && p.x - start.x < 4 && start.x - p.x < 4 && p.y - start.y < 4 && start.y - p.y < 4)
            return 0;
        state = 2;
        switch (dl_send(h, DL_DRAGGING, p)) {
        case DL_STOPCURSOR: SetCursor(LoadCursorA(0, IDC_NO)); break;
        case DL_COPYCURSOR: case DL_MOVECURSOR: SetCursor(LoadCursorA(0, IDC_UPARROW)); break;
        }
        return 0;
    case WM_RBUTTONDOWN: case WM_KEYDOWN: case WM_LBUTTONUP:
        if (!state || (m == WM_KEYDOWN && w != VK_ESCAPE))
            break;
        KillTimer(h, 0xCC);
        r = state;
        state = 0;
        ReleaseCapture();
        SetCursor(LoadCursorA(0, IDC_ARROW));
        dl_send(h, m == WM_LBUTTONUP && r == 2 ? DL_DROPPED : DL_CANCELDRAG, p);
        return m == WM_LBUTTONUP ? CallWindowProcA(old, h, m, w, l) : 0;
    case WM_DESTROY:
        RemovePropA(h, dl_name);
        SetWindowLongA(h, GWL_WNDPROC, (LONG)old);
        break;
    }
    return CallWindowProcA(old, h, m, w, l);
}
CC_(13) CC BOOL WINAPI MakeDragList(HWND h)
{
    if (!dl_msg)
        dl_msg = RegisterWindowMessageA("commctrl_DragListMsg");
    if (GetPropA(h, dl_name))
        return TRUE;
    return SetPropA(h, dl_name, (HANDLE)GetWindowLongA(h, GWL_WNDPROC)) &&
           SetWindowLongA(h, GWL_WNDPROC, (LONG)DragProc) != 0;
}
CC_(14) CC int WINAPI LBItemFromPt(HWND h, POINT p, BOOL scroll)
{
    RECT c, r;
    int i = SendMessageA(h, LB_GETTOPINDEX, 0, 0);
    ScreenToClient(h, &p);
    GetClientRect(h, &c);
    if (PtInRect(&c, p)) {
        for (; SendMessageA(h, LB_GETITEMRECT, i, (LPARAM)&r) != LB_ERR; i++)
            if (PtInRect(&r, p))
                return i;
        return -1;
    }
    if (scroll && p.x >= 0 && p.x < c.right) {
        static DWORD last;              /* hoechstens alle 200 ms         */
        DWORD t = GetTickCount();
        if (t - last >= 200) {
            last = t;
            SendMessageA(h, LB_SETTOPINDEX, p.y < 0 ? (i ? i - 1 : 0) : i + 1, 0);
        }
    }
    return -1;
}
/* Einfuegemarke links der Liste */
CC_(15) CC void WINAPI DrawInsert(HWND par, HWND h, int item)
{
    static int last = -1;
    static HWND lh;
    RECT r, w;
    HDC dc;
    if (last >= 0 && lh && (last != item || lh != h)) {
        GetWindowRect(lh, &w);
        MapWindowPoints(0, par, (POINT *)&w, 2);
        r = w;
        r.right = w.left;
        r.left = w.left - 12;
        r.top -= 6;
        r.bottom += 6;
        InvalidateRect(par, &r, TRUE);
        UpdateWindow(par);
        last = -1;
    }
    if (item < 0 || (last == item && lh == h))
        return;
    if (SendMessageA(h, LB_GETITEMRECT, item, (LPARAM)&r) == LB_ERR) {
        if (!item || SendMessageA(h, LB_GETITEMRECT, item - 1, (LPARAM)&r) == LB_ERR)
            return;
        r.top = r.bottom;
    }
    GetWindowRect(h, &w);
    MapWindowPoints(h, par, (POINT *)&r, 2);
    MapWindowPoints(0, par, (POINT *)&w, 2);
    dc = GetDC(par);
    PatBlt(dc, w.left - 11, r.top - 1, 6, 3, BLACKNESS);
    PatBlt(dc, w.left - 5, r.top - 3, 1, 7, BLACKNESS);
    PatBlt(dc, w.left - 4, r.top - 2, 1, 5, BLACKNESS);
    PatBlt(dc, w.left - 3, r.top - 1, 1, 3, BLACKNESS);
    ReleaseDC(par, dc);
    last = item;
    lh = h;
}
