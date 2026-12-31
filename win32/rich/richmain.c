/* SPDX-License-Identifier: GPL-2.0-or-later */
/* RICHED32.DLL - Fensterklasse "RICHEDIT": Nachrichten, Tasten, Maus,
   Schieber, Meldungen, kleinstes IRichEditOle (win32/rich/rich.h) */
#include "rich.h"

#define SMAX   30000                    /* Schieber der Win16-Schicht: 16 Bit */
#define T_DRAG 1
#define LO(e)  ((e)->a < (e)->b ? (e)->a : (e)->b)
#define HI(e)  ((e)->a < (e)->b ? (e)->b : (e)->a)

static HINSTANCE inst;

/* ---- Meldungen an das Elternfenster ----------------------------------------------------------- */
/* Das Fenster kann umziehen (SetParent): MFC haengt die Ansicht beim
   Bearbeiten im Dokument in einen anderen Rahmen */
static HWND par(struct ed *e)
{
    HWND p = GetParent(e->h);
    return p ? p : e->par;
}
static void cmd(struct ed *e, int code)
{
    SendMessageA(par(e), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(e->h), code), (LPARAM)e->h);
}
static LRESULT note(struct ed *e, NMHDR *n, int code)
{
    n->hwndFrom = e->h;
    n->idFrom = GetDlgCtrlID(e->h);
    n->code = code;
    return SendMessageA(par(e), WM_NOTIFY, n->idFrom, (LPARAM)n);
}
static int seltype(struct ed *e)
{
    int n = HI(e) - LO(e);
    return !n ? SEL_EMPTY : n > 1 ? SEL_TEXT | SEL_MULTICHAR : SEL_TEXT;
}
static void ask_size(struct ed *e)
{
    REQRESIZE r;
    r.rc = e->rc;
    r.rc.bottom = r.rc.top + height(e);
    note(e, &r.nmhdr, EN_REQUESTRESIZE);
}
/* Darf [a, b) geaendert werden? Geschuetzter Text fragt das Programm */
static int may(struct ed *e, int a, int b, UINT m, WPARAM w, LPARAM l)
{
    ENPROTECTED p;
    int i = ridx(&e->c, a > 0 && a == b ? a - 1 : a), hit = 0;
    for (; i < e->c.n && (e->c.r[i].cp < b || !hit && e->c.r[i].cp <= a); i++)
        if (e->cf[e->c.r[i].v].eff & CFE_PROTECTED) {
            hit = 1;
            break;
        }
    if (!hit || a == b && (!a || a < e->len && !(e->cf[rget(&e->c, a)].eff & CFE_PROTECTED)))
        return 1;
    if (!(e->mask & ENM_PROTECTED))
        return 0;
    p.msg = m;
    p.wParam = w;
    p.lParam = l;
    p.chrg.cpMin = a;
    p.chrg.cpMax = b;
    return !note(e, &p.nmhdr, EN_PROTECTED);
}

/* ---- Schieber, Marke -------------------------------------------------------------------------- */
static int page(struct ed *e) { return e->rc.bottom > e->rc.top ? e->rc.bottom - e->rc.top : 1; }
static int scale(int total) { return total / SMAX + 1; }
static void bars(struct ed *e)
{
    static int in;
    SCROLLINFO s;
    int t = height(e), w = e->wide + 8, p = e->rc.right - e->rc.left, k;
    if (in)
        return;
    in = 1;
    s.cbSize = sizeof(s);
    s.fMask = SIF_ALL | (e->st & ES_DISABLENOSCROLL ? SIF_DISABLENOSCROLL : 0);
    s.nMin = 0;
    if (e->st & WS_VSCROLL) {
        k = scale(t);
        s.nMax = t > page(e) ? (t - 1) / k : 0;
        s.nPage = page(e) / k + (t <= page(e));
        s.nPos = e->yoff / k;
        SetScrollInfo(e->h, SB_VERT, &s, TRUE);
    }
    if (e->st & WS_HSCROLL) {
        k = scale(w);
        s.nMax = w > p ? (w - 1) / k : 0;
        s.nPage = p / k + (w <= p);
        s.nPos = e->xoff / k;
        SetScrollInfo(e->h, SB_HORZ, &s, TRUE);
    }
    in = 0;
}
static void caret(struct ed *e)
{
    int i, x, y;
    if (!e->focus)
        return;
    i = line_of(e, e->b, e->eol);
    x = e->rc.left + x_of(e, i, e->b) - e->xoff;
    y = e->rc.top + e->l[i].y - e->yoff;
    if (x < 0 || y < e->rc.top - e->l[i].h || y > e->rc.bottom)
        x = y = -1000;
    if (e->crt != e->l[i].h) {                     /* Hoehe der Zeile        */
        DestroyCaret();
        CreateCaret(e->h, 0, 1, e->l[i].h);
        e->crt = e->l[i].h;
        SetCaretPos(x, y);
        if (!e->hide)
            ShowCaret(e->h);
    } else
        SetCaretPos(x, y);
}
static void scrollto(struct ed *e, int x, int y)
{
    int my = height(e) - page(e), mx = e->wide + 8 - (e->rc.right - e->rc.left), dx, dy;
    RECT c;
    if (y > my)
        y = my;
    if (y < 0)
        y = 0;
    if (x > mx)
        x = mx;
    if (x < 0)
        x = 0;
    dx = e->xoff - x;
    dy = e->yoff - y;
    if (!dx && !dy)
        return;
    e->xoff = x;
    e->yoff = y;
    GetClientRect(e->h, &c);
    c.top = e->rc.top;
    if (dx || dy > page(e) || -dy > page(e))
        InvalidateRect(e->h, &c, FALSE);
    else
        ScrollWindow(e->h, 0, dy, &c, &c);
    bars(e);
    caret(e);
    if (dy && (e->mask & ENM_SCROLL))
        cmd(e, EN_VSCROLL);
    if (dx && (e->mask & ENM_SCROLL))
        cmd(e, EN_HSCROLL);
    UpdateWindow(e->h);
}
static void show(struct ed *e)                      /* Marke ins Bild         */
{
    int i = line_of(e, e->b, e->eol), x = x_of(e, i, e->b), y = e->yoff, xo = e->xoff;
    int w = e->rc.right - e->rc.left, t = e->l[i].y, b = t + e->l[i].h;
    if (b > y + page(e))
        y = b - page(e);
    if (t < y)
        y = t;
    if (!e->nowrap)
        xo = 0;
    else if (x < xo)
        xo = x > w / 4 ? x - w / 4 : 0;
    else if (x + 2 > xo + w)
        xo = x - w + w / 4;
    if (xo + w > e->wide + 8 && x + 2 <= xo + w)
        e->wide = xo + w - 8;                       /* Platz fuer die Marke   */
    scrollto(e, xo, y);
}
static void dirty(struct ed *e, int a, int b)       /* Zeilen von a bis b     */
{
    RECT r;
    int i, k;
    if (a == b)
        return;
    i = line_of(e, a < b ? a : b, 0);
    k = line_of(e, a < b ? b : a, 0);
    GetClientRect(e->h, &r);
    r.top = e->rc.top + e->l[i].y - e->yoff;
    r.bottom = e->rc.top + e->l[k].y + e->l[k].h - e->yoff;
    InvalidateRect(e->h, &r, FALSE);
}
void setsel(struct ed *e, int a, int b, int eol)
{
    int oa = e->a, ob = e->b;
    a = snap(e, a);
    b = snap(e, b);
    e->a = a;
    e->b = b;
    e->eol = eol;
    e->ins = -1;
    if (oa > e->len)
        oa = e->len;
    if (ob > e->len)
        ob = e->len;
    if (oa != ob || a != b) {
        if (oa == a)
            dirty(e, ob, b);
        else {
            dirty(e, oa, ob);
            dirty(e, a, b);
        }
    }
    caret(e);
    if ((e->mask & ENM_SELCHANGE) && (e->seln[0] != LO(e) || e->seln[1] != HI(e))) {
        SELCHANGE s;
        e->seln[0] = s.chrg.cpMin = LO(e);
        e->seln[1] = s.chrg.cpMax = HI(e);
        s.seltyp = (WORD)seltype(e);
        note(e, &s.nmhdr, EN_SELCHANGE);
    }
    e->seln[0] = LO(e);
    e->seln[1] = HI(e);
}
void changed(struct ed *e)
{
    e->modify = -1;
    e->goalx = -1;
    if (e->yoff > height(e) - page(e))
        scrollto(e, e->xoff, e->yoff);
    bars(e);
    caret(e);
    if (e->mask & ENM_REQUESTRESIZE)
        ask_size(e);
    if (e->mask & ENM_UPDATE)
        cmd(e, EN_UPDATE);
    if (e->mask & ENM_CHANGE)
        cmd(e, EN_CHANGE);
}

/* ---- Tippen und Loeschen ---------------------------------------------------------------------- */
static void type(struct ed *e, const char *s, int n, int un)
{
    struct frag f;
    int a = LO(e), b = HI(e);
    frag_plain(e, &f, s, n, insfmt(e, a), rget(&e->p, a));
    if (un == 2 && e->len - (b - a) + f.n > e->limit) {
        frag_free(&f);
        MessageBeep(0);
        cmd(e, EN_MAXTEXT);
        return;
    }
    replace(e, a, b, &f, un);
    setsel(e, a + f.n, a + f.n, 0);
    frag_free(&f);
    changed(e);
}
static void cut(struct ed *e, int a, int b)         /* loeschen               */
{
    struct frag f;
    int keep;
    if (a == b)
        return;
    keep = rget(&e->c, a);
    frag_plain(e, &f, "", 0, 0, 0);
    replace(e, a, b, &f, 1);
    frag_free(&f);
    setsel(e, a, a, 0);
    e->ins = keep;
    changed(e);
}
static int prev(struct ed *e, int c) { return c > 0 ? snap(e, c - 1) : 0; }
static int next(struct ed *e, int c) { return c >= e->len ? e->len : isbr(e, c) ? c + isbr(e, c) : c + 1; }
static int cls(struct ed *e, int c)                 /* 0 Zeichen, 1 Trenner, 2 Leerraum, 3 Absatz */
{
    u8 x = c < e->len ? (u8)e->t[c] : '\r';
    return x == '\r' || x == '\n' ? 3 : x == ' ' || x == '\t' || x == '\v' || x == 0xA0 ? 2 :
           IsCharAlphaNumericA((char)x) || x == '_' || x == '\'' ? 0 : 1;
}
static int wleft(struct ed *e, int c)               /* Anfang des Worts davor */
{
    int k;
    if (begins(e, c))
        return prev(e, c);
    while (c && cls(e, c - 1) == 2)
        c--;
    for (k = c ? cls(e, c - 1) : 0; c && k != 3 && cls(e, c - 1) == k; c--)
        ;
    return c;
}
static int wright(struct ed *e, int c)              /* Anfang des naechsten   */
{
    int k;
    if (c >= e->len || isbr(e, c))
        return next(e, c);
    for (k = cls(e, c); c < e->len && k != 2 && cls(e, c) == k; c++)
        ;
    while (c < e->len && cls(e, c) == 2)
        c++;
    return c;
}
static LRESULT wbreak(struct ed *e, int how, int c)
{
    int k;
    c = snap(e, c);
    switch (how) {
    case WB_CLASSIFY:    k = cls(e, c); return k == 3 ? WBF_ISWHITE | WBF_BREAKLINE | 2 : k == 2 ? WBF_ISWHITE | WBF_BREAKLINE | 2 : k;
    case WB_ISDELIMITER: return cls(e, c) != 0;
    case WB_LEFT: case WB_MOVEWORDLEFT: case WB_LEFTBREAK:    return wleft(e, c);
    case WB_RIGHT: case WB_MOVEWORDRIGHT: case WB_RIGHTBREAK: return wright(e, c);
    }
    return 0;
}

static void move(struct ed *e, int c, int eol, int ext)
{
    setsel(e, ext ? e->a : c, c, eol);
    show(e);
}
static int key(struct ed *e, int k)
{
    int ctl = GetKeyState(VK_CONTROL) < 0, ext = GetKeyState(VK_SHIFT) < 0;
    int i = line_of(e, e->b, e->eol), c = e->b, g, y;
    if (k != VK_UP && k != VK_DOWN && k != VK_PRIOR && k != VK_NEXT)
        e->goalx = -1;
    switch (k) {
    case VK_LEFT:
        c = e->a != e->b && !ext ? LO(e) : ctl ? wleft(e, c) : prev(e, c);
        move(e, c, 0, ext);
        return 1;
    case VK_RIGHT:
        c = e->a != e->b && !ext ? HI(e) : ctl ? wright(e, c) : next(e, c);
        move(e, c, 0, ext);
        return 1;
    case VK_HOME:
        move(e, ctl ? 0 : e->l[i].cp, 0, ext);
        return 1;
    case VK_END:
        c = ctl ? e->len : cp_in(e, i, 0x7FFFFFF);
        move(e, c, !ctl && c == e->l[i].next, ext);
        return 1;
    case VK_UP: case VK_DOWN: case VK_PRIOR: case VK_NEXT:
        if (e->goalx < 0)
            e->goalx = x_of(e, i, c);
        g = e->goalx;
        if (k == VK_UP || k == VK_DOWN) {
            i += k == VK_UP ? -1 : 1;
            if (i < 0 || i >= e->nl)
                return 1;
        } else {
            y = e->l[i].y + (k == VK_PRIOR ? -page(e) : page(e));
            scrollto(e, e->xoff, e->yoff + (k == VK_PRIOR ? -page(e) : page(e)));
            while (k == VK_PRIOR ? i > 0 && e->l[i].y > y : i < e->nl - 1 && e->l[i].y < y)
                i += k == VK_PRIOR ? -1 : 1;
        }
        c = cp_in(e, i, g);
        move(e, c, c == e->l[i].next && c <= e->len && i + 1 < e->nl, ext);
        e->goalx = g;
        return 1;
    case VK_INSERT:
        if (ctl)
            copy(e);
        else if (ext)
            SendMessageA(e->h, WM_PASTE, 0, 0);
        return 1;
    case VK_DELETE:
        if (e->ro)
            break;
        if (ext && e->a != e->b) {
            SendMessageA(e->h, WM_CUT, 0, 0);
            return 1;
        }
        if (e->a == e->b)
            c = ctl ? wright(e, c) : next(e, c);
        else
            c = HI(e);
        if (may(e, LO(e), c, WM_KEYDOWN, k, 0))
            cut(e, LO(e), c);
        show(e);
        return 1;
    }
    return 0;
}
static void character(struct ed *e, int c)
{
    char x = (char)c;
    int a = LO(e), b = HI(e);
    switch (c) {
    case 3:  copy(e); return;
    case 22: SendMessageA(e->h, WM_PASTE, 0, 0); return;
    case 24: SendMessageA(e->h, WM_CUT, 0, 0); return;
    case 26: SendMessageA(e->h, WM_UNDO, 0, 0); return;
    }
    if (e->ro) {
        MessageBeep(0);
        return;
    }
    if (c == 8 || c == 127) {
        if (a == b)
            a = c == 127 ? wleft(e, b) : prev(e, b);
        if (may(e, a, b, WM_CHAR, c, 0))
            cut(e, a, b);
        show(e);
        return;
    }
    if (c < 32 && c != '\t' && c != '\r' || c == '\r' && !(e->st & ES_MULTILINE) || !may(e, a, b, WM_CHAR, c, 0))
        return;
    if (c == '\r' && GetKeyState(VK_SHIFT) < 0)
        x = '\v';
    e->goalx = -1;
    if (x == '\r')
        type(e, "\r\n", 2, 2);
    else
        type(e, &x, 1, 2);
    show(e);
}

/* ---- Formate abfragen -------------------------------------------------------------------------- */
static DWORD getchars(struct ed *e, int def, CHARFORMATA *c)
{
    int a = LO(e), b = HI(e), i;
    const struct cf *f = &e->cf[def ? e->defc : a == b ? insfmt(e, a) : rget(&e->c, a)], *g;
    DWORD m = CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT | CFM_PROTECTED | CFM_SIZE | CFM_OFFSET |
              CFM_COLOR | CFM_FACE | CFM_CHARSET;
    c->dwEffects = f->eff;
    c->yHeight = f->h;
    c->yOffset = f->off;
    c->crTextColor = f->col;
    c->bCharSet = f->cs;
    c->bPitchAndFamily = f->pitch;
    ZeroMemory(c->szFaceName, sizeof(c->szFaceName));
    lstrcpynA(c->szFaceName, f->face, sizeof(c->szFaceName));
    if (!def && a != b)
        for (i = ridx(&e->c, a); i < e->c.n && e->c.r[i].cp < b; i++) {
            g = &e->cf[e->c.r[i].v];
            m &= ~((f->eff ^ g->eff) & (CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT | CFM_PROTECTED));
            if (g->h != f->h) m &= ~CFM_SIZE;
            if (g->off != f->off) m &= ~CFM_OFFSET;
            if (g->col != f->col || (g->eff ^ f->eff) & CFE_AUTOCOLOR) m &= ~CFM_COLOR;
            if (lstrcmpA(g->face, f->face)) m &= ~CFM_FACE;
            if (g->cs != f->cs) m &= ~CFM_CHARSET;
        }
    return c->dwMask = m;
}
static DWORD getparas(struct ed *e, PARAFORMAT *p)
{
    int a = pstart(e, LO(e)), b = HI(e), i;
    const struct pf *f = &e->pf[rget(&e->p, a)], *g;
    DWORD m = PFM_NUMBERING | PFM_ALIGNMENT | PFM_STARTINDENT | PFM_RIGHTINDENT | PFM_OFFSET | PFM_TABSTOPS;
    p->wNumbering = f->num;
    p->dxStartIndent = f->start;
    p->dxRightIndent = f->right;
    p->dxOffset = f->offs;
    p->wAlignment = f->align;
    p->cTabCount = (SHORT)f->ntab;
    rcpy(p->rgxTabs, f->tab, sizeof(p->rgxTabs));
    for (i = ridx(&e->p, a); i < e->p.n && e->p.r[i].cp < b; i++) {
        g = &e->pf[e->p.r[i].v];
        if (g->num != f->num) m &= ~PFM_NUMBERING;
        if (g->align != f->align) m &= ~PFM_ALIGNMENT;
        if (g->start != f->start) m &= ~PFM_STARTINDENT;
        if (g->right != f->right) m &= ~PFM_RIGHTINDENT;
        if (g->offs != f->offs) m &= ~PFM_OFFSET;
        if (g->ntab != f->ntab || !req(g->tab, f->tab, sizeof(f->tab))) m &= ~PFM_TABSTOPS;
    }
    return p->dwMask = m;
}
static LRESULT format(struct ed *e, UINT how, const CHARFORMATA *c)
{
    int a = LO(e), b = HI(e);
    struct cf f;
    if (!c)
        return 0;
    if (!how) {                                     /* Vorgabe                */
        f = e->cf[e->defc];
        cfmix(&f, c);
        e->defc = cfadd(e, &f);
        if (!e->len)
            setchars(e, 0, 1, c, 0);
        return 1;
    }
    if ((how & SCF_WORD) && a == b && !cls(e, a)) {
        while (a && !cls(e, a - 1))
            a--;
        while (b < e->len && !cls(e, b))
            b++;
    }
    if (a == b) {
        f = e->cf[insfmt(e, a)];
        cfmix(&f, c);
        e->ins = cfadd(e, &f);
        if (!e->len)
            setchars(e, 0, 1, c, 0);
        caret(e);
        return 1;
    }
    if (!may(e, a, b, EM_SETCHARFORMAT, how, (LPARAM)c))
        return 0;
    setchars(e, a, b == e->len ? b + 1 : b, c, 1);
    changed(e);
    return 1;
}
static void fontfmt(HFONT h, CHARFORMATA *c)
{
    LOGFONTA l;
    TEXTMETRICA t;
    HDC dc = GetDC(0);
    HGDIOBJ o;
    ZeroMemory(&l, sizeof(l));
    if (!h)
        h = GetStockObject(SYSTEM_FONT);
    GetObjectA(h, sizeof(l), &l);
    o = SelectObject(dc, h);
    GetTextMetricsA(dc, &t);
    ZeroMemory(c, sizeof(*c));
    c->cbSize = sizeof(*c);
    c->dwMask = CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT | CFM_SIZE | CFM_FACE | CFM_CHARSET | CFM_COLOR;
    c->dwEffects = CFE_AUTOCOLOR | (l.lfWeight >= 600 ? CFE_BOLD : 0) | (l.lfItalic ? CFE_ITALIC : 0) |
                   (l.lfUnderline ? CFE_UNDERLINE : 0) | (l.lfStrikeOut ? CFE_STRIKEOUT : 0);
    c->yHeight = MulDiv(l.lfHeight < 0 ? -l.lfHeight : t.tmHeight - t.tmInternalLeading, 1440, GetDeviceCaps(dc, LOGPIXELSY));
    c->bCharSet = l.lfCharSet;
    c->bPitchAndFamily = l.lfPitchAndFamily;
    if (*l.lfFaceName)
        lstrcpynA(c->szFaceName, l.lfFaceName, sizeof(c->szFaceName));
    else
        GetTextFaceA(dc, sizeof(c->szFaceName), c->szFaceName);
    SelectObject(dc, o);
    ReleaseDC(0, dc);
}

/* ---- Suchen ------------------------------------------------------------------------------------ */
static char low(char c) { return (char)(DWORD)CharLowerA((LPSTR)(DWORD)(u8)c); }
static LONG find(struct ed *e, UINT how, const FINDTEXTA *f, CHARRANGE *hit)
{
    int n = lstrlenA(f->lpstrText), i = f->chrg.cpMin, end = f->chrg.cpMax, k;
    char c, x;
    if (end < 0 || end > e->len)
        end = e->len;
    if (n && i >= 0)
        for (; i + n <= end; i++) {
            for (k = 0; k < n; k++) {
                c = e->t[i + k];
                x = f->lpstrText[k];
                if (c != x && (how & FR_MATCHCASE || low(c) != low(x)))
                    break;
            }
            if (k == n && (!(how & FR_WHOLEWORD) || (!i || cls(e, i - 1)) && cls(e, i + n))) {
                if (hit)
                    hit->cpMin = i, hit->cpMax = i + n;
                return i;
            }
        }
    if (hit)
        hit->cpMin = hit->cpMax = -1;
    return -1;
}
static void plaincopy(char *d, const char *s, int n)    /* weicher Umbruch = Leerzeichen */
{
    d[n] = 0;
    while (n--)
        d[n] = s[n] == '\v' ? ' ' : s[n];
}
static LONG range(struct ed *e, int a, int b, char *d)
{
    if (b < 0 || b > e->len)
        b = e->len;
    if (a < 0 || a >= b) {
        *d = 0;
        return 0;
    }
    plaincopy(d, e->t + a, b - a);
    return b - a;
}

/* ---- IRichEditOle: es gibt keine Objekte, also antworten nur die Zaehler ---------------------- */
static struct ed *oled(void *p) { return (struct ed *)((char *)p - offsetof(struct ed, ole)); }
static HRESULT WINAPI o_qi(void *p, const GUID *g, void **o)
{
    static const GUID unk = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
    static const GUID reo = { 0x00020D00, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
    *o = 0;
    if (!req(g, &unk, sizeof(unk)) && !req(g, &reo, sizeof(reo)))
        return E_NOINTERFACE;
    *o = p;
    oled(p)->ole.ref++;
    return S_OK;
}
static ULONG WINAPI o_add(void *p) { return ++oled(p)->ole.ref; }
static ULONG WINAPI o_rel(void *p) { return --oled(p)->ole.ref; }   /* gehoert dem Fenster */
static LONG WINAPI o_null(void *p) { (void)p; return 0; }
static HRESULT WINAPI o_1(void *p, DWORD a) { (void)p; (void)a; return E_NOTIMPL; }
static HRESULT WINAPI o_2(void *p, DWORD a, DWORD b) { (void)p; (void)a; (void)b; return E_NOTIMPL; }
static HRESULT WINAPI o_2ok(void *p, DWORD a, DWORD b) { (void)p; (void)a; (void)b; return S_OK; }
static HRESULT WINAPI o_3(void *p, DWORD a, DWORD b, DWORD c) { (void)p; (void)a; (void)b; (void)c; return E_NOTIMPL; }
static const void *const olevt[] = {
    (void *)o_qi, (void *)o_add, (void *)o_rel,
    (void *)o_1, (void *)o_null, (void *)o_null,    /* GetClientSite, GetObjectCount, GetLinkCount */
    (void *)o_3, (void *)o_1, (void *)o_3,          /* GetObject, InsertObject, ConvertObject      */
    (void *)o_2, (void *)o_2ok, (void *)o_2,        /* ActivateAs, SetHostNames, SetLinkAvailable  */
    (void *)o_2, (void *)o_1, (void *)o_2,          /* SetDvaspect, HandsOffStorage, SaveCompleted */
    (void *)o_null, (void *)o_1,                    /* InPlaceDeactivate, ContextSensitiveHelp     */
    (void *)o_3, (void *)o_3                        /* GetClipboardData, ImportDataObject          */
};
#define CBF(e, i, t) ((t)(*(void ***)(e)->cb)[i])
static void context(struct ed *e)                   /* rechte Maustaste       */
{
    HMENU m = 0;
    CHARRANGE c;
    POINT p;
    c.cpMin = LO(e);
    c.cpMax = HI(e);
    if (!e->cb || CBF(e, 12, HRESULT (WINAPI *)(void *, WORD, void *, CHARRANGE *, HMENU *))
                      (e->cb, (WORD)seltype(e), 0, &c, &m) || !m)
        return;
    GetCursorPos(&p);
    TrackPopupMenu(m, TPM_LEFTALIGN | TPM_RIGHTBUTTON, p.x, p.y, 0, e->par, 0);
    DestroyMenu(m);
}
static void setcb(struct ed *e, void *cb)
{
    void *o = e->cb;
    if (cb) {
        e->cb = cb;
        CBF(e, 1, ULONG (WINAPI *)(void *))(cb);
    }
    if (o) {
        e->cb = o;
        CBF(e, 2, ULONG (WINAPI *)(void *))(o);
    }
    e->cb = cb;
}

/* ---- Fenster ------------------------------------------------------------------------------------ */
static void area(struct ed *e, int wrap)            /* Textflaeche nach WM_SIZE */
{
    RECT c;
    int w = e->rc.right - e->rc.left;
    GetClientRect(e->h, &c);
    SetRect(&e->rc, 2, 1, c.right - 2 > 4 ? c.right - 2 : 4, c.bottom > 1 ? c.bottom : 1);
    if (!e->nl || !e->nowrap && w != e->rc.right - e->rc.left || wrap)
        layall(e);
    if (e->yoff > height(e) - page(e))
        scrollto(e, e->xoff, e->yoff);
    bars(e);
    caret(e);
}
static struct ed *create(HWND h, const CREATESTRUCTA *cs)
{
    struct ed *e = ra(sizeof(*e));
    CHARFORMATA c;
    struct cf f;
    struct pf p;
    e->h = h;
    e->par = cs->hwndParent;
    e->st = GetWindowLongA(h, GWL_STYLE);
    e->t = ra(e->max = 256);
    e->limit = 32767;
    e->sysbk = 1;
    e->ins = e->goalx = -1;
    e->ro = (e->st & ES_READONLY) != 0;
    e->nowrap = !(e->st & ES_MULTILINE) || (e->st & (ES_AUTOHSCROLL | WS_HSCROLL)) != 0;
    e->opt = e->st & (ECO_AUTOVSCROLL | ECO_AUTOHSCROLL | ECO_NOHIDESEL | ECO_READONLY | ECO_WANTRETURN |
                      ECO_SAVESEL | ECO_SELECTIONBAR | ECO_VERTICAL);
    e->ole.vt = olevt;
    e->d.dc = CreateCompatibleDC(0);
    e->d.dx = GetDeviceCaps(e->d.dc, LOGPIXELSX);
    e->d.dy = GetDeviceCaps(e->d.dc, LOGPIXELSY);
    ZeroMemory(&f, sizeof(f));
    ZeroMemory(&p, sizeof(p));
    fontfmt(0, &c);
    cfmix(&f, &c);
    p.align = PFA_LEFT;
    e->defc = cfadd(e, &f);
    pfadd(e, &p);
    e->c.r = ra((e->c.max = 16) * sizeof(struct run));
    e->p.r = ra((e->p.max = 16) * sizeof(struct run));
    e->c.n = e->p.n = 1;                            /* alles Format 0, ab 0   */
    SetWindowLongA(h, 0, (LONG)e);
    area(e, 1);
    return e;
}
static void destroy(struct ed *e)
{
    setcb(e, 0);
    SetWindowLongA(e->h, 0, 0);
    undo_drop(e);
    dev_free(&e->d);
    dev_free(&e->pr);
    DeleteDC(e->d.dc);
    rfree(e->t);
    rfree(e->c.r);
    rfree(e->p.r);
    rfree(e->cf);
    rfree(e->pf);
    rfree(e->l);
    rfree(e);
}
static void settext(struct ed *e, const char *s)
{
    struct frag f;
    int n = s ? lstrlenA(s) : 0;
    if (n >= 5 && req(s, "{\\rtf", 5))
        load_mem(e, SF_RTF, s, n);
    else {
        frag_plain(e, &f, s, n, e->defc, 0);
        setsel(e, 0, 0, 0);
        replace(e, 0, e->len, &f, 0);
        frag_free(&f);
        rset(&e->c, 0, e->len + 1, e->len + 1, e->defc);
        rset(&e->p, 0, e->len + 1, e->len + 1, 0);
        layall(e);
        changed(e);
    }
    setsel(e, 0, 0, 0);
    scrollto(e, 0, 0);
    e->modify = 0;
}
static void scroll(struct ed *e, int bar, WPARAM w)
{
    int v = bar == SB_VERT, p = v ? page(e) : e->rc.right - e->rc.left, o = v ? e->yoff : e->xoff;
    int k = scale(v ? height(e) : e->wide + 8), i = cp_at(e, e->rc.left, e->rc.top, 0), l;
    i = line_of(e, i, 0);
    l = v ? e->l[i].h : 16;
    switch (LOWORD(w)) {
    case SB_LINEUP:   o -= l; break;
    case SB_LINEDOWN: o += l; break;
    case SB_PAGEUP:   o -= p > l ? p - l : p; break;
    case SB_PAGEDOWN: o += p > l ? p - l : p; break;
    case SB_THUMBPOSITION: case SB_THUMBTRACK: o = (short)HIWORD(w) * k; break;
    case SB_TOP:      o = 0; break;
    case SB_BOTTOM:   o = 0x3FFFFFFF; break;
    default: return;
    }
    if (v)
        scrollto(e, e->xoff, o);
    else
        scrollto(e, o, e->yoff);
}
static void drag(struct ed *e, int x, int y)
{
    int eol, c = cp_at(e, x, y, &eol);
    if (c == e->b && eol == e->eol)
        return;
    setsel(e, e->a, c, eol);
    show(e);
}
/* EN_MSGFILTER: 1 = das Programm hat die Nachricht erledigt */
static int filter(struct ed *e, UINT m, WPARAM *w, LPARAM *l)
{
    MSGFILTER f;
    if (!(m >= WM_KEYFIRST && m <= WM_KEYLAST && e->mask & ENM_KEYEVENTS ||
          m >= WM_MOUSEFIRST && m <= WM_MOUSELAST && e->mask & ENM_MOUSEEVENTS))
        return 0;
    f.msg = m;
    f.wParam = *w;
    f.lParam = *l;
    if (note(e, &f.nmhdr, EN_MSGFILTER))
        return 1;
    *w = f.wParam;
    *l = f.lParam;
    return 0;
}
static LRESULT em(struct ed *e, UINT m, WPARAM w, LPARAM l);

static LRESULT CALLBACK RichProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    struct ed *e = (struct ed *)GetWindowLongA(h, 0);
    int c, eol;
    if (m == WM_NCCREATE)
        return DefWindowProcA(h, m, w, l);
    if (m == WM_CREATE) {
        const CREATESTRUCTA *cs = (const CREATESTRUCTA *)l;
        e = create(h, cs);
        if (cs->lpszName && *cs->lpszName)
            settext(e, cs->lpszName);
        return 0;
    }
    if (!e)
        return DefWindowProcA(h, m, w, l);
    if (filter(e, m, &w, &l))
        return 0;
    switch (m) {
    case WM_NCDESTROY:
        destroy(e);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT p;
        BeginPaint(h, &p);
        draw(e, p.hdc, &p.rcPaint);
        EndPaint(h, &p);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        area(e, 0);
        return 0;
    case WM_SYSCOLORCHANGE:
        InvalidateRect(h, 0, FALSE);
        return 0;
    case WM_SETFOCUS:
        e->focus = 1;
        e->crt = 0;
        caret(e);
        dirty(e, e->a, e->b);
        cmd(e, EN_SETFOCUS);
        return 0;
    case WM_KILLFOCUS:
        DestroyCaret();
        e->focus = 0;
        dirty(e, e->a, e->b);
        cmd(e, EN_KILLFOCUS);
        return 0;
    case WM_GETDLGCODE:
        c = DLGC_WANTCHARS | DLGC_WANTARROWS | DLGC_WANTTAB | (e->opt & ECO_SAVESEL ? 0 : DLGC_HASSETSEL);
        return e->st & ES_MULTILINE && e->opt & ECO_WANTRETURN ? c | DLGC_WANTALLKEYS : c;
    case WM_KEYDOWN:
        return key(e, (int)w) ? 0 : DefWindowProcA(h, m, w, l);
    case WM_SYSKEYDOWN:
        if (w == VK_BACK) {
            SendMessageA(h, WM_UNDO, 0, 0);
            return 0;
        }
        break;
    case WM_CHAR:
        character(e, (int)(w & 0xFF));
        return 0;
    case WM_SETCURSOR:
        if ((HWND)w != h || LOWORD(l) != HTCLIENT)
            break;
        {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(h, &p);
            c = cp_at(e, p.x, p.y, &eol);
            SetCursor(LoadCursorA(0, c >= LO(e) && c < HI(e) ? IDC_ARROW : IDC_IBEAM));
        }
        return 1;
    case WM_LBUTTONDOWN:
        if (!e->focus)
            SetFocus(h);
        c = cp_at(e, (short)LOWORD(l), (short)HIWORD(l), &eol);
        e->goalx = -1;
        SetCapture(h);
        SetTimer(h, T_DRAG, 100, 0);
        setsel(e, w & MK_SHIFT ? e->a : c, c, eol);
        return 0;
    case WM_LBUTTONDBLCLK:
        c = cp_at(e, (short)LOWORD(l), (short)HIWORD(l), &eol);
        if (c < e->len && cls(e, c) != 3) {
            int a = c, k = cls(e, c);
            while (a && cls(e, a - 1) == k)
                a--;
            while (c < e->len && cls(e, c) == k)
                c++;
            while (k != 2 && c < e->len && cls(e, c) == 2)
                c++;
            setsel(e, a, c, 0);
        }
        return 0;
    case WM_TIMER:
        if (w == T_DRAG && GetCapture() == h) {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(h, &p);
            if (p.y < e->rc.top || p.y >= e->rc.bottom || p.x < 0 || p.x >= e->rc.right)
                drag(e, p.x, p.y);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (GetCapture() == h)
            drag(e, (short)LOWORD(l), (short)HIWORD(l));
        return 0;
    case WM_LBUTTONUP:
        KillTimer(h, T_DRAG);
        if (GetCapture() == h)
            ReleaseCapture();
        return 0;
    case WM_RBUTTONUP:
        context(e);
        return 0;
    case WM_VSCROLL: scroll(e, SB_VERT, w); return 0;
    case WM_HSCROLL: scroll(e, SB_HORZ, w); return 0;
    case WM_SETTEXT:
        settext(e, (const char *)l);
        return 1;
    case WM_GETTEXTLENGTH:
        return e->len;
    case WM_GETTEXT:
        if (!w)
            return 0;
        c = (int)w - 1 < e->len ? (int)w - 1 : e->len;
        plaincopy((char *)l, e->t, c);
        return c;
    case WM_GETFONT:
        return (LRESULT)e->font;
    case WM_SETFONT: {
        CHARFORMATA f;
        e->font = (HFONT)w;
        fontfmt(e->font, &f);
        format(e, 0, &f);
        setchars(e, 0, e->len + 1, &f, 0);
        bars(e);
        caret(e);
        return 0;
    }
    case WM_COPY:
        copy(e);
        return 0;
    case WM_CUT:
        if (e->ro || !may(e, LO(e), HI(e), m, w, l))
            return 0;
        copy(e);
        cut(e, LO(e), HI(e));
        show(e);
        return 0;
    case WM_CLEAR:
        if (!e->ro && may(e, LO(e), HI(e), m, w, l)) {
            cut(e, LO(e), HI(e));
            show(e);
        }
        return 0;
    case WM_PASTE:
        if (!e->ro && may(e, LO(e), HI(e), m, w, l)) {
            paste(e, 0);
            show(e);
        }
        return 0;
    case WM_UNDO:
        return em(e, EM_UNDO, 0, 0);
    }
    if (m >= EM_GETSEL && m <= EM_GETSEL + 0x2F || m >= WM_USER)
        return em(e, m, w, l);
    return DefWindowProcA(h, m, w, l);
}

static LRESULT em(struct ed *e, UINT m, WPARAM w, LPARAM l)
{
    CHARRANGE *r = (CHARRANGE *)l;
    POINTL *p;
    int a = LO(e), b = HI(e), i;
    switch (m) {
    case EM_GETSEL:
        if (w)
            *(DWORD *)w = a;
        if (l)
            *(DWORD *)l = b;
        return MAKELONG(a > 0xFFFF ? 0xFFFF : a, b > 0xFFFF ? 0xFFFF : b);
    case EM_EXGETSEL:
        r->cpMin = a;
        r->cpMax = b;
        return 0;
    case EM_SETSEL: case EM_EXSETSEL:
        a = m == EM_SETSEL ? (int)w : r->cpMin;
        b = m == EM_SETSEL ? (int)l : r->cpMax;
        if (a < 0)
            a = b = e->b;                           /* -1: nur aufheben       */
        else {
            if (b < 0 || b > e->len)
                b = e->len;
            if (a > e->len)
                a = e->len;
        }
        setsel(e, a, b, 0);
        if (m == EM_SETSEL && !(e->opt & ECO_NOHIDESEL && !e->focus))
            show(e);
        return e->b;
    case EM_GETRECT:
        *(RECT *)l = e->rc;
        return 0;
    case EM_SETRECT: case EM_SETRECTNP:
        if (l) {
            e->rc = *(RECT *)l;
            layall(e);
            bars(e);
        } else
            area(e, 1);
        InvalidateRect(e->h, 0, FALSE);
        return 0;
    case EM_SCROLL:
        if (w > SB_PAGEDOWN)
            return 0;
        i = line_of(e, cp_at(e, e->rc.left, e->rc.top, 0), 0);
        scroll(e, SB_VERT, w);              /* wie viele Zeilen es waren      */
        return MAKELONG(line_of(e, cp_at(e, e->rc.left, e->rc.top, 0), 0) - i, TRUE);
    case EM_LINESCROLL:
        i = line_of(e, cp_at(e, 0, e->rc.top, 0), 0) + (int)l;
        i = i < 0 ? 0 : i >= e->nl ? e->nl - 1 : i;
        scrollto(e, e->xoff + (int)w * 8, e->l[i].y);
        return 1;
    case EM_SCROLLCARET:
        show(e);
        return 1;
    case EM_GETMODIFY:  return e->modify;
    case EM_SETMODIFY:  e->modify = w ? -1 : 0; return 0;
    case EM_GETLINECOUNT: return e->nl;
    case EM_LINEINDEX:
        i = (int)w == -1 ? line_of(e, e->b, e->eol) : (int)w;
        return i >= 0 && i < e->nl ? e->l[i].cp : -1;
    case EM_GETTHUMB:   return e->yoff;
    case EM_LINELENGTH:
        if ((int)w == -1) {                         /* nicht Gewaehltes       */
            i = line_of(e, b, 0);
            return a - e->l[line_of(e, a, 0)].cp + cp_in(e, i, 0x7FFFFFF) - b;
        }
        if ((int)w > e->len)
            return 0;
        i = line_of(e, (int)w, 0);
        return cp_in(e, i, 0x7FFFFFF) - e->l[i].cp;
    case EM_GETLINE: {
        int max = *(WORD *)l, n;
        if ((int)w >= e->nl)
            return 0;
        n = (e->l[w].next > e->len ? e->len : e->l[w].next) - e->l[w].cp;
        if (n > max)
            n = max;
        rcpy((char *)l, e->t + e->l[w].cp, n);
        if (n < max)
            ((char *)l)[n] = 0;
        return n;
    }
    case EM_REPLACESEL: {
        const char *s = (const char *)l;
        if (!may(e, a, b, m, w, l))
            return 0;
        i = s ? lstrlenA(s) : 0;
        if (i >= 5 && req(s, "{\\rtf", 5))
            load_mem(e, SF_RTF | SFF_SELECTION, s, i);
        else
            type(e, s, i, 1);
        if (!w)
            undo_drop(e);
        show(e);
        return i;
    }
    case EM_LIMITTEXT:  e->limit = w ? (int)w : 65536; return 0;
    case EM_EXLIMITTEXT: e->limit = l ? (int)l : 65536; return 0;
    case EM_GETLIMITTEXT: return e->limit;
    case EM_CANUNDO:    return e->unok;
    case EM_UNDO:
        if (!e->unok)
            return 0;
        undo(e);
        changed(e);
        show(e);
        return 1;
    case EM_EMPTYUNDOBUFFER: undo_drop(e); return 0;
    case EM_LINEFROMCHAR: case EM_EXLINEFROMCHAR:
        i = m == EM_LINEFROMCHAR ? (int)w : (int)l;
        return i < 0 ? line_of(e, a, e->eol && a == b) : line_of(e, i, 0);
    case EM_SETREADONLY:
        e->ro = w != 0;
        e->opt = e->opt & ~ECO_READONLY | (e->ro ? ECO_READONLY : 0);
        SetWindowLongA(e->h, GWL_STYLE, GetWindowLongA(e->h, GWL_STYLE) & ~ES_READONLY | (e->ro ? ES_READONLY : 0));
        return 1;
    case EM_GETFIRSTVISIBLELINE:
        return line_of(e, cp_at(e, e->rc.left, e->rc.top, 0), 0);
    case EM_POSFROMCHAR:                            /* 1.0: w = POINTL, l = cp */
        i = snap(e, (int)w >= 0x40000 ? (int)l : (int)w);
        a = line_of(e, i, 0);
        b = e->rc.left + x_of(e, a, i) - e->xoff;
        a = e->rc.top + e->l[a].y - e->yoff;
        if ((int)w < 0x40000)
            return MAKELONG(b, a);
        p = (POINTL *)w;
        p->x = b;
        p->y = a;
        return 0;
    case EM_CHARFROMPOS:
        p = (POINTL *)l;
        return p ? cp_at(e, p->x, p->y, 0) : -1;
    case EM_CANPASTE:   return !e->ro && can_paste((UINT)w);
    case EM_PASTESPECIAL:
        if (!e->ro && may(e, a, b, m, w, l)) {
            paste(e, (UINT)w);
            show(e);
        }
        return 0;
    case EM_FINDTEXT:   return find(e, (UINT)w, (FINDTEXTA *)l, 0);
    case EM_FINDTEXTEX: return find(e, (UINT)w, (FINDTEXTA *)l, &((FINDTEXTEXA *)l)->chrgText);
    case EM_FINDWORDBREAK: return wbreak(e, (int)w, (int)l);
    case EM_FORMATRANGE: return format_range(e, w != 0, (FORMATRANGE *)l);
    case EM_DISPLAYBAND: return 0;                  /* EM_FORMATRANGE malt schon alles */
    case EM_GETCHARFORMAT: return getchars(e, !w, (CHARFORMATA *)l);
    case EM_SETCHARFORMAT: return format(e, (UINT)w, (CHARFORMATA *)l);
    case EM_GETPARAFORMAT: return getparas(e, (PARAFORMAT *)l);
    case EM_SETPARAFORMAT:
        if (!l)
            return 0;
        setparas(e, a, b, (PARAFORMAT *)l, 1);
        changed(e);
        return 1;
    case EM_GETEVENTMASK: return e->mask;
    case EM_SETEVENTMASK:
        i = e->mask;
        e->mask = l;
        return i;
    case EM_GETOLEINTERFACE:
        if (!l)
            return 0;
        *(void **)l = &e->ole;
        e->ole.ref++;
        return 1;
    case EM_SETOLECALLBACK: setcb(e, (void *)l); return 1;
    case EM_GETSELTEXT: return range(e, a, b, (char *)l);
    case EM_GETTEXTRANGE: return range(e, r->cpMin, r->cpMax, ((TEXTRANGEA *)l)->lpstrText);
    case EM_HIDESELECTION:
        e->hide = w != 0;
        if (l)
            e->opt = e->opt & ~ECO_NOHIDESEL | (w ? 0 : ECO_NOHIDESEL);
        dirty(e, a, b);
        if (e->focus) {
            if (e->hide)
                HideCaret(e->h);
            else
                ShowCaret(e->h);
        }
        return 0;
    case EM_REQUESTRESIZE: ask_size(e); return 0;
    case EM_SELECTIONTYPE: return seltype(e);
    case EM_SETBKGNDCOLOR:
        i = e->sysbk ? GetSysColor(COLOR_WINDOW) : e->bk;
        e->sysbk = w != 0;
        e->bk = (COLORREF)l;
        InvalidateRect(e->h, 0, FALSE);
        return i;
    case EM_SETTARGETDEVICE:                        /* 0,1: nicht umbrechen   */
        i = l && !w;
        if (i != e->nowrap && e->st & ES_MULTILINE) {
            e->nowrap = i;
            layall(e);
            scrollto(e, 0, e->yoff);
            bars(e);
        }
        return 1;
    case EM_STREAMIN:   return stream_in(e, (UINT)w, (EDITSTREAM *)l);
    case EM_STREAMOUT:  return stream_out(e, (UINT)w, (EDITSTREAM *)l);
    case EM_GETOPTIONS: return e->opt;
    case EM_SETOPTIONS:
        switch (w) {
        case ECOOP_SET: e->opt = l; break;
        case ECOOP_OR:  e->opt |= l; break;
        case ECOOP_AND: e->opt &= l; break;
        case ECOOP_XOR: e->opt ^= l; break;
        }
        e->ro = (e->opt & ECO_READONLY) != 0;
        dirty(e, a, b);
        return e->opt;
    }
    return 0;
}

BOOL WINAPI RichMain(HINSTANCE h, DWORD why, LPVOID r)
{
    WNDCLASSA c;
    (void)r;
    if (why == DLL_PROCESS_ATTACH) {
        inst = h;
        ZeroMemory(&c, sizeof(c));
        c.style = CS_DBLCLKS | CS_GLOBALCLASS;
        c.lpfnWndProc = RichProc;
        c.cbWndExtra = sizeof(void *);
        c.hInstance = inst;
        c.lpszClassName = "RICHEDIT";
        RegisterClassA(&c);
    }
    return TRUE;
}
