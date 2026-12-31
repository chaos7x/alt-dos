/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Vorgaben, Knoepfe, Texte, Eingabefelder,
 * Rollbalken. Listen stehen in list.c.
 *
 * Eingabefelder hier haben eine Zeile, die mit mehreren (ES_MULTILINE) stehen in edit.c. */
#include "gi.h"

/* --- Vorgaben ----------------------------------------------------------------------- */

static HBRUSH ctl_colors(HDC h, unsigned type)
{
    struct dc *d = DCP(h);
    int white = type == CTLCOLOR_EDIT || type == CTLCOLOR_LISTBOX;
    if (d) {
        d->fg = white ? look->text : look->face_text;
        d->bg = white ? look->window : look->face;
    }
    return (HBRUSH)((white ? COLOR_WINDOW : COLOR_BTNFACE) + 1);
}
/* Farben eines Bedienelements; das Elternfenster darf sie aendern */
uint32_t ctl_ground(struct wnd *w, HDC h, unsigned type)
{
    uint32_t c = look->window;
    HWND p = w->notify ? w->notify : GuiGetParent(w->h);
    HBRUSH b = (HBRUSH)send(p, WM_CTLCOLOR, h, MAKELONG(w->h, type));
    if (!b)
        b = ctl_colors(h, type);
    brush_rgb(b, &c);
    return c;
}
void ctl_say(struct wnd *w, int code)
{
    HWND p = w->notify ? w->notify : GuiGetParent(w->h);
    send(p, WM_COMMAND, (WORD)w->id, MAKELONG(w->h, code));
}
long GuiDefWindowProc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd *w = W(h);
    if (!w)
        return 0;
    switch (m) {
    case WM_NCCREATE:
    case WM_QUERYENDSESSION:
        return 1;
    case WM_SETTEXT:
        GuiFree(w->text);
        w->text = dup(GUI_PTR(lp));
        if (w->wid)
            dsp_title(w->wid, w->text ? plain(w->text) : "");
        else if (w->c.y0 >= CAPH || w->mini)
            w->nc = 1;
        return 1;
    case WM_GETTEXT:
        s_cpy(GUI_PTR(lp), w->text, (int)wp);
        return wp ? s_len(GUI_PTR(lp)) : 0;
    case WM_GETTEXTLENGTH:
        return s_len(w->text);
    case WM_ERASEBKGND: {
        uint32_t c;
        if (!w->cls->bg && !w->dlg)
            return 0;
        c = look->face;
        if (w->dlg || brush_rgb(w->cls->bg, &c))
            d_fill(DCP(wp), 0, 0, w->c.x1 - w->c.x0, w->c.y1 - w->c.y0, c);
        return 1;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        GuiBeginPaint(h, &ps);
        GuiEndPaint(h, &ps);
        return 0;
    }
    case WM_CLOSE:
        GuiDestroyWindow(h);
        return 0;
    case WM_SETREDRAW:
        w->noredraw = !wp;
        return 0;
    case WM_SETFONT:
        w->font = wp;
        return 0;
    case WM_GETFONT:
        return (long)w->font;
    case WM_CTLCOLOR:
        return (long)ctl_colors(wp, HIWORD(lp));
    case WM_VKEYTOITEM:
    case WM_CHARTOITEM:
        return -1;
    case WM_SYSCOMMAND:
        if (mdi_child(w) && ((wp & 0xFFF0) != SC_KEYMENU || lp == '-'))
            return mdi_sys(w, wp & 0xFFF0);
        switch (wp & 0xFFF0) {
        case SC_CLOSE:    send(h, WM_CLOSE, 0, 0); break;
        case SC_MINIMIZE: GuiShowWindow(h, SW_MINIMIZE); break;
        case SC_MAXIMIZE: GuiShowWindow(h, SW_SHOWMAXIMIZED); break;
        case SC_RESTORE:  GuiShowWindow(h, SW_RESTORE); break;
        case SC_KEYMENU:  menubar_key(top_of(w), upc((int)lp)); break;
        default: break;
        }
        return 0;
    case WM_SYSKEYDOWN:
        if (wp == VK_F10)
            menubar_key(top_of(w), 0);
        return 0;
    case WM_SYSCHAR:
        if (wp > 32)
            menubar_key(top_of(w), upc((int)wp));
        return 0;
    case WM_MOUSEWHEEL:
        if (w->parent != desk)
            return send(w->parent->h, m, wp, lp);
        return 0;
    case WM_RBUTTONUP: {
        POINT p = { GET_X(lp), GET_Y(lp) };
        GuiClientToScreen(h, &p);
        send(h, WM_CONTEXTMENU, h, MAKELONG(p.x, p.y));
        return 0;
    }
    case WM_CONTEXTMENU:
        if (w->parent != desk)
            return send(w->parent->h, m, wp, lp);
        return 0;
    default:
        return 0;
    }
}

/* --- Knopf ----------------------------------------------------------------------------- */

struct btn { int check, down, focus, held; };
static void btn_paint(struct wnd *w, struct dc *d, HDC h)
{
    static const uint8_t tick[8] = { 0x00, 0x02, 0x06, 0x8C, 0xD8, 0x70, 0x20, 0 },
        ring[24] = { 0x0F, 0x00, 0x30, 0xC0, 0x40, 0x20, 0x40, 0x20, 0x80, 0x10, 0x80, 0x10,
                     0x80, 0x10, 0x80, 0x10, 0x40, 0x20, 0x40, 0x20, 0x30, 0xC0, 0x0F, 0x00 },
        disc[24] = { 0x00, 0x00, 0x0F, 0x00, 0x3F, 0xC0, 0x3F, 0xC0, 0x7F, 0xE0, 0x7F, 0xE0,
                     0x7F, 0xE0, 0x7F, 0xE0, 0x3F, 0xC0, 0x3F, 0xC0, 0x0F, 0x00, 0x00, 0x00 },
        cross[22] = { 0x80, 0x20, 0x40, 0x40, 0x20, 0x80, 0x11, 0x00, 0x0A, 0x00, 0x04, 0x00,
                      0x0A, 0x00, 0x11, 0x00, 0x20, 0x80, 0x40, 0x40, 0x80, 0x20 },
        dot[6] = { 0x78, 0xFC, 0xFC, 0xFC, 0xFC, 0x78 };
    struct btn *b = w->data;
    int cw = w->c.x1 - w->c.x0, ch = w->c.y1 - w->c.y0, k = w->style & 15, y, e, tw, i;
    unsigned f = w->font ? font_df(w->font) : UF;
    uint32_t bg = ctl_ground(w, h, CTLCOLOR_BTN);
    uint32_t fg = w->style & WS_DISABLED ? look->gray : d->fg;
    const char *s = w->text ? w->text : "";
    tw = amp_w(s, f);
    if (k == BS_OWNERDRAW) {
        DRAWITEMSTRUCT di = { ODT_BUTTON, (WORD)w->id, 0, ODA_DRAWENTIRE,
            (WORD)((b->down ? ODS_SELECTED : 0) | (b->focus ? ODS_FOCUS : 0) |
                   (w->style & WS_DISABLED ? ODS_DISABLED : 0)), w->h, h, { 0, 0, cw, ch }, 0 };
        send(GuiGetParent(w->h), WM_DRAWITEM, (WORD)w->id, (DWORD)(uintptr_t)&di);
        return;
    }
    if (k == BS_GROUPBOX) {
        d_edge(d, 1, 8, cw - 1, ch - 8, look->light);
        d_edge(d, 0, 7, cw - 1, ch - 8, look->shadow);
        if (tw)
            d_fill(d, 7, 0, tw + 6, 15, bg);
        d_amp(d, 10, 0, s, f, fg);
        return;
    }
    if (k <= BS_DEFPUSHBUTTON) {
        e = k == BS_DEFPUSHBUTTON ? 2 : 1;
        d_edge(d, 0, 0, cw, ch, look->frame);
        if (look->nt)                   /* runde Ecken */
            for (i = 0; i < 4; i++)
                d_fill(d, i & 1 ? cw - 1 : 0, i & 2 ? ch - 1 : 0, 1, 1, bg);
        if (e == 2)
            d_edge(d, 1, 1, cw - 2, ch - 2, look->frame);
        d_fill(d, e, e, cw - 2 * e, ch - 2 * e, look->face);
        if (b->down) {
            d_fill(d, e, e, cw - 2 * e, 1, look->shadow);
            d_fill(d, e, e, 1, ch - 2 * e, look->shadow);
        } else
            d_box(d, e, e, cw - 2 * e, ch - 2 * e, 0);
        i = (cw - tw) / 2 + b->down;
        y = (ch - 15) / 2 + b->down;
        d_amp(d, i, y, s, f, fg);
        if (b->focus) {
            RECT r = { i - 3, y - 1, i + tw + 3, y + 16 };
            GuiDrawFocusRect(h, &r);
        }
        return;
    }
    d_fill(d, 0, 0, cw, ch, bg);
    y = (ch - 13) / 2;
    if (k == BS_RADIOBUTTON || k == BS_AUTORADIOBUTTON) {
        d_mono(d, 0, y, 12, 12, disc, 2, b->down ? look->face : look->window);
        d_mono(d, 0, y, 12, 12, ring, 2, look->text);
        if (b->check)
            d_mono(d, 3, y + 3, 6, 6, dot, 1, fg);
    } else {
        d_fill(d, 0, y, 13, 13, b->check == 2 || b->down ? look->face : look->window);
        d_edge(d, 0, y, 13, 13, look->text);
        if (b->check && look->nt)
            d_mono(d, 1, y + 1, 11, 11, cross, 2, look->text);
        else if (b->check)
            d_mono(d, 3, y + 3, 8, 8, tick, 1, look->text);
    }
    d_amp(d, 20, (ch - 15) / 2, s, f, fg);
    if (b->focus && *s) {
        RECT r = { 17, (ch - 15) / 2 - 1, 23 + tw, (ch - 15) / 2 + 16 };
        d->fg = look->face_text;
        GuiDrawFocusRect(h, &r);
    }
}
static int is_group(const struct wnd *w, const struct wnd *from)        /* beginnt eine */
{
    return w != from && (w->style & WS_GROUP) != 0;
}
static void radio_off(struct wnd *w)    /* die anderen der Gruppe */
{
    struct wnd *k, *a = w->parent->child;
    for (k = a; k && k != w->next; k = k->next)
        if (k->style & WS_GROUP)
            a = k;
    for (k = a; k && !(k != a && is_group(k, a)); k = k->next)
        if (k != w && !s_icmp(k->cls->name, "BUTTON") && (k->style & 15) == BS_AUTORADIOBUTTON)
            send(k->h, BM_SETCHECK, 0, 0);
}
static void btn_click(struct wnd *w)
{
    struct btn *b = w->data;
    int k = w->style & 15;
    if (k == BS_AUTOCHECKBOX)
        send(w->h, BM_SETCHECK, !b->check, 0);
    else if (k == 6)                    /* drei Zustaende */
        send(w->h, BM_SETCHECK, (WORD)((b->check + 1) % 3), 0);
    else if (k == BS_AUTORADIOBUTTON) {
        send(w->h, BM_SETCHECK, 1, 0);
        radio_off(w);
    }
    ctl_say(w, BN_CLICKED);
}
static void btn_down(struct wnd *w, int on)
{
    struct btn *b = w->data;
    if (b->down != on) {
        b->down = on;
        inval(w, 0, 0);
        GuiUpdateWindow(w->h);
    }
}
static long btn_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd *w = W(h);
    struct btn *b = w->data;
    int in, k = w->style & 15;
    switch (m) {
    case WM_NCCREATE:
        w->data = GuiAlloc(sizeof *b);
        return w->data != 0;
    case WM_GETDLGCODE:
        return k == BS_GROUPBOX ? DLGC_STATIC : k == BS_PUSHBUTTON ? DLGC_BUTTON | DLGC_UNDEFPUSHBUTTON
               : k == BS_DEFPUSHBUTTON ? DLGC_BUTTON | DLGC_DEFPUSHBUTTON
               : k == BS_RADIOBUTTON || k == BS_AUTORADIOBUTTON ? DLGC_BUTTON | DLGC_RADIOBUTTON
               : DLGC_BUTTON;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = GuiBeginPaint(h, &ps);
        if (dc)
            btn_paint(w, DCP(dc), dc);
        GuiEndPaint(h, &ps);
        return 0;
    }
    case WM_ENABLE:
    case WM_SETFONT:
        inval(w, 0, 0);
        break;
    case WM_SETTEXT:
        GuiDefWindowProc(h, m, wp, lp);
        inval(w, 0, 0);
        return 1;
    case BM_GETCHECK:
        return b->check;
    case BM_SETCHECK:
        if (b->check != (int)wp) {
            b->check = (int)wp;
            inval(w, 0, 0);
        }
        return 0;
    case BM_SETSTATE:
        btn_down(w, wp != 0);
        return 0;
    case BM_SETSTYLE:
        w->style = (w->style & ~0xFUL) | (wp & 15);
        inval(w, 0, 0);
        return 0;
    case WM_SETFOCUS:
        b->focus = 1;
        inval(w, 0, 0);
        dlg_defs(w->parent, w);
        if (k == BS_RADIOBUTTON)
            ctl_say(w, BN_CLICKED);
        return 0;
    case WM_KILLFOCUS:
        if (b->held && h_capture == h)
            GuiReleaseCapture();        /* sonst bliebe die Maus hier haengen */
        b->focus = b->held = 0;
        b->down = 0;
        inval(w, 0, 0);
        dlg_defs(w->parent, W(wp));
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        GuiSetFocus(h);
        if (W(h) != w)
            return 0;
        b->held = 1;
        GuiSetCapture(h);
        btn_down(w, 1);
        return 0;
    case WM_MOUSEMOVE:
        if (b->held && h_capture == h)
            btn_down(w, GET_X(lp) >= 0 && GET_Y(lp) >= 0 && GET_X(lp) < w->w && GET_Y(lp) < w->h_);
        return 0;
    case WM_LBUTTONUP:
        if (!b->held)
            return 0;
        in = b->down;
        b->held = 0;
        GuiReleaseCapture();
        btn_down(w, 0);
        if (in)
            btn_click(w);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_SPACE && !b->held)
            btn_down(w, 1);
        return 0;
    case WM_KEYUP:
        if (wp == VK_SPACE && b->down && !b->held) {
            btn_down(w, 0);
            btn_click(w);
        }
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

/* --- fester Text --------------------------------------------------------------------------- */

static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}
static long static_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd *w = W(h);
    unsigned k = w->style & 15;
    switch (m) {
    case WM_GETDLGCODE:
        return DLGC_STATIC;
    case WM_ERASEBKGND:
        return 1;
    case WM_ENABLE:
        inval(w, 0, 0);
        return 0;
    case WM_SETFONT:
        w->font = wp;
        inval(w, 0, 0);
        return 0;
    case WM_SETTEXT:
        if (w->text && lp && same(w->text, GUI_PTR(lp)))
            return 1;                   /* Anzeigen setzen oft dasselbe */
        GuiDefWindowProc(h, m, wp, lp);
        inval(w, 0, 0);
        return 1;
    case WM_USER:                       /* STM_SETICON */
        w->data = 0;
        w->extra0 = wp;
        inval(w, 0, 0);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = GuiBeginPaint(h, &ps);
        struct dc *d = DCP(dc);
        RECT r = { 0, 0, w->c.x1 - w->c.x0, w->c.y1 - w->c.y0 };
        uint32_t bg;
        if (!d)
            return 0;
        bg = ctl_ground(w, dc, CTLCOLOR_STATIC);
        if (k >= SS_BLACKRECT && k <= 9) {
            const uint32_t c[3] = { look->frame, look->desk, look->window };
            if (k < 7)
                d_fill(d, 0, 0, r.right, r.bottom, c[k - 4]);
            else
                d_edge(d, 0, 0, r.right, r.bottom, c[k - 7]);
        } else {
            d_fill(d, 0, 0, r.right, r.bottom, bg);
            d->opaque = 0;
            d->font = w->font ? w->font : GuiGetStockObject(look->bold ? SYSTEM_FONT : ANSI_VAR_FONT);
            if (w->style & WS_DISABLED)
                d->fg = look->gray;
            if (k == SS_ICON)
                GuiDrawIcon(dc, 0, 0, w->extra0);
            else
                GuiDrawText(dc, w->text ? w->text : "", -1, &r,
                            (WORD)((k == SS_CENTER ? DT_CENTER : k == SS_RIGHT ? DT_RIGHT : 0) |
                                   (k <= SS_RIGHT ? DT_WORDBREAK : 0) |
                                   (k == SS_SIMPLE ? DT_SINGLELINE : 0) |
                                   (w->style & SS_NOPREFIX ? DT_NOPREFIX : 0)));
        }
        GuiEndPaint(h, &ps);
        return 0;
    }
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

/* --- Eingabefeld ------------------------------------------------------------------------------ */

struct ed {
    char *s, *old;                      /* old: vor der letzten Aenderung */
    int n, max, limit, a, b, x, focus, held, mod, pass;
};
#define EPAD    3
static unsigned ed_font(struct wnd *w) { return w->font ? font_df(w->font) : DF_UI; }
static int ed_w(struct wnd *w, struct ed *e, int n)
{
    return e->pass ? n * text_w("*", 1, ed_font(w)) : text_w(e->s, n, ed_font(w));
}
static void ed_paint(struct wnd *w, struct dc *d, HDC h)
{
    struct ed *e = w->data;
    int cw = w->c.x1 - w->c.x0, ch = w->c.y1 - w->c.y0, f = (int)ed_font(w), y, at, lo, hi, x, c;
    uint32_t bg = ctl_ground(w, h, CTLCOLOR_EDIT), fg = w->style & WS_DISABLED ? look->gray : d->fg;
    char star[64];
    const char *s = e->s;
    struct rc all = { d->ox + EPAD, 0, d->ox + cw - EPAD, 32767 };
    int i, k = 0;
    if (w->style & ES_READONLY && !(w->style & WS_BORDER))
        bg = look->face;
    if (e->pass) {
        memset(star, '*', sizeof star);
        s = star;
    }
    at = ed_w(w, e, e->b);
    if (at - e->x > cw - 2 * EPAD - 1)
        e->x = at - (cw - 2 * EPAD) + 1 + (cw > 60 ? 20 : 0);
    if (at < e->x)
        e->x = at > 20 ? at - 20 : 0;
    y = (ch - font_h((unsigned)f)) / 2;
    y = y < 0 ? 0 : y;
    d_fill(d, 0, 0, cw, ch, bg);
    for (i = 0; i < d->g.n; i++)
        if (cut(&d->g.r[i], &all))
            d->g.r[k++] = d->g.r[i];
    d->g.n = k;
    lo = e->a < e->b ? e->a : e->b;
    hi = e->a < e->b ? e->b : e->a;
    c = e->pass && e->n > 60 ? 60 : e->n;
    x = EPAD - e->x;
    if (!e->focus || lo == hi)
        d_text(d, x, y, s, c, (unsigned)f, fg, DC_NONE);
    else {
        int x1 = x + ed_w(w, e, lo), x2 = x + ed_w(w, e, hi);
        d_fill(d, x1, 0, x2 - x1, ch, look->pick);
        d_text(d, x, y, s, lo, (unsigned)f, fg, DC_NONE);
        d_text(d, x1, y, s + lo, hi - lo, (unsigned)f, look->pick_text, DC_NONE);
        d_text(d, x2, y, s + hi, c - hi, (unsigned)f, fg, DC_NONE);
    }
    if (e->focus)
        d_fill(d, x + at, y, 1, font_h((unsigned)f), fg);
}
static void ed_changed(struct wnd *w)
{
    struct ed *e = w->data;
    e->mod = 1;
    inval(w, 0, 0);
    ctl_say(w, 0x400);                  /* EN_UPDATE */
    ctl_say(w, EN_CHANGE);
}
static int ed_put(struct wnd *w, const char *s, int n)  /* statt der Auswahl */
{
    struct ed *e = w->data;
    int lo = e->a < e->b ? e->a : e->b, hi = e->a < e->b ? e->b : e->a, i;
    char *t;
    for (i = 0; i < n && s[i] != '\r' && s[i] != '\n'; i++)
        ;
    n = i;
    if (n && e->n - (hi - lo) + n > e->limit) {
        n = e->limit - e->n + (hi - lo);
        if (n <= 0)                     /* voll: die Auswahl bleibt stehen */
            return 0;
    }
    if (!n && lo == hi)
        return 0;
    t = GuiAlloc((unsigned)(e->n - (hi - lo) + n + 1));
    if (!t)
        return 0;
    memcpy(t, e->s, (unsigned)lo);
    memcpy(t + lo, s, (unsigned)n);
    memcpy(t + lo + n, e->s + hi, (unsigned)(e->n - hi));
    GuiFree(e->old);
    e->old = e->s;
    e->s = t;
    e->n += n - (hi - lo);
    e->a = e->b = lo + n;
    return 1;
}
static BOOL ed_copy(struct ed *e)        /* 0 = nichts in die Ablage gekommen */
{
    int lo = e->a < e->b ? e->a : e->b, hi = e->a < e->b ? e->b : e->a;
    return hi > lo && !e->pass && GuiSetClipboardData(CF_TEXT, e->s + lo, (unsigned)(hi - lo));
}
static void ed_paste(struct wnd *w)
{
    unsigned n = GuiGetClipboardSize(CF_TEXT);
    char *t = n ? GuiAlloc(n + 1) : 0;
    if (!t)
        return;
    n = GuiGetClipboardData(CF_TEXT, 0, t, n);
    while (n && !t[n - 1])
        n--;
    if (ed_put(w, t, (int)n))
        ed_changed(w);
    GuiFree(t);
}
static int ed_at(struct wnd *w, struct ed *e, int x)
{
    int i;
    x += e->x - EPAD;
    for (i = 0; i < e->n && ed_w(w, e, i) + (ed_w(w, e, i + 1) - ed_w(w, e, i)) / 2 < x; i++)
        ;
    return i;
}
static void ed_go(struct wnd *w, struct ed *e, int to, int keep)
{
    e->b = to < 0 ? 0 : to > e->n ? e->n : to;
    if (!keep)
        e->a = e->b;
    inval(w, 0, 0);
}
static int ed_word(struct ed *e, int i, int d)
{
    if (d > 0) {
        while (i < e->n && e->s[i] != ' ' && e->s[i] != '\\') i++;
        while (i < e->n && (e->s[i] == ' ' || e->s[i] == '\\')) i++;
    } else {
        while (i && (e->s[i - 1] == ' ' || e->s[i - 1] == '\\')) i--;
        while (i && e->s[i - 1] != ' ' && e->s[i - 1] != '\\') i--;
    }
    return i;
}
static long ed_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd *w = W(h);
    struct ed *e = w->data;
    int shift = (m_keys & NKM_SHIFT) != 0, ctrl = (m_keys & NKM_CTRL) != 0;
    int ro = (w->style & ES_READONLY) != 0;
    char c;
    if (w->style & ES_MULTILINE && med_proc)
        return med_proc(h, m, wp, lp);
    switch (m) {
    case WM_NCCREATE:
        e = w->data = GuiAlloc(sizeof *e);
        if (!e)
            return 0;
        e->limit = 30000;
        e->pass = (w->style & ES_PASSWORD) != 0;
        e->s = dup(w->text);
        e->n = s_len(e->s);
        return e->s != 0;
    case WM_NCDESTROY:
        GuiFree(e->s);
        GuiFree(e->old);
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTCHARS | DLGC_HASSETSEL | DLGC_WANTARROWS;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc;
        inval(w, 0, 0);                 /* immer ganz: es ist nur eine Zeile */
        dc = GuiBeginPaint(h, &ps);
        if (dc)
            ed_paint(w, DCP(dc), dc);
        GuiEndPaint(h, &ps);
        return 0;
    }
    case WM_ENABLE:
        inval(w, 0, 0);
        return 0;
    case WM_SETFONT:
        w->font = wp;
        inval(w, 0, 0);
        return 0;
    case WM_SETTEXT:
        e->a = 0;
        e->b = e->n;
        if (!ed_put(w, lp ? GUI_PTR(lp) : "", s_len(GUI_PTR(lp))) && !e->n)
            return 1;
        e->a = e->b = e->x = 0;
        GuiFree(e->old);
        e->old = 0;
        ed_changed(w);
        if (W(h) == w)
            e->mod = 0;
        return 1;
    case WM_GETTEXT:
        s_cpy(GUI_PTR(lp), e->s, (int)wp);
        return wp ? s_len(GUI_PTR(lp)) : 0;
    case WM_GETTEXTLENGTH:
    case EM_LINELENGTH:
        return e->n;
    case EM_GETSEL:
        return (long)MAKELONG(e->a < e->b ? e->a : e->b, e->a < e->b ? e->b : e->a);
    case EM_SETSEL: {
        int a = LOWORD(lp) == 0xFFFF ? -1 : (int)LOWORD(lp),
            b = HIWORD(lp) == 0xFFFF ? -1 : (int)HIWORD(lp);
        if (a < 0) {
            e->a = e->b;
        } else {
            e->a = a > e->n ? e->n : a;
            e->b = b < 0 || b > e->n ? e->n : b;
        }
        inval(w, 0, 0);
        return 1;
    }
    case EM_REPLACESEL:
        if (ed_put(w, GUI_PTR(lp), s_len(GUI_PTR(lp))))
            ed_changed(w);
        return 0;
    case EM_LIMITTEXT:
        e->limit = wp ? (int)wp : 30000;
        return 0;
    case EM_GETMODIFY:  return e->mod;
    case EM_SETMODIFY:  e->mod = (int)wp; return 0;
    case EM_GETLINECOUNT: return 1;
    case EM_CANUNDO:    return e->old != 0;
    case EM_EMPTYUNDOBUFFER:
        GuiFree(e->old);
        e->old = 0;
        return 0;
    case EM_SETREADONLY:
        w->style = wp ? w->style | ES_READONLY : w->style & ~ES_READONLY;
        inval(w, 0, 0);
        return 1;
    case WM_UNDO:
    case EM_UNDO:
        if (e->old && !ro) {
            char *t = e->s;
            e->s = e->old;
            e->old = t;
            e->n = s_len(e->s);
            e->a = 0;
            e->b = e->n;
            ed_changed(w);
        }
        return 1;
    case WM_COPY:
        ed_copy(e);
        return 0;
    case WM_CUT:
        if (!ed_copy(e))                /* sonst waere der Text weg */
            return 0;
        /* fall through */
    case WM_CLEAR:
        if (!ro && ed_put(w, "", 0))
            ed_changed(w);
        return 0;
    case WM_PASTE:
        if (!ro)
            ed_paste(w);
        return 0;
    case WM_SETFOCUS:
        e->focus = 1;
        inval(w, 0, 0);
        ctl_say(w, EN_SETFOCUS);
        return 0;
    case WM_KILLFOCUS:
        e->focus = 0;
        inval(w, 0, 0);
        ctl_say(w, EN_KILLFOCUS);
        return 0;
    case WM_LBUTTONDOWN:
        GuiSetFocus(h);
        if (W(h) != w)
            return 0;
        ed_go(w, e, ed_at(w, e, GET_X(lp)), shift);
        e->held = 1;
        GuiSetCapture(h);
        return 0;
    case WM_LBUTTONDBLCLK:
        e->a = ed_word(e, e->b, -1);
        ed_go(w, e, ed_word(e, e->a, 1), 1);
        return 0;
    case WM_MOUSEMOVE:
        if (e->held && h_capture == h && ed_at(w, e, GET_X(lp)) != e->b)
            ed_go(w, e, ed_at(w, e, GET_X(lp)), 1);
        return 0;
    case WM_LBUTTONUP:
        if (e->held)
            GuiReleaseCapture();
        e->held = 0;
        return 0;
    case WM_KEYDOWN:
        switch (wp) {
        case VK_LEFT:
        case VK_UP:
            ed_go(w, e, ctrl ? ed_word(e, e->b, -1) : e->b - 1, shift);
            break;
        case VK_RIGHT:
        case VK_DOWN:
            ed_go(w, e, ctrl ? ed_word(e, e->b, 1) : e->b + 1, shift);
            break;
        case VK_HOME: ed_go(w, e, 0, shift); break;
        case VK_END:  ed_go(w, e, e->n, shift); break;
        case VK_INSERT:
            if (ctrl) send(h, WM_COPY, 0, 0);
            else if (shift) send(h, WM_PASTE, 0, 0);
            break;
        case VK_DELETE:
            if (shift && e->a != e->b) {
                send(h, WM_CUT, 0, 0);
                break;
            }
            if (ro)
                break;
            if (e->a == e->b)
                e->b = e->a < e->n ? e->a + 1 : e->a;
            if (ed_put(w, "", 0))
                ed_changed(w);
            break;
        }
        return 0;
    case WM_CHAR:
        if (wp == 3)  { send(h, WM_COPY, 0, 0); return 0; }
        if (wp == 1)  { e->a = 0; ed_go(w, e, e->n, 1); return 0; }
        if (ro)
            return 0;
        if (wp == 22) { send(h, WM_PASTE, 0, 0); return 0; }
        if (wp == 24) { send(h, WM_CUT, 0, 0); return 0; }
        if (wp == 26) { send(h, WM_UNDO, 0, 0); return 0; }
        if (wp == 8) {
            if (e->a == e->b && e->b)
                e->a = e->b - 1;
            if (ed_put(w, "", 0))
                ed_changed(w);
            return 0;
        }
        if (wp < 32 || wp == 127)
            return 0;
        c = (char)wp;
        if (w->style & 8)               /* ES_UPPERCASE */
            c = lib_up(c);
        if (ed_put(w, &c, 1))
            ed_changed(w);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

/* --- Rollbalken als Bedienelement ---------------------------------------------------------------- */

static long sb_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd *w = W(h);
    struct sb *s = w->data;
    int across = !(w->style & 1);
    switch (m) {
    case WM_NCCREATE:
        w->data = GuiAlloc(sizeof *s);
        return w->data != 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = GuiBeginPaint(h, &ps);
        if (dc)
            d_sb(DCP(dc), 0, 0, across ? w->w : w->h_, across, s);
        GuiEndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (w->style & WS_TABSTOP)
            GuiSetFocus(h);
        if (W(h) == w)
            sb_track(w, s, SB_CTL, 0, 0, across ? w->w : w->h_, across, GET_X(lp), GET_Y(lp));
        return 0;
    case WM_KEYDOWN: {
        int c = wp == VK_LEFT || wp == VK_UP ? SB_LINEUP : wp == VK_RIGHT || wp == VK_DOWN
                ? SB_LINEDOWN : wp == VK_PRIOR ? SB_PAGEUP : wp == VK_NEXT ? SB_PAGEDOWN
                : wp == VK_HOME ? SB_TOP : wp == VK_END ? SB_BOTTOM : -1;
        if (c >= 0)
            send(GuiGetParent(h), across ? WM_HSCROLL : WM_VSCROLL, (WORD)c, MAKELONG(0, h));
        return 0;
    }
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void ctl_init(void)
{
    GuiRegisterClass("BUTTON", btn_proc, CS_DBLCLKS, 0, 0, 0);
    GuiRegisterClass("STATIC", static_proc, 0, 0, 0, 0);
    GuiRegisterClass("EDIT", ed_proc, CS_DBLCLKS, 0, 0, 0);
    GuiRegisterClass("SCROLLBAR", sb_proc, CS_DBLCLKS, 0, 0, 0);
    list_init();
    mdi_init();
}
