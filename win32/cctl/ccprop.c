/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * COMCTL32.DLL - PropertySheet: Dialog mit Registerkarten. Jede Seite ist ein
 * Kind-Dialog aus der Vorlage des Programms, angelegt erst beim Aufschlagen.
 * Die Reiter malt der Rahmen selbst (ein Steuerelement SysTabControl32 gibt es
 * noch nicht, PSM_GETTABCONTROL liefert 0). Assistenten (PSH_WIZARD) gehen
 * nicht. Meldungen an die Seiten (PSN_*) und Nachrichten an den Rahmen (PSM_*)
 * nach prsht.h.
 */
#include "cc.h"
#include <winnls.h>
#include <prsht.h>

#define ID_APPLY 0x3021
#define NTAB  32
#define PG_KENN 0x47504343UL
struct pg { DWORD kenn; PROPSHEETPAGEA p; };        /* HPROPSHEETPAGE     */
struct tab { struct pg *pg; HWND h; char *cap; BYTE dirty; RECT r; };
struct sheet {
    HWND h, own;
    HFONT font;
    int  n, cur, rc, done, noapply, modeless;
    UINT fl;
    RECT box;                                       /* Flaeche der Seiten */
    PFNPROPSHEETCALLBACK cb;
    struct tab t[NTAB];
};
#define DE ((GetUserDefaultLangID() & 0x3FF) == LANG_GERMAN)

CC HPROPSHEETPAGE WINAPI CreatePropertySheetPageA(LPCPROPSHEETPAGEA p)
{
    struct pg *g;
    UINT n;
    if (!p || p->dwSize < 40 || !(g = cc_alloc(sizeof(*g))))
        return 0;
    n = p->dwSize < sizeof(g->p) ? p->dwSize : sizeof(g->p);
    cc_copy(&g->p, p, n);
    g->kenn = PG_KENN;
    return (HPROPSHEETPAGE)g;
}
CC BOOL WINAPI DestroyPropertySheetPage(HPROPSHEETPAGE hp)
{
    struct pg *g = (struct pg *)hp;
    if (!g || g->kenn != PG_KENN)
        return FALSE;
    if ((g->p.dwFlags & PSP_USECALLBACK) && g->p.pfnCallback)
        g->p.pfnCallback(0, PSPCB_RELEASE, &g->p);
    g->kenn = 0;
    cc_free(g);
    return TRUE;
}

/* Vorlage der Seite und ihre Laenge */
static const DLGTEMPLATE *tpl(const PROPSHEETPAGEA *p, DWORD *n)
{
    HRSRC r;
    if (p->dwFlags & PSP_DLGINDIRECT) {
        MEMORY_BASIC_INFORMATION mi;
        *n = 0;
        if (p->pResource && VirtualQuery((LPCVOID)p->pResource, &mi, sizeof(mi))) {
            *n = (DWORD)((char *)mi.BaseAddress + mi.RegionSize - (char *)p->pResource);
            if (*n > 0x8000)
                *n = 0x8000;
        }
        return (const DLGTEMPLATE *)p->pResource;
    }
    if (!(r = FindResourceA(p->hInstance, p->pszTemplate, (LPCSTR)RT_DIALOG)))
        return 0;
    *n = SizeofResource(p->hInstance, r);
    return (const DLGTEMPLATE *)LockResource(LoadResource(p->hInstance, r));
}
static const WORD *over(const WORD *w)              /* Name, Zahl oder 0  */
{
    if (*w == 0xFFFF)
        return w + 2;
    while (*w++)
        ;
    return w;
}
static char *caption(const PROPSHEETPAGEA *p, const DLGTEMPLATE *t)
{
    char b[80];
    b[0] = 0;
    if (p->dwFlags & PSP_USETITLE) {
        if (!CC_CONST(p->pszTitle))
            return cc_dup(p->pszTitle);
        LoadStringA(p->hInstance, LOWORD((DWORD)p->pszTitle), b, sizeof(b));
    } else
        WideCharToMultiByte(CP_ACP, 0, (LPCWSTR)over(over((const WORD *)(t + 1))), -1, b, sizeof(b), 0, 0);
    b[sizeof(b) - 1] = 0;
    return cc_dup(b);
}

static struct sheet *of(HWND h) { return (struct sheet *)GetWindowLongA(h, DWL_USER); }

static LRESULT note(struct sheet *s, int i, UINT code, LPARAM l)
{
    PSHNOTIFY n;
    if (i < 0 || i >= s->n || !s->t[i].h)
        return 0;
    n.hdr.hwndFrom = s->h;
    n.hdr.idFrom = 0;
    n.hdr.code = code;
    n.lParam = l;
    return SendMessageA(s->t[i].h, WM_NOTIFY, 0, (LPARAM)&n);
}
static HWND mkpage(struct sheet *s, int i)
{
    struct tab *t = &s->t[i];
    const DLGTEMPLATE *q;
    DLGTEMPLATE *c;
    DWORD n;
    if (t->h)
        return t->h;
    if (!(q = tpl(&t->pg->p, &n)) || n < sizeof(*q) || !(c = cc_alloc(n)))
        return 0;
    cc_copy(c, q, n);
    c->style &= ~(WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX |
                  WS_VISIBLE | WS_DISABLED | DS_MODALFRAME | DS_ABSALIGN | DS_SYSMODAL);
    c->style |= WS_CHILD | WS_TABSTOP;
    c->x = c->y = 0;
    /* erst hier: MFC setzt in PSPCB_CREATE den Haken fuer dieses Fenster */
    if ((t->pg->p.dwFlags & PSP_USECALLBACK) && t->pg->p.pfnCallback &&
        !t->pg->p.pfnCallback(0, PSPCB_CREATE, &t->pg->p)) {
        cc_free(c);
        return 0;
    }
    t->h = CreateDialogIndirectParamA(t->pg->p.hInstance, c, s->h, t->pg->p.pfnDlgProc, (LPARAM)&t->pg->p);
    cc_free(c);
    if (t->h)
        SetWindowPos(t->h, HWND_TOP, s->box.left + 3, s->box.top + 3, s->box.right - s->box.left - 6,
                     s->box.bottom - s->box.top - 6, SWP_NOACTIVATE);
    return t->h;
}
/* Seite aufschlagen; die alte darf ablehnen, die neue weiterschicken */
static BOOL turn(struct sheet *s, int i)
{
    int k, old = s->cur;
    LRESULT r;
    HWND f;
    if (i < 0 || i >= s->n)
        return FALSE;
    if (i == old)
        return TRUE;
    if (old >= 0 && note(s, old, PSN_KILLACTIVE, 0))
        return FALSE;
    for (k = 0; k < s->n; k++) {
        if (!mkpage(s, i))
            return FALSE;
        r = note(s, i, PSN_SETACTIVE, 0);
        if (!r)
            break;
        if (r == -1)                                /* naechste           */
            i = (i + 1) % s->n;
        else {
            int j;
            for (j = 0; j < s->n && LOWORD((DWORD)s->t[j].pg->p.pszTemplate) != LOWORD(r); j++)
                ;
            if (j == s->n)
                break;
            i = j;
        }
    }
    s->cur = i;
    if (old >= 0 && old != i && s->t[old].h)
        ShowWindow(s->t[old].h, SW_HIDE);
    ShowWindow(s->t[i].h, SW_SHOW);
    InvalidateRect(s->h, 0, TRUE);
    if ((f = GetNextDlgTabItem(s->t[i].h, 0, FALSE)) != 0 && GetFocus() != s->h)
        SetFocus(f);
    return TRUE;
}
static void dirty(struct sheet *s, HWND pg, BYTE v)
{
    int i, any = 0;
    for (i = 0; i < s->n; i++) {
        if (s->t[i].h == pg)
            s->t[i].dirty = v;
        any |= s->t[i].dirty;
    }
    if (GetDlgItem(s->h, ID_APPLY))
        EnableWindow(GetDlgItem(s->h, ID_APPLY), any);
}
/* Alle Seiten uebernehmen; lehnt eine ab, wird sie gezeigt */
static BOOL apply(struct sheet *s, BOOL ok)
{
    int i;
    if (note(s, s->cur, PSN_KILLACTIVE, 0))
        return FALSE;
    for (i = 0; i < s->n; i++) {
        LRESULT r = note(s, i, PSN_APPLY, ok);
        if (r == PSNRET_INVALID || r == PSNRET_INVALID_NOCHANGEPAGE) {
            if (r == PSNRET_INVALID && i != s->cur) {
                ShowWindow(s->t[s->cur].h, SW_HIDE);
                s->cur = -1;
                turn(s, i);
            }
            return FALSE;
        }
    }
    for (i = 0; i < s->n; i++)
        s->t[i].dirty = 0;
    if (!ok) {
        note(s, s->cur, PSN_SETACTIVE, 0);
        dirty(s, 0, 0);
    }
    return TRUE;
}
static void finish(struct sheet *s, int rc)
{
    if (s->rc < 2 || !rc)
        s->rc = rc;
    s->done = 1;
    if (s->modeless)                                /* das Programm raeumt weg */
        ShowWindow(s->h, SW_HIDE);
    else
        PostMessageA(s->h, WM_NULL, 0, 0);          /* Schleife wecken    */
}
static void cancel(struct sheet *s)
{
    int i;
    if (note(s, s->cur, PSN_QUERYCANCEL, 0))
        return;
    for (i = 0; i < s->n; i++)
        note(s, i, PSN_RESET, 0);
    finish(s, 0);
}

/* Lage der Reiter fuer die Breite w -> Hoehe aller Zeilen */
static int tabs(struct sheet *s, int x0, int y0, int w)
{
    HDC dc = GetDC(s->h);
    HGDIOBJ f = SelectObject(dc, s->font);
    SIZE z;
    int i, x = x0, y = y0, hh = 0;
    for (i = 0; i < s->n; i++) {
        GetTextExtentPoint32A(dc, s->t[i].cap, lstrlenA(s->t[i].cap), &z);
        if (!hh)
            hh = z.cy + 8;
        if (x > x0 && x + z.cx + 14 > x0 + w) {
            x = x0;
            y += hh;
        }
        SetRect(&s->t[i].r, x, y, x + z.cx + 14, y + hh);
        x += z.cx + 14;
    }
    SelectObject(dc, f);
    ReleaseDC(s->h, dc);
    return y + hh - y0;
}
static void line(HDC dc, int col, int x, int y, int x2, int y2)
{
    HGDIOBJ o = SelectObject(dc, CreatePen(PS_SOLID, 1, GetSysColor(col)));
    MoveToEx(dc, x, y, 0);
    LineTo(dc, x2, y2);
    DeleteObject(SelectObject(dc, o));
}
static void paint(struct sheet *s)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(s->h, &ps);
    HGDIOBJ f = SelectObject(dc, s->font);
    RECT r = s->box;
    int i, k;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
    FillRect(dc, &r, GetSysColorBrush(COLOR_BTNFACE));
    line(dc, COLOR_BTNHIGHLIGHT, r.left, r.bottom - 1, r.left, r.top);
    line(dc, COLOR_BTNHIGHLIGHT, r.left, r.top, r.right, r.top);
    line(dc, COLOR_BTNSHADOW, r.right - 1, r.top, r.right - 1, r.bottom);
    line(dc, COLOR_BTNSHADOW, r.left, r.bottom - 1, r.right, r.bottom - 1);
    for (k = 0; k < 2; k++)                         /* gewaehlter zuletzt */
        for (i = 0; i < s->n; i++) {
            if ((i == s->cur) != k)
                continue;
            r = s->t[i].r;
            if (!k)
                r.top += 2;
            FillRect(dc, &r, GetSysColorBrush(COLOR_BTNFACE));
            line(dc, COLOR_BTNHIGHLIGHT, r.left, r.bottom - 1, r.left, r.top + 1);
            line(dc, COLOR_BTNHIGHLIGHT, r.left + 1, r.top, r.right - 1, r.top);
            line(dc, COLOR_BTNSHADOW, r.right - 1, r.top + 1, r.right - 1, r.bottom);
            if (k && r.bottom >= s->box.top) {      /* offen zur Seite    */
                RECT q;
                SetRect(&q, r.left + 1, s->box.top, r.right - 1, s->box.top + 1);
                FillRect(dc, &q, GetSysColorBrush(COLOR_BTNFACE));
            } else
                line(dc, COLOR_BTNHIGHLIGHT, r.left, r.bottom - 1, r.right, r.bottom - 1);
            DrawTextA(dc, s->t[i].cap, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    SelectObject(dc, f);
    EndPaint(s->h, &ps);
}
static BOOL addpage(struct sheet *s, struct pg *g)
{
    const DLGTEMPLATE *t;
    DWORD n;
    if (s->n >= NTAB || !g || g->kenn != PG_KENN || !(t = tpl(&g->p, &n)))
        return FALSE;
    s->t[s->n].pg = g;
    s->t[s->n].cap = caption(&g->p, t);
    s->n++;
    return TRUE;
}
/* Groesse nach der groessten Seite, Knoepfe darunter */
static void layout(struct sheet *s)
{
    static const char *const de[] = { "OK", "Abbrechen", "\334ber&nehmen", "Hilfe" };
    static const char *const en[] = { "OK", "Cancel", "&Apply", "Help" };
    static const WORD id[] = { IDOK, IDCANCEL, ID_APPLY, IDHELP };
    RECT r, w;
    int i, cx = 0, cy = 0, k = 0, th, bx, by, bw, bh, x;
    DWORD n;
    for (i = 0; i < s->n; i++) {
        const DLGTEMPLATE *t = tpl(&s->t[i].pg->p, &n);
        RECT u;
        SetRect(&u, 0, 0, t->cx, t->cy);
        MapDialogRect(s->h, &u);
        if (u.right > cx)
            cx = u.right;
        if (u.bottom > cy)
            cy = u.bottom;
    }
    SetRect(&r, 5, 5, 50, 14);
    MapDialogRect(s->h, &r);
    bx = r.left, by = r.top, bw = r.right, bh = r.bottom;
    if (cx < 4 * (bw + bx))
        cx = 4 * (bw + bx);
    cx += 6;
    cy += 6;
    th = tabs(s, bx, by, cx);
    SetRect(&s->box, bx, by + th, bx + cx, by + th + cy);
    SetRect(&w, 0, 0, cx + 2 * bx, s->box.bottom + 2 * by + bh);
    AdjustWindowRect(&w, GetWindowLongA(s->h, GWL_STYLE), FALSE);
    SetWindowPos(s->h, 0, 0, 0, w.right - w.left, w.bottom - w.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    for (i = 0; i < 4; i++)
        if (!(i == 2 && s->noapply) && !(i == 3 && !(s->fl & PSH_HASHELP)))
            k++;
    x = bx + cx - k * (bw + bx) + bx;
    for (i = 0; i < 4; i++) {
        HWND b;
        if ((i == 2 && s->noapply) || (i == 3 && !(s->fl & PSH_HASHELP)))
            continue;
        b = CreateWindowExA(0, "BUTTON", DE ? de[i] : en[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                            (i ? BS_PUSHBUTTON : BS_DEFPUSHBUTTON) | (i == 2 ? WS_DISABLED : 0),
                            x, s->box.bottom + by, bw, bh, s->h, (HMENU)(DWORD)id[i], cc_inst, 0);
        SendMessageA(b, WM_SETFONT, (WPARAM)s->font, 0);
        x += bw + bx;
    }
}
static void center(HWND h, HWND own)
{
    RECT r, o;
    int x, y;
    GetWindowRect(h, &r);
    if (own && IsWindowVisible(own) && !IsIconic(own))
        GetWindowRect(own, &o);
    else
        SetRect(&o, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    x = (o.left + o.right - (r.right - r.left)) / 2;
    y = (o.top + o.bottom - (r.bottom - r.top)) / 2;
    if (x + r.right - r.left > GetSystemMetrics(SM_CXSCREEN))
        x = GetSystemMetrics(SM_CXSCREEN) - (r.right - r.left);
    if (y + r.bottom - r.top > GetSystemMetrics(SM_CYSCREEN))
        y = GetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top);
    SetWindowPos(h, 0, x < 0 ? 0 : x, y < 0 ? 0 : y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}
static BOOL enter(struct sheet *s, HWND f, BOOL back)       /* Tab ueber den Rand */
{
    HWND p = s->cur >= 0 ? s->t[s->cur].h : 0, a, z;
    if (!p)
        return FALSE;
    a = GetNextDlgTabItem(p, 0, FALSE);
    z = a ? GetNextDlgTabItem(p, a, TRUE) : 0;
    if (IsChild(p, f)) {
        if (f != (back ? a : z))
            return FALSE;
        a = GetDlgItem(s->h, IDOK);
        if (back) {
            for (z = a; (z = GetWindow(z, GW_HWNDNEXT)) != 0;)
                if (GetParent(z) == s->h && GetDlgCtrlID(z) && IsWindowEnabled(z) && z != p &&
                    (GetDlgCtrlID(z) == IDCANCEL || GetDlgCtrlID(z) == ID_APPLY || GetDlgCtrlID(z) == IDHELP))
                    a = z;
        }
        SetFocus(a);
        return TRUE;
    }
    if (!a)
        return FALSE;
    if (back ? GetDlgCtrlID(f) == IDOK : (GetDlgCtrlID(f) == IDHELP ||
            (GetDlgCtrlID(f) == ID_APPLY && !GetDlgItem(s->h, IDHELP)) ||
            (GetDlgCtrlID(f) == IDCANCEL && !(GetDlgItem(s->h, ID_APPLY) &&
             IsWindowEnabled(GetDlgItem(s->h, ID_APPLY))) && !GetDlgItem(s->h, IDHELP)))) {
        SetFocus(back ? z : a);
        return TRUE;
    }
    return FALSE;
}
static BOOL dlgmsg(struct sheet *s, MSG *m)
{
    HWND p = s->cur >= 0 ? s->t[s->cur].h : 0;
    if (m->hwnd != s->h && !IsChild(s->h, m->hwnd))
        return FALSE;
    if (m->message == WM_KEYDOWN) {
        BOOL sh = GetKeyState(VK_SHIFT) < 0;
        if (m->wParam == VK_TAB && GetKeyState(VK_CONTROL) < 0) {
            turn(s, (s->cur + (sh ? s->n - 1 : 1)) % s->n);
            return TRUE;
        }
        if (m->wParam == VK_TAB && enter(s, m->hwnd, sh))
            return TRUE;
        if (p && IsChild(p, m->hwnd)) {
            LRESULT c = SendMessageA(m->hwnd, WM_GETDLGCODE, m->wParam, (LPARAM)m);
            if (m->wParam == VK_ESCAPE) {
                cancel(s);
                return TRUE;
            }
            if (m->wParam == VK_RETURN && !(c & (DLGC_WANTALLKEYS | DLGC_DEFPUSHBUTTON | DLGC_UNDEFPUSHBUTTON))) {
                SendMessageA(s->h, WM_COMMAND, IDOK, (LPARAM)GetDlgItem(s->h, IDOK));
                return TRUE;
            }
        }
    }
    return IsDialogMessageA(p && IsChild(p, m->hwnd) ? p : s->h, m);
}

static BOOL press(struct sheet *s, int id)
{
    switch (id) {
    case IDOK:
        if (apply(s, TRUE))
            finish(s, s->rc > 1 ? s->rc : 1);
        return TRUE;
    case IDCANCEL: cancel(s); return TRUE;
    case ID_APPLY: apply(s, FALSE); return TRUE;
    case IDHELP:   note(s, s->cur, PSN_HELP, 0); return TRUE;
    }
    return FALSE;
}

static BOOL CALLBACK sheet_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    struct sheet *s = of(h);
    LRESULT r = 0;
    int i;
    if (m == WM_INITDIALOG) {
        SetWindowLongA(h, DWL_USER, l);
        return FALSE;
    }
    if (!s)
        return FALSE;
    switch (m) {
    case WM_PAINT:
        paint(s);
        return TRUE;
    case WM_LBUTTONDOWN: {
        POINT pt;
        pt.x = (short)LOWORD(l);
        pt.y = (short)HIWORD(l);
        for (i = 0; i < s->n; i++)
            if (PtInRect(&s->t[i].r, pt))
                turn(s, i);
        return TRUE;
    }
    case WM_CLOSE:
        cancel(s);
        return TRUE;
    case WM_COMMAND:
        return press(s, LOWORD(w));
    case WM_DESTROY:
        for (i = 0; i < s->n; i++) {
            if (s->t[i].h)
                DestroyWindow(s->t[i].h);
            s->t[i].h = 0;
            DestroyPropertySheetPage((HPROPSHEETPAGE)s->t[i].pg);
            cc_free(s->t[i].cap);
        }
        s->n = 0;
        if (s->modeless) {
            SetWindowLongA(h, DWL_USER, 0);
            cc_free(s);
        }
        return FALSE;
    case PSM_SETCURSEL:
        for (i = 0; l && i < s->n && (LPARAM)s->t[i].pg != l; i++)
            ;
        r = turn(s, l ? i : (int)w);
        break;
    case PSM_SETCURSELID:
        for (i = 0; i < s->n && LOWORD((DWORD)s->t[i].pg->p.pszTemplate) != LOWORD(l); i++)
            ;
        r = turn(s, i);
        break;
    case PSM_ADDPAGE:
        r = addpage(s, (struct pg *)l);
        tabs(s, s->t[0].r.left, s->t[0].r.top, s->box.right - s->box.left);
        InvalidateRect(h, 0, TRUE);
        break;
    case PSM_CHANGED:   dirty(s, (HWND)w, 1); break;
    case PSM_UNCHANGED: dirty(s, (HWND)w, 0); break;
    case PSM_APPLY:     r = apply(s, FALSE); break;
    case PSM_RESTARTWINDOWS: if (s->rc < 2) s->rc = ID_PSRESTARTWINDOWS; break;
    case PSM_REBOOTSYSTEM:   s->rc = ID_PSREBOOTSYSTEM; break;
    case PSM_CANCELTOCLOSE:
        SetDlgItemTextA(h, IDOK, DE ? "Schlie\337en" : "Close");
        EnableWindow(GetDlgItem(h, IDCANCEL), FALSE);
        break;
    case PSM_QUERYSIBLINGS:
        for (i = 0; i < s->n && !r; i++)
            if (s->t[i].h)
                r = SendMessageA(s->t[i].h, m, w, l);
        break;
    case PSM_SETTITLEA: SetWindowTextA(h, (LPCSTR)l); break;
    case PSM_PRESSBUTTON:
        /* BACK, NEXT, FINISH gibt es ohne Assistent nicht; Mosaic (MFC) schickt
           fuer Abbrechen 2 und meint IDCANCEL. Nicht ueber WM_COMMAND: MFC
           faengt das ab und schickt wieder PSM_PRESSBUTTON */
        i = w == PSBTN_OK || w == IDOK ? IDOK : w == PSBTN_CANCEL || w == IDCANCEL ? IDCANCEL : w == PSBTN_APPLYNOW ? ID_APPLY :
            w == PSBTN_HELP ? IDHELP : 0;
        press(s, i);
        break;
    case PSM_GETTABCONTROL: break;
    case PSM_ISDIALOGMESSAGE: r = dlgmsg(s, (MSG *)l); break;
    case PSM_GETCURRENTPAGEHWND: r = s->done ? 0 : (LRESULT)(s->cur >= 0 ? s->t[s->cur].h : 0); break;
    default:
        return FALSE;
    }
    SetWindowLongA(h, DWL_MSGRESULT, r);
    return TRUE;
}

CC INT_PTR WINAPI PropertySheetA(LPCPROPSHEETHEADERA h)
{
    struct sheet *s;
    char b[128];
    const char *p;
    UINT i;
    int rc, start = 0;
    MSG m;
    if (!h || h->dwSize < 40 || (h->dwFlags & PSH_WIZARD) || !h->nPages || !(s = cc_alloc(sizeof(*s))))
        return -1;
    s->fl = h->dwFlags;
    s->own = h->hwndParent;
    s->modeless = (h->dwFlags & PSH_MODELESS) != 0;
    s->noapply = (h->dwFlags & PSH_NOAPPLYNOW) != 0;
    s->cur = -1;
    if (h->dwFlags & PSH_PROPSHEETPAGE) {
        p = (const char *)h->ppsp;
        for (i = 0; i < h->nPages; i++, p += ((LPCPROPSHEETPAGEA)p)->dwSize)
            addpage(s, (struct pg *)CreatePropertySheetPageA((LPCPROPSHEETPAGEA)p));
    } else
        for (i = 0; i < h->nPages; i++)
            addpage(s, (struct pg *)h->phpage[i]);
    if (s->n && h->dwSize >= sizeof(*h) - 12 && (h->dwFlags & PSH_USECALLBACK))
        s->cb = h->pfnCallback;
    s->h = s->n ? CreateDialogParamA(cc_inst, MAKEINTRESOURCEA(1006), s->own, (DLGPROC)sheet_proc, (LPARAM)s) : 0;
    if (!s->h) {
        cc_free(s);
        return -1;
    }
    if (!(s->font = (HFONT)SendMessageA(s->h, WM_GETFONT, 0, 0)))
        s->font = cc_font();
    b[0] = 0;
    if (h->pszCaption && !CC_CONST(h->pszCaption))
        lstrcpynA(b, h->pszCaption, 90);
    else if (h->pszCaption)
        LoadStringA(h->hInstance, LOWORD((DWORD)h->pszCaption), b, 90);
    if (h->dwFlags & PSH_PROPTITLE) {
        char c[128];
        lstrcpyA(c, DE ? "Eigenschaften von " : "Properties for ");
        lstrcatA(c, b);
        lstrcpyA(b, c);
    }
    SetWindowTextA(s->h, b);
    layout(s);
    center(s->h, s->own);
    if (h->dwFlags & PSH_USEPSTARTPAGE) {
        for (i = 0; i < (UINT)s->n; i++)
            if (h->pStartPage && !lstrcmpiA(h->pStartPage, s->t[i].cap))
                start = i;
    } else if (h->nStartPage < (UINT)s->n)
        start = h->nStartPage;
    if (s->cb)
        s->cb(s->h, PSCB_INITIALIZED, 0);
    if (!turn(s, start) && !turn(s, 0)) {
        s->modeless = 0;
        DestroyWindow(s->h);
        cc_free(s);
        return -1;
    }
    if (s->modeless) {
        ShowWindow(s->h, SW_SHOW);
        return (INT_PTR)s->h;
    }
    if (s->own)
        EnableWindow(s->own, FALSE);
    ShowWindow(s->h, SW_SHOW);
    if (!IsChild(s->t[s->cur].h, GetFocus())) {
        HWND f = GetNextDlgTabItem(s->t[s->cur].h, 0, FALSE);
        SetFocus(f ? f : GetDlgItem(s->h, IDOK));
    }
    while (!s->done && IsWindow(s->h)) {
        if (!GetMessageA(&m, 0, 0, 0)) {
            PostQuitMessage((int)m.wParam);
            break;
        }
        if (!dlgmsg(s, &m)) {
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
    }
    rc = s->rc;
    if (s->own)
        EnableWindow(s->own, TRUE);
    if (IsWindow(s->h))
        DestroyWindow(s->h);
    if (s->own)
        SetActiveWindow(s->own);
    cc_free(s);
    return rc;
}
