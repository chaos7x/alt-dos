/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s (docs/WIN32S.md "Stand Listen und Baeume"): Spaltenkopf, Register-
 * karten, Liste und Baum aus COMCTL32.DLL. Schreibt W32LTEST.LOG ins aktuelle
 * Verzeichnis; tests/win32/soll-l.txt ist dieselbe Datei aus Wine 9.0
 * (vergleich.py). Zeilen mit # davor haengen von der Schrift ab. Mit /S
 * bleibt ein Fenster mit allen vier Elementen zum Bedienen stehen, mit /T n
 * wird dort eine Tabelle mit n Zeilen gefuellt und die Zeit angezeigt.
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

static HANDLE lf;
static HWND win;
static char last[1500];
static int deny;                        /* diese Meldung einmal ablehnen  */
static UINT denycode;
static int show, page;
static HWND s_tab, s_list, s_tree, s_stat;

static void put(const char *s)
{
    DWORD n;
    WriteFile(lf, s, lstrlenA(s), &n, 0);
}
static void __cdecl val(const char *f, ...)
{
    char b[1000];
    va_list a;
    va_start(a, f);
    wvsprintfA(b, f, a);
    va_end(a);
    lstrcatA(b, "\r\n");
    put(b);
}
static void __cdecl note(const char *f, ...)
{
    char t[200];
    va_list a;
    va_start(a, f);
    wvsprintfA(t, f, a);
    va_end(a);
    if (lstrlenA(last) + lstrlenA(t) < 900)
        lstrcatA(last, t);
}
static void said(const char *n)
{
    val("%s:%s", n, last);
    last[0] = 0;
}
#define S(h, m, w, l) SendMessageA(h, m, (WPARAM)(w), (LPARAM)(l))

static const char *tname(HWND t, HTREEITEM i)
{
    static char b[4][20];
    static int k;
    TVITEMA q;
    char *p = b[k++ & 3];
    if (!i)
        return "-";
    q.mask = TVIF_TEXT;
    q.hItem = i;
    q.pszText = p;
    q.cchTextMax = 20;
    p[0] = 0;
    S(t, TVM_GETITEMA, 0, &q);
    return p;
}
static LRESULT onshow(NMHDR *n);
static LRESULT notify(NMHDR *n, LPARAM l)
{
    UINT c = n->code;
    LRESULT r = 0;
    if (show)
        return onshow(n);
    if (c == LVN_GETDISPINFOA) {
        LVITEMA *q = &((NMLVDISPINFOA *)l)->item;
        if (q->mask & LVIF_TEXT)
            wsprintfA(q->pszText, "R%d/%d", q->iItem, q->iSubItem);
        if (q->mask & LVIF_IMAGE)
            q->iImage = 1;
        return 0;
    }
    if (c == TVN_GETDISPINFOA) {
        TVITEMA *q = &((NMTVDISPINFOA *)l)->item;
        if (q->mask & TVIF_TEXT)
            wsprintfA(q->pszText, "Ruf%d", q->lParam);
        if (q->mask & TVIF_CHILDREN)
            q->cChildren = 1;
        return 0;
    }
    if (deny && c == denycode) {
        deny = 0;
        r = TRUE;
    }
    switch (c) {
    case HDN_ITEMCHANGINGA: case HDN_ITEMCHANGEDA: case HDN_ITEMCLICKA: case HDN_ITEMDBLCLICKA:
    case HDN_DIVIDERDBLCLICKA: case HDN_BEGINTRACKA: case HDN_TRACKA: case HDN_ENDTRACKA:
        note(" hdn%d(%d", HDN_FIRST - c, ((NMHEADERA *)l)->iItem);
        if (((NMHEADERA *)l)->pitem && (((NMHEADERA *)l)->pitem->mask & HDI_WIDTH))
            note(",w%d", ((NMHEADERA *)l)->pitem->cxy);
        note(")");
        break;
    case TCN_SELCHANGE: case TCN_SELCHANGING:
        note(" tcn%d(%d)", TCN_FIRST - c, S(n->hwndFrom, TCM_GETCURSEL, 0, 0));
        break;
    case TCN_KEYDOWN:
        note(" tcnkey(%d)", ((NMTCKEYDOWN *)l)->wVKey);
        break;
    case LVN_ITEMCHANGING: case LVN_ITEMCHANGED: {
        NMLISTVIEW *q = (NMLISTVIEW *)l;
        note(" %s(%d.%d,%x>%x,%x)", c == LVN_ITEMCHANGING ? "ing" : "ed", q->iItem, q->iSubItem, q->uOldState, q->uNewState,
             q->uChanged);
        break;
    }
    case LVN_INSERTITEM: case LVN_DELETEITEM: case LVN_DELETEALLITEMS: case LVN_BEGINDRAG: case LVN_BEGINRDRAG:
    case LVN_COLUMNCLICK:
        note(" lvn%d(%d.%d)", LVN_FIRST - c, ((NMLISTVIEW *)l)->iItem, ((NMLISTVIEW *)l)->iSubItem);
        break;
    case LVN_ITEMACTIVATE:              /* aeltere Fassungen: nur NMHDR */
        note(" aktiv");
        break;
    case LVN_BEGINLABELEDITA:
        note(" lvbeg(%d,%s)", ((NMLVDISPINFOA *)l)->item.iItem, ((NMLVDISPINFOA *)l)->item.pszText);
        break;
    case LVN_ENDLABELEDITA:
        note(" lvend(%d,%s)", ((NMLVDISPINFOA *)l)->item.iItem,
             ((NMLVDISPINFOA *)l)->item.pszText ? ((NMLVDISPINFOA *)l)->item.pszText : "0");
        return TRUE;
    case LVN_KEYDOWN:
        note(" lvkey(%d)", ((NMLVKEYDOWN *)l)->wVKey);
        break;
    case TVN_SELCHANGINGA: case TVN_SELCHANGEDA: {
        NMTREEVIEWA *q = (NMTREEVIEWA *)l;
        note(" sel%s(%s>%s,%d)", c == TVN_SELCHANGINGA ? "ing" : "ed", tname(n->hwndFrom, q->itemOld.hItem),
             tname(n->hwndFrom, q->itemNew.hItem), q->action);
        break;
    }
    case TVN_ITEMEXPANDINGA: case TVN_ITEMEXPANDEDA: case TVN_BEGINDRAGA: case TVN_BEGINRDRAGA:
        note(" tvn%d(%s,%d)", TVN_FIRST - c, tname(n->hwndFrom, ((NMTREEVIEWA *)l)->itemNew.hItem), ((NMTREEVIEWA *)l)->action);
        break;
    case TVN_DELETEITEMA:
        note(" del(%d)", ((NMTREEVIEWA *)l)->itemOld.lParam);
        break;
    case TVN_BEGINLABELEDITA:
        note(" tvbeg(%s)", ((NMTVDISPINFOA *)l)->item.pszText);
        break;
    case TVN_ENDLABELEDITA:
        note(" tvend(%s)", ((NMTVDISPINFOA *)l)->item.pszText ? ((NMTVDISPINFOA *)l)->item.pszText : "0");
        return TRUE;
    case TVN_KEYDOWN:
        note(" tvkey(%d)", ((NMTVKEYDOWN *)l)->wVKey);
        break;
    default:
        if (c <= NM_FIRST - 2 && c >= NM_FIRST - 6)
            note(" nm%d", 0U - c);
    }
    return r;
}
static void resize(void);
static LRESULT CALLBACK Main(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_NOTIFY:
        return notify((NMHDR *)l, l);
    case WM_SIZE:
        if (show)
            resize();
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}
static HWND make(const char *c, LONG st, int w, int h)
{
    return CreateWindowExA(0, c, "", st | WS_CHILD | WS_VISIBLE, 10, 10, w, h, win, (HMENU)100, GetModuleHandleA(0), 0);
}
static void mouse(HWND h, UINT m, WPARAM w, int x, int y) { S(h, m, w, MAKELONG(x, y)); }
static void clickat(HWND h, int x, int y, WPARAM k)
{
    PostMessageA(h, WM_LBUTTONUP, k & ~MK_LBUTTON, MAKELONG(x, y));     /* Wine wartet beim Druecken darauf */
    mouse(h, WM_LBUTTONDOWN, MK_LBUTTON | k, x, y);
}
/* Karten warten beim Druecken nicht; AT-DOS verteilt Mausnachrichten aus der
   Schlange nach dem echten Zeiger (WM_NCHITTEST), daher direkt */
static void clicktab(HWND h, int x, int y)
{
    mouse(h, WM_LBUTTONDOWN, MK_LBUTTON, x, y);
    mouse(h, WM_LBUTTONUP, 0, x, y);
}
static void pump(void)
{
    MSG m;
    while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
}
static void key(HWND h, int k)
{
    S(h, WM_KEYDOWN, k, 1);
    S(h, WM_KEYUP, k, 0xC0000001UL);
}
static HIMAGELIST pics(int n, int k)
{
    HIMAGELIST l = ImageList_Create(k, k, ILC_COLOR | ILC_MASK, n, 1);
    static const COLORREF f[4] = { RGB(255, 0, 0), RGB(0, 128, 0), RGB(0, 0, 255), RGB(255, 255, 0) };
    HDC s = GetDC(0), dc = CreateCompatibleDC(s);
    HBITMAP b = CreateCompatibleBitmap(s, n * k, k);
    HGDIOBJ o = SelectObject(dc, b);
    RECT r;
    int i;
    PatBlt(dc, 0, 0, n * k, k, WHITENESS);
    for (i = 0; i < n; i++) {
        HGDIOBJ q = SelectObject(dc, CreateSolidBrush(f[i & 3]));
        SetRect(&r, i * k + 1, k / 6, i * k + k - 1, k - k / 6);
        Rectangle(dc, r.left, r.top, r.right, r.bottom);
        Rectangle(dc, r.left, r.top - k / 8, r.left + k / 2, r.top + 1);
        DeleteObject(SelectObject(dc, q));
    }
    SelectObject(dc, o);
    DeleteDC(dc);
    ReleaseDC(0, s);
    ImageList_AddMasked(l, b, RGB(255, 255, 255));
    DeleteObject(b);
    return l;
}

/* ---- Spaltenkopf --------------------------------------------------------------------------------- */
static void header(void)
{
    HWND h = make(WC_HEADERA, HDS_HORZ | HDS_BUTTONS, 300, 20);
    static const char *const t[] = { "Eins", "Zwei", "Drei" };
    HDITEMA q;
    HDHITTESTINFO x;
    HDLAYOUT y;
    WINDOWPOS w;
    RECT r;
    char b[40];
    int i, o[3];
    for (i = 0; i < 3; i++) {
        q.mask = HDI_TEXT | HDI_WIDTH | HDI_FORMAT | HDI_LPARAM;
        q.pszText = (char *)t[i];
        q.cxy = 60 + 20 * i;
        q.fmt = HDF_STRING | i;
        q.lParam = 100 + i;
        val("kopf.ein %d", S(h, HDM_INSERTITEMA, 99, &q));
    }
    val("kopf.n %d %d", S(h, HDM_GETITEMCOUNT, 0, 0), S(h, HDM_INSERTITEMA, 0, 0));
    q.mask = HDI_TEXT | HDI_WIDTH | HDI_FORMAT | HDI_LPARAM | HDI_ORDER;
    q.pszText = b;
    q.cchTextMax = sizeof(b);
    i = S(h, HDM_GETITEMA, 1, &q);
    val("kopf.lies %d '%s' %d %x %d %d", i, b, q.cxy, q.fmt, q.lParam, q.iOrder);
    val("kopf.lies9 %d", S(h, HDM_GETITEMA, 9, &q));
    S(h, HDM_GETITEMRECT, 1, &r);
    val("kopf.lage %d %d %d", r.left, r.top, r.right);
    said("kopf.still");
    q.mask = HDI_WIDTH;
    q.cxy = 70;
    val("kopf.setz %d", S(h, HDM_SETITEMA, 0, &q));
    said("kopf.setz");
    deny = 1, denycode = HDN_ITEMCHANGINGA;
    q.cxy = 90;
    val("kopf.nein %d", S(h, HDM_SETITEMA, 0, &q));
    said("kopf.nein");
    S(h, HDM_GETITEMA, 0, &q);
    val("kopf.breit %d", q.cxy);
    for (i = 0; i < 9; i++) {
        static const int px[9] = { 30, 68, 74, 100, 148, 248, 254, 290, -5 };
        x.pt.x = px[i];
        x.pt.y = 5;
        S(h, HDM_HITTEST, 0, &x);
        val("kopf.treffer %d: %d %x", px[i], x.iItem, x.flags);
    }
    SetRect(&r, 5, 6, 205, 106);
    y.prc = &r;
    y.pwpos = &w;
    i = S(h, HDM_LAYOUT, 0, &y);
    val("kopf.layout %d %d %d %d %d %d", i, w.x, w.y, w.cx, w.cy == r.top - 6, r.bottom);
    o[0] = 2, o[1] = 0, o[2] = 1;
    val("kopf.folge %d %d %d", S(h, HDM_SETORDERARRAY, 3, o), S(h, HDM_ORDERTOINDEX, 0, 0), S(h, HDM_ORDERTOINDEX, 2, 0));
    S(h, HDM_GETITEMRECT, 0, &r);
    val("kopf.lage0 %d %d", r.left, r.right);
    o[0] = 0, o[1] = 1, o[2] = 2;
    S(h, HDM_SETORDERARRAY, 3, o);
    last[0] = 0;
    mouse(h, WM_LBUTTONDOWN, MK_LBUTTON, 30, 8);
    mouse(h, WM_LBUTTONUP, 0, 31, 8);
    said("kopf.klick");
    mouse(h, WM_LBUTTONDOWN, MK_LBUTTON, 30, 8);
    mouse(h, WM_MOUSEMOVE, MK_LBUTTON, 100, 8);
    mouse(h, WM_LBUTTONUP, 0, 100, 8);
    said("#kopf.daneben");
    mouse(h, WM_LBUTTONDBLCLK, MK_LBUTTON, 30, 8);
    mouse(h, WM_LBUTTONDBLCLK, MK_LBUTTON, 69, 8);
    said("kopf.doppelt");
    mouse(h, WM_LBUTTONDOWN, MK_LBUTTON, 69, 8);
    mouse(h, WM_MOUSEMOVE, MK_LBUTTON, 89, 8);
    mouse(h, WM_LBUTTONUP, 0, 89, 8);
    said("#kopf.zieh");
    q.mask = HDI_WIDTH;
    S(h, HDM_GETITEMA, 0, &q);
    val("kopf.nachher %d", q.cxy);
    val("kopf.weg %d %d %d", S(h, HDM_DELETEITEM, 1, 0), S(h, HDM_GETITEMCOUNT, 0, 0), S(h, HDM_DELETEITEM, 5, 0));
    S(h, HDM_GETITEMRECT, 1, &r);
    val("kopf.lage1 %d", r.right - r.left);
    last[0] = 0;
    DestroyWindow(h);
}

/* ---- Registerkarten ------------------------------------------------------------------------------- */
static void tabs(void)
{
    HWND h = make(WC_TABCONTROLA, 0, 300, 100);
    TCITEMA q;
    TCHITTESTINFO x;
    char b[20];
    int i, k;
    RECT r, s, c;
    val("karte.leer %d %d", S(h, TCM_GETITEMCOUNT, 0, 0), S(h, TCM_GETCURSEL, 0, 0));
    for (i = 0; i < 4; i++) {
        q.mask = TCIF_TEXT | TCIF_PARAM;
        wsprintfA(b, "Karte %d", i);
        q.pszText = b;
        q.lParam = 50 + i;
        val("karte.ein %d", S(h, TCM_INSERTITEMA, i == 3 ? 0 : 99, &q));
    }
    val("karte.wahl %d %d", S(h, TCM_GETITEMCOUNT, 0, 0), S(h, TCM_GETCURSEL, 0, 0));
    q.mask = TCIF_TEXT | TCIF_PARAM | TCIF_IMAGE;
    q.pszText = b;
    q.cchTextMax = sizeof(b);
    k = S(h, TCM_GETITEMA, 0, &q);
    val("karte.lies %d '%s' %d %d", k, b, q.lParam, q.iImage);
    val("karte.lies9 %d", S(h, TCM_GETITEMA, 9, &q));
    val("karte.setz %d %d", S(h, TCM_SETCURSEL, 2, 0), S(h, TCM_GETCURSEL, 0, 0));
    val("karte.setz9 %d %d", S(h, TCM_SETCURSEL, 9, 0), S(h, TCM_GETCURSEL, 0, 0));
    said("karte.still");
    S(h, TCM_SETCURSEL, 0, 0);
    S(h, TCM_GETITEMRECT, 1, &r);
    S(h, TCM_GETITEMRECT, 2, &s);
    val("karte.lage %d %d %d %d", r.top, s.left == r.right, s.top, s.bottom == r.bottom);
    S(h, TCM_GETITEMRECT, 0, &s);
    val("karte.lage0 %d %d %d", s.left, s.top, s.bottom - r.bottom);
    val("#karte.hoch %d breit %d", r.bottom - r.top, r.right - r.left);
    x.pt.x = r.left + 10;
    x.pt.y = r.top + 5;
    k = S(h, TCM_HITTEST, 0, &x);
    val("karte.treffer %d %x", k, x.flags);
    x.pt.y = 80;
    k = S(h, TCM_HITTEST, 0, &x);
    val("karte.treffer2 %d %x", k, x.flags);
    SetRect(&c, 0, 0, 300, 100);
    S(h, TCM_ADJUSTRECT, 0, &c);
    val("karte.innen %d %d %d %d", c.left, c.top - r.bottom, c.right, c.bottom);
    S(h, TCM_ADJUSTRECT, 1, &c);
    val("karte.aussen %d %d %d %d", c.left, c.top, c.right, c.bottom);
    last[0] = 0;
    clicktab(h, r.left + 10, r.top + 5);
    pump();
    said("karte.klick");
    deny = 1, denycode = TCN_SELCHANGING;
    clicktab(h, s.left + 10, r.top + 5);
    pump();
    said("karte.nein");
    val("karte.bleibt %d", S(h, TCM_GETCURSEL, 0, 0));
    key(h, VK_RIGHT);
    said("karte.rechts");
    val("karte.weg %d %d %d", S(h, TCM_DELETEITEM, 0, 0), S(h, TCM_GETCURSEL, 0, 0), S(h, TCM_GETITEMCOUNT, 0, 0));
    val("karte.weg1 %d %d", S(h, TCM_DELETEITEM, 1, 0), S(h, TCM_GETCURSEL, 0, 0));
    val("karte.zeilen %d", S(h, TCM_GETROWCOUNT, 0, 0));
    val("karte.alle %d %d", S(h, TCM_DELETEALLITEMS, 0, 0), S(h, TCM_GETITEMCOUNT, 0, 0));
    DestroyWindow(h);
    h = make(WC_TABCONTROLA, TCS_MULTILINE | TCS_FIXEDWIDTH, 200, 100);
    S(h, TCM_SETITEMSIZE, 0, MAKELONG(60, 20));
    for (i = 0; i < 7; i++) {
        q.mask = TCIF_TEXT;
        q.pszText = "Fest";
        S(h, TCM_INSERTITEMA, i, &q);
    }
    val("karte.fest %d", S(h, TCM_GETROWCOUNT, 0, 0));
    S(h, TCM_GETITEMRECT, 1, &r);
    val("karte.fest1 %d %d", r.right - r.left, r.bottom - r.top);
    S(h, TCM_SETCURSEL, 6, 0);
    S(h, TCM_GETITEMRECT, 6, &r);
    S(h, TCM_GETITEMRECT, 1, &s);
    val("karte.vorn %d", r.top > s.top);
    val("karte.groesse %x", S(h, TCM_SETITEMSIZE, 0, MAKELONG(70, 22)));
    DestroyWindow(h);
    last[0] = 0;
}

/* ---- Liste ---------------------------------------------------------------------------------------- */
static int CALLBACK absteigend(LPARAM a, LPARAM b, LPARAM c) { return c * (int)(b - a); }
static void addrow(HWND h, int i, const char *t, int p)
{
    LVITEMA q;
    q.mask = LVIF_TEXT | LVIF_PARAM;
    q.iItem = i;
    q.iSubItem = 0;
    q.pszText = (char *)t;
    q.lParam = p;
    val("liste.ein %d", S(h, LVM_INSERTITEMA, 0, &q));
}
static void order(HWND h, const char *n)
{
    char b[200], t[30];
    LVITEMA q;
    int i, k = S(h, LVM_GETITEMCOUNT, 0, 0);
    b[0] = 0;
    for (i = 0; i < k && i < 12; i++) {
        q.iSubItem = 0;
        q.pszText = t;
        q.cchTextMax = sizeof(t);
        S(h, LVM_GETITEMTEXTA, i, &q);
        lstrcatA(b, " ");
        lstrcatA(b, t);
    }
    val("%s%s", n, b);
}
static void setst(HWND h, int i, UINT s, UINT m)
{
    LVITEMA q;
    q.state = s;
    q.stateMask = m;
    S(h, LVM_SETITEMSTATE, i, &q);
}
static void list(void)
{
    HWND h = make(WC_LISTVIEWA, LVS_REPORT | LVS_EDITLABELS | LVS_SHOWSELALWAYS, 260, 120), k;
    static const char *const sp[] = { "Name", "Groesse", "Art" };
    static const char *const nm[] = { "Birne", "Apfel", "Dattel", "Citrone", "Erdbeere", "Feige" };
    LVCOLUMNA c;
    LVITEMA q;
    LVFINDINFOA f;
    LVHITTESTINFO x;
    char b[60];
    int i, z;
    RECT r, s;
    for (i = 0; i < 3; i++) {
        c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
        c.fmt = i == 1 ? LVCFMT_RIGHT : LVCFMT_LEFT;
        c.cx = 100 - 20 * i;
        c.pszText = (char *)sp[i];
        c.iSubItem = i;
        val("liste.spalte %d", S(h, LVM_INSERTCOLUMNA, i, &c));
    }
    last[0] = 0;
    for (i = 0; i < 6; i++)
        addrow(h, i == 5 ? 2 : 99, nm[i], 10 + i);
    said("liste.neu");
    order(h, "liste.folge");
    for (i = 0; i < 6; i++) {
        q.iSubItem = 1;
        q.pszText = i == 1 ? LPSTR_TEXTCALLBACKA : "123";
        val("liste.unter %d", S(h, LVM_SETITEMTEXTA, i, &q));
    }
    said("liste.unter");
    q.mask = LVIF_TEXT | LVIF_PARAM | LVIF_STATE;
    q.stateMask = ~0U;
    q.iItem = 1;
    q.iSubItem = 1;
    q.pszText = b;
    q.cchTextMax = sizeof(b);
    z = S(h, LVM_GETITEMA, 0, &q);
    val("liste.lies %d '%s' %x", z, q.pszText, q.state);
    q.iSubItem = 0;
    z = S(h, LVM_GETITEMA, 0, &q);
    val("liste.lies0 %d '%s' %d %x", z, b, q.lParam, q.state);
    q.iItem = 77;
    val("liste.lies77 %d", S(h, LVM_GETITEMA, 0, &q));
    c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
    c.pszText = b;
    c.cchTextMax = sizeof(b);
    z = S(h, LVM_GETCOLUMNA, 1, &c);
    val("liste.sp1 %d '%s' %d %x %d", z, b, c.cx, c.fmt & 3, c.iSubItem);
    val("liste.kopf %d", (HWND)S(h, LVM_GETHEADER, 0, 0) != 0);
    val("liste.spn %d", S((HWND)S(h, LVM_GETHEADER, 0, 0), HDM_GETITEMCOUNT, 0, 0));
    val("liste.farbe %x %x", S(h, LVM_GETBKCOLOR, 0, 0) == (LRESULT)GetSysColor(COLOR_WINDOW), S(h, LVM_GETTEXTCOLOR, 0, 0));
    /* Auswahl */
    last[0] = 0;
    setst(h, 2, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    said("liste.wahl");
    setst(h, 4, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    said("liste.wahl2");
    setst(h, 4, LVIS_SELECTED, LVIS_SELECTED);
    said("liste.gleich");
    val("liste.zahl %d %d %d %d", S(h, LVM_GETSELECTEDCOUNT, 0, 0), S(h, LVM_GETNEXTITEM, -1, LVNI_SELECTED),
        S(h, LVM_GETNEXTITEM, 2, LVNI_SELECTED), S(h, LVM_GETNEXTITEM, 4, LVNI_SELECTED));
    val("liste.fokus %d %x", S(h, LVM_GETNEXTITEM, -1, LVNI_FOCUSED), S(h, LVM_GETITEMSTATE, 4, ~0U));
    deny = 1, denycode = LVN_ITEMCHANGING;
    setst(h, 0, LVIS_SELECTED, LVIS_SELECTED);
    said("liste.nein");
    val("liste.zahl2 %d", S(h, LVM_GETSELECTEDCOUNT, 0, 0));
    setst(h, -1, 0, LVIS_SELECTED);
    said("liste.keine");
    setst(h, 1, LVIS_CUT, LVIS_CUT);
    val("liste.schnitt %x", S(h, LVM_GETITEMSTATE, 1, LVIS_CUT));
    last[0] = 0;
    /* Suchen, Sortieren */
    f.flags = LVFI_STRING;
    f.psz = "Dattel";
    val("liste.such %d", S(h, LVM_FINDITEMA, -1, &f));
    f.flags = LVFI_STRING | LVFI_PARTIAL;
    f.psz = "ci";
    val("liste.such2 %d %d", S(h, LVM_FINDITEMA, -1, &f), S(h, LVM_FINDITEMA, 5, &f));
    f.flags = LVFI_PARAM;
    f.lParam = 14;
    val("liste.such3 %d", S(h, LVM_FINDITEMA, -1, &f));
    val("liste.sort %d", S(h, LVM_SORTITEMS, 1, absteigend));
    order(h, "liste.folge2");
    val("liste.fokus2 %d", S(h, LVM_GETNEXTITEM, -1, LVNI_FOCUSED));
    said("liste.sort");
    /* Masse */
    S(h, LVM_SETCOLUMNWIDTH, 0, MAKELONG(90, 0));
    said("liste.breite");
    r.left = LVIR_BOUNDS;
    S(h, LVM_GETITEMRECT, 1, &r);
    s.left = LVIR_BOUNDS;
    S(h, LVM_GETITEMRECT, 2, &s);
    val("liste.zeile %d %d %d", r.left, r.right, s.top == r.bottom);
    val("#liste.hoch %d %d", r.top, r.bottom - r.top);
    s.top = 1;
    s.left = LVIR_BOUNDS;
    z = S(h, LVM_GETSUBITEMRECT, 1, &s);
    val("liste.zelle %d %d %d %d", z, s.left, s.right, s.top == r.top);
    x.pt.x = 120;
    x.pt.y = r.top + 3;
    z = S(h, LVM_SUBITEMHITTEST, 0, &x);
    val("liste.treffer %d %d %x", z, x.iSubItem, x.flags);
    x.pt.x = 10;
    z = S(h, LVM_HITTEST, 0, &x);
    val("liste.treffer1 %d %x", z, x.flags);
    x.pt.y = 118;
    z = S(h, LVM_HITTEST, 0, &x);
    val("liste.unten %x", z == -1 ? x.flags : 1);
    x.pt.x = -5;
    x.pt.y = 200;
    z = S(h, LVM_HITTEST, 0, &x);
    val("liste.weg %d %x", z, x.flags);
    /* Tasten und Maus */
    SetFocus(h);
    setst(h, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    last[0] = 0;
    key(h, VK_DOWN);
    said("liste.ab");
    key(h, VK_END);
    said("liste.ende");
    key(h, VK_UP);
    said("liste.auf");
    key(h, VK_RETURN);
    said("liste.enter");
    clickat(h, 20, r.top + 3, 0);
    pump();
    said("liste.klick");
    clickat(h, 20, r.top + 3 + r.bottom - r.top, MK_CONTROL);
    pump();
    val("liste.strg %d", S(h, LVM_GETSELECTEDCOUNT, 0, 0));
    clickat(h, 20, r.top + 3, 0);
    pump();
    val("liste.wieder %d %d", S(h, LVM_GETSELECTEDCOUNT, 0, 0), S(h, LVM_GETNEXTITEM, -1, LVNI_SELECTED));
    last[0] = 0;
    PostMessageA(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELONG(60, r.top + 30));
    PostMessageA(h, WM_LBUTTONUP, 0, MAKELONG(60, r.top + 30));
    mouse(h, WM_LBUTTONDOWN, MK_LBUTTON, 20, r.top + 3);
    pump();
    said("#liste.zieh");
    /* Umbenennen */
    k = (HWND)S(h, LVM_EDITLABELA, 1, 0);
    val("liste.feld %d", k != 0 && k == (HWND)S(h, LVM_GETEDITCONTROL, 0, 0));
    SetWindowTextA(k, "Neuer Name");
    last[0] = 0;
    S(k, WM_KEYDOWN, VK_RETURN, 1);
    said("liste.umben");
    order(h, "liste.folge3");
    /* Loeschen */
    setst(h, 3, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    last[0] = 0;
    val("liste.del %d %d", S(h, LVM_DELETEITEM, 0, 0), S(h, LVM_GETNEXTITEM, -1, LVNI_FOCUSED));
    said("liste.del");
    val("liste.del9 %d", S(h, LVM_DELETEITEM, 9, 0));
    val("liste.spweg %d", S(h, LVM_DELETECOLUMN, 1, 0));
    c.mask = LVCF_TEXT;
    S(h, LVM_GETCOLUMNA, 1, &c);
    val("liste.sprest %s", b);
    last[0] = 0;
    val("liste.leer %d %d", S(h, LVM_DELETEALLITEMS, 0, 0), S(h, LVM_GETITEMCOUNT, 0, 0));
    said("liste.leer");
    DestroyWindow(h);

    h = make(WC_LISTVIEWA, LVS_LIST | LVS_SORTASCENDING | LVS_SINGLESEL, 260, 120);
    last[0] = 0;
    for (i = 0; i < 6; i++)
        addrow(h, 0, nm[i], i);
    order(h, "liste.sortiert");
    setst(h, 1, LVIS_SELECTED, LVIS_SELECTED);
    setst(h, 3, LVIS_SELECTED, LVIS_SELECTED);
    val("liste.eins %d %d", S(h, LVM_GETSELECTEDCOUNT, 0, 0), S(h, LVM_GETNEXTITEM, -1, LVNI_SELECTED));
    val("liste.oben %d", S(h, LVM_GETTOPINDEX, 0, 0));
    DestroyWindow(h);

    h = make(WC_LISTVIEWA, LVS_REPORT | LVS_OWNERDATA, 260, 120);
    c.mask = LVCF_TEXT | LVCF_WIDTH;
    c.pszText = "Virtuell";
    c.cx = 120;
    S(h, LVM_INSERTCOLUMNA, 0, &c);
    val("virt.n %d %d", S(h, LVM_SETITEMCOUNT, 100000, 0), S(h, LVM_GETITEMCOUNT, 0, 0));
    q.iSubItem = 0;
    q.pszText = b;
    q.cchTextMax = sizeof(b);
    S(h, LVM_GETITEMTEXTA, 99999, &q);
    val("virt.text %s", b);
    val("virt.sicht %d", S(h, LVM_ENSUREVISIBLE, 99999, 0));
    i = S(h, LVM_GETTOPINDEX, 0, 0) + S(h, LVM_GETCOUNTPERPAGE, 0, 0);
    val("virt.oben %d", i);
    setst(h, 50000, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    val("virt.wahl %d %d", S(h, LVM_GETNEXTITEM, -1, LVNI_SELECTED), S(h, LVM_GETSELECTEDCOUNT, 0, 0));
    last[0] = 0;
    DestroyWindow(h);
    said("virt.ende");                  /* keine Meldung je Zeile         */
}
static void icons(void)
{
    HWND h = make(WC_LISTVIEWA, LVS_ICON | LVS_SHAREIMAGELISTS | LVS_AUTOARRANGE, 330, 200);
    HIMAGELIST g = pics(4, 32), s = pics(4, 16);
    POINT a, b, c;
    LVITEMA q;
    int i;
    char t[20];
    val("sym.bilder %d %d", S(h, LVM_SETIMAGELIST, LVSIL_NORMAL, g), S(h, LVM_SETIMAGELIST, LVSIL_SMALL, s));
    val("sym.bild %d", (HIMAGELIST)S(h, LVM_GETIMAGELIST, LVSIL_NORMAL, 0) == g);
    for (i = 0; i < 6; i++) {
        q.mask = LVIF_TEXT | LVIF_IMAGE;
        q.iItem = i;
        q.iSubItem = 0;
        wsprintfA(t, "Nr %d", i);
        q.pszText = t;
        q.iImage = i & 3;
        S(h, LVM_INSERTITEMA, 0, &q);
    }
    S(h, LVM_GETITEMPOSITION, 0, &a);
    S(h, LVM_GETITEMPOSITION, 1, &b);
    val("sym.raster %d %d", b.x - a.x == (int)LOWORD(S(h, LVM_GETITEMSPACING, 0, 0)), b.y == a.y);
    for (i = 1; i < 6; i++) {
        S(h, LVM_GETITEMPOSITION, i, &c);
        if (c.x == a.x)
            break;
    }
    val("sym.umbruch %d %d", i, c.y - a.y == (int)HIWORD(S(h, LVM_GETITEMSPACING, 0, 0)));
    setst(h, 0, LVIS_FOCUSED | LVIS_SELECTED, LVIS_FOCUSED | LVIS_SELECTED);
    SetFocus(h);
    last[0] = 0;
    key(h, VK_RIGHT);
    said("sym.rechts");
    key(h, VK_DOWN);
    val("sym.ab %d", S(h, LVM_GETNEXTITEM, -1, LVNI_FOCUSED));
    key(h, VK_LEFT);
    val("sym.links %d", S(h, LVM_GETNEXTITEM, -1, LVNI_FOCUSED));
    SetWindowLongA(h, GWL_STYLE, (GetWindowLongA(h, GWL_STYLE) & ~LVS_TYPEMASK) | LVS_SMALLICON);
    val("sym.klein %d", S(h, LVM_GETITEMCOUNT, 0, 0));
    S(h, LVM_GETITEMPOSITION, 0, &a);
    S(h, LVM_GETITEMPOSITION, 1, &b);
    val("sym.klein1 %d %d", b.x > a.x, b.y == a.y);
    SetWindowLongA(h, GWL_STYLE, (GetWindowLongA(h, GWL_STYLE) & ~LVS_TYPEMASK) | LVS_REPORT);
    val("sym.tabelle %d", S(h, LVM_GETITEMCOUNT, 0, 0));
    DestroyWindow(h);
    val("sym.geteilt %d", ImageList_GetImageCount(g));
    ImageList_Destroy(g);
    ImageList_Destroy(s);
    last[0] = 0;
}

/* ---- Baum ------------------------------------------------------------------------------------------- */
static HTREEITEM add(HWND h, HTREEITEM up, HTREEITEM a, const char *t, int p)
{
    TVINSERTSTRUCTA q;
    q.hParent = up;
    q.hInsertAfter = a;
    q.item.mask = TVIF_TEXT | TVIF_PARAM;
    q.item.pszText = (char *)t;
    q.item.lParam = p;
    return (HTREEITEM)S(h, TVM_INSERTITEMA, 0, &q);
}
static HTREEITEM get(HWND h, int c, HTREEITEM i) { return (HTREEITEM)S(h, TVM_GETNEXTITEM, c, i); }
static void kids(HWND h, const char *n, HTREEITEM i)
{
    char b[200];
    b[0] = 0;
    for (; i; i = get(h, TVGN_NEXT, i)) {
        lstrcatA(b, " ");
        lstrcatA(b, tname(h, i));
    }
    val("%s%s", n, b);
}
static int CALLBACK tief(LPARAM a, LPARAM b, LPARAM c) { return c * (int)(a - b); }
static void tree(void)
{
    HWND h = make(WC_TREEVIEWA, TVS_HASLINES | TVS_HASBUTTONS | TVS_LINESATROOT | TVS_EDITLABELS, 200, 150), k;
    HTREEITEM a, b, c, a1, a2, a3, a11, x;
    TVITEMA q;
    TVHITTESTINFO t;
    TVSORTCB cb;
    RECT r, s;
    char u[30];
    int i, y;
    val("baum.leer %d %d", S(h, TVM_GETCOUNT, 0, 0), get(h, TVGN_ROOT, 0) != 0);
    a = add(h, TVI_ROOT, TVI_LAST, "A", 1);
    c = add(h, 0, TVI_LAST, "C", 3);
    b = add(h, TVI_ROOT, a, "B", 2);
    a2 = add(h, a, TVI_SORT, "A2", 12);
    a1 = add(h, a, TVI_SORT, "A1", 11);
    a3 = add(h, a, TVI_LAST, LPSTR_TEXTCALLBACKA, 13);
    a11 = add(h, a1, TVI_FIRST, "A11", 111);
    add(h, a1, TVI_FIRST, "A10", 110);
    said("baum.still");
    val("baum.n %d %d", S(h, TVM_GETCOUNT, 0, 0), get(h, TVGN_CARET, 0) != 0);
    kids(h, "baum.wurzel", get(h, TVGN_ROOT, 0));
    kids(h, "baum.a", get(h, TVGN_CHILD, a));
    kids(h, "baum.a1", get(h, TVGN_CHILD, a1));
    val("baum.wege %s %s %s", tname(h, get(h, TVGN_PARENT, a11)), tname(h, get(h, TVGN_PREVIOUS, b)), tname(h, get(h, TVGN_NEXTVISIBLE, a)));
    q.mask = TVIF_TEXT | TVIF_CHILDREN | TVIF_PARAM | TVIF_STATE;
    q.hItem = a;
    q.stateMask = ~0U;
    q.pszText = u;
    q.cchTextMax = sizeof(u);
    i = S(h, TVM_GETITEMA, 0, &q);
    val("baum.lies %d '%s' %d %d %x", i, u, q.cChildren, q.lParam, q.state);
    last[0] = 0;
    val("baum.auf %d %d", S(h, TVM_EXPAND, TVE_EXPAND, a), S(h, TVM_EXPAND, TVE_EXPAND, b));
    said("baum.auf");
    q.mask = TVIF_STATE;
    S(h, TVM_GETITEMA, 0, &q);
    val("baum.zustand %x", q.state);
    val("baum.sicht %s %s", tname(h, get(h, TVGN_NEXTVISIBLE, a)), tname(h, get(h, TVGN_PREVIOUSVISIBLE, b)));
    *(HTREEITEM *)&r = a;
    i = S(h, TVM_GETITEMRECT, 1, &r);
    *(HTREEITEM *)&s = a1;
    S(h, TVM_GETITEMRECT, 1, &s);
    val("baum.lage %d %d %d", i, r.top, s.top - r.bottom < 2);
    val("#baum.text %d %d hoch %d", r.left, s.left, r.bottom - r.top);
    val("baum.stufe %d %d", s.left - r.left, S(h, TVM_GETINDENT, 0, 0));
    *(HTREEITEM *)&s = a11;
    val("baum.zu %d", S(h, TVM_GETITEMRECT, 1, &s));
    y = r.top + (r.bottom - r.top) / 2;
    for (i = 0; i < 4; i++) {
        static const int dx[4] = { -10, 4, 100, 0 };
        t.pt.x = i == 3 ? -4 : r.left + dx[i];
        t.pt.y = y;
        x = (HTREEITEM)S(h, TVM_HITTEST, 0, &t);
        val("baum.treffer%d %s %x", i, tname(h, x), t.flags);
    }
    t.pt.x = 50;
    t.pt.y = 145;
    S(h, TVM_HITTEST, 0, &t);
    val("baum.unten %d %x", t.hItem != 0, t.flags);
    /* Auswahl */
    last[0] = 0;
    val("baum.wahl %d", S(h, TVM_SELECTITEM, TVGN_CARET, b));
    said("baum.wahl");
    val("baum.tief %d", S(h, TVM_SELECTITEM, TVGN_CARET, a11));
    said("baum.tief");
    val("baum.auf2 %x", S(h, TV_FIRST + 39, a1, TVIS_EXPANDED));
    deny = 1, denycode = TVN_SELCHANGINGA;
    val("baum.nein %d", S(h, TVM_SELECTITEM, TVGN_CARET, c));
    said("baum.nein");
    val("baum.klapp %d", S(h, TVM_EXPAND, TVE_COLLAPSE, a1));
    said("baum.klapp");
    val("baum.jetzt %s", tname(h, get(h, TVGN_CARET, 0)));
    /* Tasten */
    SetFocus(h);
    S(h, TVM_SELECTITEM, TVGN_CARET, a);
    last[0] = 0;
    key(h, VK_DOWN);
    said("baum.ab");
    key(h, VK_LEFT);
    said("baum.links");
    key(h, VK_LEFT);
    said("baum.links2");
    key(h, VK_RIGHT);
    said("baum.rechts");
    key(h, VK_RIGHT);
    said("baum.rechts2");
    key(h, VK_END);
    said("baum.ende");
    key(h, VK_HOME);
    said("baum.pos1");
    key(h, VK_RETURN);
    said("baum.enter");
    /* Maus */
    *(HTREEITEM *)&s = b;
    S(h, TVM_GETITEMRECT, 1, &s);
    clickat(h, s.left + 3, s.top + 5, 0);
    pump();
    said("baum.klick");
    clickat(h, r.left - 10, y, 0);
    pump();
    said("baum.knopf");
    mouse(h, WM_LBUTTONDBLCLK, MK_LBUTTON, r.left + 3, y);
    pump();
    said("baum.doppelt");
    /* Umbenennen */
    k = (HWND)S(h, TVM_EDITLABELA, 0, b);
    val("baum.feld %d", k != 0 && k == (HWND)S(h, TVM_GETEDITCONTROL, 0, 0));
    SetWindowTextA(k, "Bneu");
    last[0] = 0;
    val("baum.fertig %d", S(h, TVM_ENDEDITLABELNOW, 0, 0));
    said("#baum.umben");
    val("baum.neu %s", tname(h, b));
    /* Sortieren, Loeschen */
    cb.hParent = TVI_ROOT;
    cb.lpfnCompare = tief;
    cb.lParam = -1;
    val("baum.sort %d", S(h, TVM_SORTCHILDRENCB, 0, &cb));
    kids(h, "baum.folge", get(h, TVGN_ROOT, 0));
    val("baum.sort2 %d", S(h, TVM_SORTCHILDREN, 0, TVI_ROOT));
    kids(h, "baum.folge2", get(h, TVGN_ROOT, 0));
    S(h, TVM_SELECTITEM, TVGN_CARET, a2);
    last[0] = 0;
    val("baum.weg %d", S(h, TVM_DELETEITEM, 0, a2));
    said("baum.weg");
    kids(h, "baum.rest", get(h, TVGN_CHILD, a));
    val("baum.weg2 %d %d", S(h, TVM_DELETEITEM, 0, a), S(h, TVM_GETCOUNT, 0, 0));
    said("baum.weg2");
    val("baum.alle %d %d", S(h, TVM_DELETEITEM, 0, TVI_ROOT), S(h, TVM_GETCOUNT, 0, 0));
    said("baum.alle");
    for (i = 0; i < 40; i++) {
        wsprintfA(u, "Z%d", i);
        x = add(h, TVI_ROOT, TVI_LAST, u, i);
    }
    last[0] = 0;
    val("baum.roll %d", S(h, TVM_ENSUREVISIBLE, 0, x));
    a = get(h, TVGN_FIRSTVISIBLE, 0);
    for (i = 0; a; a = get(h, TVGN_NEXTVISIBLE, a))
        i++;
    val("baum.seite %d", i == S(h, TVM_GETVISIBLECOUNT, 0, 0));
    S(h, TVM_SELECTITEM, TVGN_FIRSTVISIBLE, get(h, TVGN_ROOT, 0));
    val("baum.oben %s", tname(h, get(h, TVGN_FIRSTVISIBLE, 0)));
    (void)a3;
    DestroyWindow(h);
    last[0] = 0;
}

/* ---- zum Ansehen ------------------------------------------------------------------------------------ */
static DWORD fillms;
static void resize(void)
{
    RECT c, r;
    int x;
    if (!s_tab)
        return;
    GetClientRect(win, &c);
    S(s_stat, WM_SIZE, 0, 0);
    GetWindowRect(s_stat, &r);
    c.bottom -= r.bottom - r.top;
    MoveWindow(s_tab, 0, 0, c.right, c.bottom, TRUE);
    S(s_tab, TCM_ADJUSTRECT, 0, &c);
    x = c.right / 3;
    MoveWindow(s_tree, c.left, c.top, x - 4, c.bottom - c.top, TRUE);
    MoveWindow(s_list, c.left + x, c.top, c.right - c.left - x, c.bottom - c.top, TRUE);
}
static int CALLBACK bycol(LPARAM a, LPARAM b, LPARAM c)
{
    int x = c ? (a * 7919) % 1000 : a, y = c ? (b * 7919) % 1000 : b;
    return c < 0 ? y - x : x - y;
}
static LRESULT onshow(NMHDR *n)
{
    char b[80];
    if (n->code == TCN_SELCHANGE) {
        static const LONG st[4] = { LVS_REPORT, LVS_ICON, LVS_SMALLICON, LVS_LIST };
        page = S(s_tab, TCM_GETCURSEL, 0, 0);
        SetWindowLongA(s_list, GWL_STYLE, (GetWindowLongA(s_list, GWL_STYLE) & ~LVS_TYPEMASK) | st[page & 3]);
    }
    if (n->code == TVN_SELCHANGEDA) {
        wsprintfA(b, "Baum: %s", tname(s_tree, ((NMTREEVIEWA *)n)->itemNew.hItem));
        S(s_stat, SB_SETTEXTA, 1, b);
    }
    if (n->code == LVN_ITEMCHANGED) {
        wsprintfA(b, "%d gew\344hlt", S(s_list, LVM_GETSELECTEDCOUNT, 0, 0));
        S(s_stat, SB_SETTEXTA, 2, b);
    }
    if (n->code == LVN_COLUMNCLICK)
        S(s_list, LVM_SORTITEMS, ((NMLISTVIEW *)n)->iSubItem, bycol);
    return n->code == LVN_ENDLABELEDITA || n->code == TVN_ENDLABELEDITA;
}
static void view(int rows)
{
    static const char *const kt[4] = { "Tabelle", "Symbole", "Kleine Symbole", "Liste" };
    static const char *const sp[3] = { "Name", "Gr\366\337e", "Ge\344ndert" };
    HIMAGELIST g = pics(4, 32), k = pics(4, 16);
    TCITEMA t;
    LVCOLUMNA c;
    LVITEMA q;
    TVINSERTSTRUCTA v;
    HTREEITEM a, b;
    char x[60];
    int i, j, p[3] = { 150, 300, -1 };
    DWORD t0;
    show = 1;
    s_stat = CreateStatusWindowA(WS_CHILD | WS_VISIBLE, "", win, 3);
    S(s_stat, SB_SETPARTS, 3, p);
    s_tab = make(WC_TABCONTROLA, WS_CLIPSIBLINGS, 10, 10);
    s_tree = CreateWindowExA(0, WC_TREEVIEWA, "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | TVS_HASLINES | TVS_HASBUTTONS |
                             TVS_LINESATROOT | TVS_EDITLABELS | TVS_SHOWSELALWAYS, 0, 0, 10, 10, win, (HMENU)1, 0, 0);
    s_list = CreateWindowExA(0, WC_LISTVIEWA, "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | LVS_REPORT | LVS_EDITLABELS |
                             LVS_SHOWSELALWAYS | LVS_AUTOARRANGE, 0, 0, 10, 10, win, (HMENU)2, 0, 0);
    SetWindowPos(s_tree, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetWindowPos(s_list, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    for (i = 0; i < 4; i++) {
        t.mask = TCIF_TEXT | TCIF_IMAGE;
        t.pszText = (char *)kt[i];
        t.iImage = i;
        S(s_tab, TCM_INSERTITEMA, i, &t);
    }
    S(s_tab, TCM_SETIMAGELIST, 0, k);
    S(s_list, LVM_SETIMAGELIST, LVSIL_NORMAL, g);
    S(s_list, LVM_SETIMAGELIST, LVSIL_SMALL, pics(4, 16));
    S(s_tree, TVM_SETIMAGELIST, 0, k);
    for (i = 0; i < 3; i++) {
        c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        c.fmt = i == 1 ? LVCFMT_RIGHT : 0;
        c.cx = i ? 80 : 150;
        c.pszText = (char *)sp[i];
        S(s_list, LVM_INSERTCOLUMNA, i, &c);
    }
    resize();
    t0 = GetTickCount();
    S(s_list, WM_SETREDRAW, 0, 0);
    for (i = 0; i < rows; i++) {
        q.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM;
        q.iItem = i;
        q.iSubItem = 0;
        q.iImage = i & 3;
        q.lParam = i;
        q.pszText = x;
        wsprintfA(x, "Datei %d.txt", i);
        S(s_list, LVM_INSERTITEMA, 0, &q);
        wsprintfA(x, "%d", (i * 7919) % 1000);
        q.iSubItem = 1;
        S(s_list, LVM_SETITEMTEXTA, i, &q);
        wsprintfA(x, "%d.12.96", 1 + i % 28);
        q.iSubItem = 2;
        S(s_list, LVM_SETITEMTEXTA, i, &q);
    }
    S(s_list, WM_SETREDRAW, 1, 0);
    UpdateWindow(s_list);
    fillms = GetTickCount() - t0;
    for (i = 0; i < 5; i++) {
        v.hParent = TVI_ROOT;
        v.hInsertAfter = TVI_LAST;
        v.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE;
        v.item.pszText = x;
        v.item.iImage = 0;
        v.item.iSelectedImage = 1;
        wsprintfA(x, "Ordner %d", i + 1);
        a = (HTREEITEM)S(s_tree, TVM_INSERTITEMA, 0, &v);
        for (j = 0; j < 4; j++) {
            v.hParent = a;
            wsprintfA(x, "Unterordner %d.%d", i + 1, j + 1);
            b = (HTREEITEM)S(s_tree, TVM_INSERTITEMA, 0, &v);
            v.hParent = b;
            S(s_tree, TVM_INSERTITEMA, 0, &v);
        }
        if (!i)
            S(s_tree, TVM_EXPAND, TVE_EXPAND, a);
    }
    wsprintfA(x, "%d Zeilen, %ld ms", rows, fillms);
    S(s_stat, SB_SETTEXTA, 0, x);
}
void WINAPI start(void)
{
    static WNDCLASSA c;
    MSG m;
    const char *l = GetCommandLineA();
    int s = 0, n = 0;
    for (; *l; l++)
        if (l[0] == '/' && l[1] == 'S')
            s = 1;
        else if (l[0] == '/' && l[1] == 'T')
            for (s = 2, l += 2; *l; l++)
                if (*l >= '0' && *l <= '9')
                    n = n * 10 + *l - '0';
                else if (n)
                    break;
    InitCommonControls();
    c.lpfnWndProc = Main;
    c.hInstance = GetModuleHandleA(0);
    c.hCursor = LoadCursorA(0, IDC_ARROW);
    c.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    c.lpszClassName = "W32L";
    RegisterClassA(&c);
    win = CreateWindowExA(0, "W32L", "COMCTL32: Listen", WS_OVERLAPPEDWINDOW, 10, 10, 560, 380, 0, 0, c.hInstance, 0);
    ShowWindow(win, SW_SHOW);
    UpdateWindow(win);
    if (s < 2) {
        lf = CreateFileA("W32LTEST.LOG", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
        header();
        tabs();
        list();
        icons();
        tree();
        CloseHandle(lf);
    }
    if (s) {
        view(n ? n : 40);
        while (GetMessageA(&m, 0, 0, 0)) {
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
    }
    ExitProcess(0);
}
