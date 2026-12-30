/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - eingebaute Fensterklasse EDIT (ein- und mehrzeilig) und die
 * Zwischenablage (USER).
 *
 * Wie unter Windows 3.x liegt der Text in der lokalen Halde des Programms,
 * das das Feld anlegt (hInstance = Autodata): EM_GETHANDLE liefert das
 * Handle, das Programm liest es mit LocalLock, EM_SETHANDLE gibt ihm einen
 * neuen Text. Felder ohne Programm-Halde (Dialoge der GUI) bekommen ein
 * eigenes Segment mit Halde. Zeilenanfaenge in einem eigenen Segment, nach
 * jeder Aenderung neu berechnet (bei Umbruch an der Breite des Fensters).
 * Bedienung wie CUA: Pfeile, Pos1/Ende, Bild auf/ab, Strg+Pfeil wortweise,
 * Umschalt markiert, Umschalt+Entf/Strg+Einfg/Umschalt+Einfg und Strg+X/C/V,
 * Alt+Ruecktaste bzw. Strg+Z macht rueckgaengig (eine Stufe).
 * Zwischenablage: CF_TEXT ueber die Ablage des Kernels (DosClipPut/Get),
 * damit Text zwischen GUI, Konsole und EDIT wandert (ANSI <-> OEM).
 */
#include "gui.h"

#define NED     128         /* PageMaker-Steuerpalette braucht > 16 */
#define NLINE   16000
struct ed {
    HWND  h;
    WORD  ds, ht, own;          /* Halde: Segment, Handle, eigenes Segment */
    WORD  len, lim;
    WORD  sa, sc;               /* Anker, Schreibmarke                    */
    WORD  top, left;            /* erste Zeile, erste Spalte (Zeichen)    */
    WORD  nl, lseg, maxw;       /* Zeilen, Segment mit Anfaengen          */
    WORD  useg, ulen, uc;       /* Rueckgaengig: Kopie, Laenge, Marke     */
    BYTE  ml, wrap, ro, mod, drag, ucan, utyp, pwc;
    WORD  xgoal;
    WORD  pln, ptop;            /* Zeile der Schreibmarke, erste Zeile beim Zeichnen */
    BYTE  pfl;                  /* PF_*: Stand des letzten Bildes          */
    BYTE  prop;                 /* Dialogschrift: proportional (Punkte)    */
    BYTE  lh;                   /* Zeilenhoehe (Schrift)                   */
    HGDIOBJ fnt;                /* WM_SETFONT (0 = eingebaute Schrift)     */
    short il, it, ir, ib;       /* EM_SETRECT: Raender innerhalb des Feldes */
};
#define PF_DIRTY 1              /* Text geaendert: alles neu               */
#define PF_SEL   2              /* Markierung war zu sehen                 */
static WORD ed_sel;            /* Tabelle fern (DGROUP knapp), seg_new */
#define EDT ((struct ed FAR *)MKFP(ed_sel, 0))

#define ES_CENTER       0x0001
#define ES_MULTILINE    0x0004
#define ES_COMBOBOX     0x0200  /* intern: Feld eines Kombinationsfelds */
#define ES_AUTOHSCROLL  0x0080
#define ES_PASSWORD     0x0020
#define ES_READONLY     0x0800
#define ES_UPPERCASE    0x0008
#define ES_LOWERCASE    0x0010
WORD API AnsiUpperBuff(LPSTR s, WORD n);       /* user2.c */
WORD API AnsiLowerBuff(LPSTR s, WORD n);
#define WS_HSCROLL      0x00100000UL
#define WS_VSCROLL      0x00200000UL

#define WM_CREATE       0x0001
#define WM_DESTROY      0x0002
#define WM_SIZE         0x0005
#define WM_SETFOCUS     0x0007
#define WM_KILLFOCUS    0x0008
#define WM_ENABLE       0x000A
#define WM_SETTEXT      0x000C
#define WM_GETTEXT      0x000D
#define WM_GETTEXTLENGTH 0x000E
#define WM_PAINT        0x000F
#define WM_ERASEBKGND   0x0014
#define WM_SETFONT      0x0030
#define WM_GETFONT      0x0031
#define WM_GETDLGCODE   0x0087
#define WM_KEYDOWN      0x0100
#define WM_CHAR         0x0102
#define WM_SYSCHAR      0x0106
#define WM_COMMAND      0x0111
#define WM_HSCROLL      0x0114
#define WM_VSCROLL      0x0115
#define WM_MOUSEMOVE    0x0200
#define WM_LBUTTONDOWN  0x0201
#define WM_LBUTTONUP    0x0202
#define WM_LBUTTONDBLCLK 0x0203
#define WM_CUT          0x0300
#define WM_COPY         0x0301
#define WM_PASTE        0x0302
#define WM_CLEAR        0x0303
#define WM_UNDO         0x0304

#define EN_SETFOCUS     0x0100
#define EN_KILLFOCUS    0x0200
#define EN_CHANGE       0x0300
#define EN_UPDATE       0x0400
#define EN_ERRSPACE     0x0500
#define EN_MAXTEXT      0x0501
#define EN_HSCROLL      0x0601
#define EN_VSCROLL      0x0602

HWND API SetFocus(HWND h);
HWND API GetFocus(void);
HWND API SetCapture(HWND h);
BOOL API PatBlt(HDC h, short x, short y, short w, short hh, DWORD rop);
BOOL API IsWindowVisible(HWND h);
HDC  API GetDC(HWND h);
short API ReleaseDC(HWND h, HDC dc);
void API ReleaseCapture(void);
short API GetKeyState(short vk);
short API SetScrollPos(HWND h, short bar, short pos, BOOL redraw);
void sb_setrange(HWND h, short bar, short lo, short hi, BOOL redraw);
void API GetClientRect(HWND h, LPRECT r);

static struct ed FAR *eptr(HWND h)
{
    short i;
    if (!ed_sel)
        return 0;
    for (i = 0; i < NED; i++)
        if (EDT[i].h == h)
            return &EDT[i];
    return 0;
}

#define T(e)    ((char FAR *)MKFP((e)->ds, lh_ptr((e)->ds, (e)->ht)))
#define LS(e)   ((WORD FAR *)MKFP((e)->lseg, 0))

static void fmove(char FAR *d, const char FAR *s, WORD n)
{
    if (d < s || d >= s + n) {
        while (n--) *d++ = *s++;
    } else {
        d += n; s += n;
        while (n--) *--d = *--s;
    }
}

static void notify(struct ed FAR *e, WORD code)
{
    struct wnd FAR *w = wptr(e->h);
    if (w && w->parent)
        send_msg(w->parent, WM_COMMAND, w->id, MAKELONG(e->h, code));
}

/* sichtbare Zeilen/Spalten des Rechtecks */
static short rows(struct ed FAR *e)
{
    struct wnd FAR *w = wptr(e->h);
    short r = w ? (w->cr.bottom - w->cr.top - 2 - e->it - e->ib) / e->lh : 1;
    return r < 1 ? 1 : r;
}
static short cols(struct ed FAR *e)
{
    struct wnd FAR *w = wptr(e->h);
    short c = w ? (w->cr.right - w->cr.left - 4 - e->il - e->ir) / FONT_W : 1;
    return c < 1 ? 1 : c;
}

/* ---- proportionale Felder (in Dialogen, wie die Dialogschrift von
   Windows): e->left zaehlt dann Zeichen ab Zeilenanfang, Lage in Punkten */
static char pch[2];
static short chw(struct ed FAR *e, char c)          /* Breite eines Zeichens */
{
    if (!e->prop)
        return FONT_W;
    if (e->pwc) c = (char)e->pwc;
    if (c == '\t') c = ' ';
    pch[0] = c;
    return (short)gfx_ftextw(e->fnt, pch, 1);
}
static short xw(struct ed FAR *e, WORD a, WORD b)    /* Breite T[a..b)       */
{
    char FAR *t = T(e);
    short x = 0;
    for (; a < b; a++)
        x += t[a] == '\t' ? 4 * chw(e, ' ') : chw(e, t[a]);
    return x;
}
/* Innenrand: ohne WS_BORDER keiner (wie Windows - die Datumsfelder der
   Systemsteuerung sind genau zwei Ziffern breit) */
static short pm(struct wnd FAR *w) { return (w->style & 0x00800000UL) ? w->b3 ? 1 : 2 : 0; }
static short tw(struct ed FAR *e)                    /* Breite des Textbereichs */
{
    struct wnd FAR *w = wptr(e->h);
    return w ? w->cr.right - w->cr.left - 2 * pm(w) - e->il - e->ir : 0;
}

/* Versatz fuer ES_CENTER/ES_RIGHT (nur proportional, Text passt) */
static WORD line_end(struct ed FAR *e, WORD k);
static short pal(struct ed FAR *e, struct wnd FAR *w, WORD ln)
{
    WORD i = LS(e)[ln] + (e->wrap ? 0 : e->left), en = line_end(e, ln);
    short full, room = tw(e);
    if (!(w->style & 3) || en < i)
        return 0;
    full = xw(e, i, en);
    if (full >= room)
        return 0;
    return (w->style & 3) == 1 ? (room - full) / 2 : room - full;
}

/* Zeilenanfaenge (harte Umbrueche CR LF bzw. LF, weiche bei Umbruch) */
static void recalc(struct ed FAR *e)
{
    char FAR *t = T(e);
    WORD FAR *ls = LS(e);
    WORD i = 0, n = 1, col = 0, st = 0, sp = 0xFFFF, vc = cols(e), mw = 0;
    short px = 0, pw = tw(e);
    e->pfl |= PF_DIRTY;
    ls[0] = 0;
    if (!e->ml) {
        e->nl = 1;
        e->maxw = e->len;
        return;
    }
    while (i < e->len && n < NLINE) {
        char c = t[i];
        if (c == '\r' && i + 1 < e->len && t[i + 1] == '\n') {
            if (col > mw) mw = col;
            i += 2; ls[n++] = i; st = i; col = 0; px = 0; sp = 0xFFFF;
            continue;
        }
        if (c == '\n') {
            if (col > mw) mw = col;
            i++; ls[n++] = i; st = i; col = 0; px = 0; sp = 0xFFFF;
            continue;
        }
        if (e->wrap && (e->prop ? col && px + chw(e, c) > pw : col >= vc)) {
            WORD b = (sp != 0xFFFF && sp > st) ? sp : i;
            ls[n++] = b;
            st = b;
            col = 0;
            px = 0;
            sp = 0xFFFF;
            i = b;
            continue;
        }
        if (c == ' ')
            sp = i + 1;
        col = c == '\t' ? (col + 8) & ~7u : col + 1;
        if (e->prop)
            px += c == '\t' ? 4 * chw(e, ' ') : chw(e, c);
        i++;
    }
    if (col > mw) mw = col;
    e->nl = n;
    e->maxw = mw;
}

static WORD line_of(struct ed FAR *e, WORD pos)
{
    WORD FAR *ls = LS(e);
    WORD lo = 0, hi = e->nl - 1, m;
    while (lo < hi) {
        m = (lo + hi + 1) / 2;
        if (ls[m] <= pos) lo = m; else hi = m - 1;
    }
    return lo;
}
static WORD line_end(struct ed FAR *e, WORD k)       /* ohne CR LF            */
{
    char FAR *t = T(e);
    WORD x = k + 1 < e->nl ? LS(e)[k + 1] : e->len;
    if (x > LS(e)[k] && t[x - 1] == '\n') x--;
    if (x > LS(e)[k] && t[x - 1] == '\r') x--;
    return x;
}
static WORD col_of(struct ed FAR *e, WORD k, WORD pos)
{
    char FAR *t = T(e);
    WORD i, c = 0;
    for (i = LS(e)[k]; i < pos; i++)
        c = t[i] == '\t' ? (c + 8) & ~7u : c + 1;
    return c;
}
static WORD pos_at(struct ed FAR *e, WORD k, WORD col)
{
    char FAR *t = T(e);
    WORD i = LS(e)[k], en = line_end(e, k), c = 0, nc;
    for (; i < en; i++) {
        nc = t[i] == '\t' ? (c + 8) & ~7u : c + 1;
        if (nc > col) {
            if (col - c > nc - col) i++;
            break;
        }
        c = nc;
    }
    return i;
}

static void sbars(struct ed FAR *e)
{
    struct wnd FAR *w = wptr(e->h);
    if (!w)
        return;
    if (w->style & WS_VSCROLL) {
        sb_setrange(e->h, 1, 0, e->nl > 1 ? e->nl - 1 : 0, 0);
        SetScrollPos(e->h, 1, e->top, 1);
    }
    if (w->style & WS_HSCROLL) {
        sb_setrange(e->h, 0, 0, e->maxw > 0 ? e->maxw : 0, 0);
        SetScrollPos(e->h, 0, e->left, 1);
    }
}

static void redraw(struct ed FAR *e)
{
    struct wnd FAR *w = wptr(e->h);
    if (w)
        InvalidateRect(e->h, 0, 0);
}

/* Textbereich (Client-Koordinaten): ganze Zeilen, ohne den Rest unten;
   txt: nur die Zeichenspalten (zum waagerechten Verschieben) */
static void rows_rect(struct ed FAR *e, RECT *r, short k0, short k1, int txt)
{
    struct wnd FAR *w = wptr(e->h);
    r->left = txt ? 2 + e->il : 0;
    r->top = 1 + e->it + k0 * e->lh;
    r->right = txt ? 2 + e->il + cols(e) * FONT_W : w ? w->cr.right - w->cr.left : 0;
    r->bottom = 1 + e->it + k1 * e->lh;
}

/* Nach Rollen (e->ptop -> e->top bzw. ol -> e->left, eines von beiden)
   oder Bewegen der Schreibmarke: nur was sich geaendert hat neu - Bits
   verschieben (win_scroll), dazu die Zeilen der alten und neuen
   Schreibmarke. Text geaendert oder Markierung zu sehen: alles neu. */
static void update(struct ed FAR *e, WORD ol, int caret)
{
    struct wnd FAR *w = wptr(e->h);
    static RECT r;                      /* -zu: nicht auf dem Stapel     */
    short dt = (short)(e->top - e->ptop), rr = rows(e), k;
    short dc = (short)(ol - e->left), cc = cols(e);
    if (!w || !e->ml || e->prop || (e->pfl & (PF_DIRTY | PF_SEL)) || (dt && dc) ||
        (caret && e->sa != e->sc) || w->need_paint || dt >= rr || -dt >= rr ||
        dc >= cc || -dc >= cc) {
        redraw(e);
        return;
    }
    if (dt || dc) {
        rows_rect(e, &r, 0, rr, dc != 0);
        if (!win_scroll(e->h, dc * FONT_W, -dt * e->lh, (const RECT FAR *)&r, 0, 0)) {
            redraw(e);
            return;
        }
    }
    if (caret) {                        /* alte und neue Schreibmarke    */
        k = (short)(e->pln - e->top);
        if (k >= 0 && k < rr) {
            rows_rect(e, &r, k, k + 1, 0);
            InvalidateRect(e->h, (const RECT FAR *)&r, 0);
        }
        k = (short)(line_of(e, e->sc) - e->top);
        if (k >= 0 && k < rr) {
            rows_rect(e, &r, k, k + 1, 0);
            InvalidateRect(e->h, (const RECT FAR *)&r, 0);
        }
    }
}

/* Eingabefokus gewechselt: ohne Markierung aendert sich nur die Zeile mit
   der Schreibmarke - NOTEPAD zeichnete beim Start sein Feld zweimal */
static void focus_draw(struct ed FAR *e)
{
    struct wnd FAR *w = wptr(e->h);
    static RECT r;                      /* -zu: nicht auf dem Stapel     */
    short k;
    if (!w || !e->ml || e->sa != e->sc || (e->pfl & (PF_DIRTY | PF_SEL))) {
        redraw(e);
        return;
    }
    k = (short)(line_of(e, e->sc) - e->top);
    if (k >= 0 && k <= (short)rows(e)) {
        rows_rect(e, &r, k, k + 1, 0);
        InvalidateRect(e->h, (const RECT FAR *)&r, 0);
    }
}

/* Schreibmarke der EDIT-Felder: umgekehrt gezeichnet (Windows ebenso),
   ed_vis = gerade zu sehen; edit_blink kehrt nur das kleine Rechteck um.
   Bewegen und Tippen zeigen sie immer (die Zeile wird dann neu gemalt) */
static HWND __far ed_ch;                /* Feld mit der Marke, 0 = keins  */
static RECT __far ed_cr;                /* Client-Koordinaten             */
static BYTE __far ed_vis = 1;
static void ed_mark(HDC dc, struct wnd FAR *w, HWND h, short x, short y, short cy)
{
    x -= w->cr.left;
    y -= w->cr.top;
    ed_ch = h;
    ed_cr.left = x; ed_cr.top = y; ed_cr.right = x + 2; ed_cr.bottom = y + cy;
    if (ed_vis)
        PatBlt(dc, x, y, 2, cy, 0x00550009UL);  /* DSTINVERT              */
}
void edit_blink(void)
{
    struct wnd FAR *w = ed_ch ? wptr(ed_ch) : 0;
    HDC dc;
    if (!w || w->need_paint || !IsWindowVisible(ed_ch))
        return;
    if ((dc = GetDC(ed_ch)) == 0)
        return;
    PatBlt(dc, ed_cr.left, ed_cr.top, 2, ed_cr.bottom - ed_cr.top, 0x00550009UL);
    ReleaseDC(ed_ch, dc);
    ed_vis ^= 1;
}

static void show_caret(struct ed FAR *e)
{
    WORD k = line_of(e, e->sc), c = col_of(e, k, e->sc);
    short r = rows(e), cc = cols(e);
    WORD ot = e->top, ol = e->left;
    /* ohne Flaeche (Hauptfenster als Symbol, das Feld auf 0 x 0 gesetzt)
       nicht rollen: sonst stand der Text nach dem Wiederherstellen links
       und oben ausserhalb (Notepad: Fokus beim Anklicken des Symbols) */
    {
        struct wnd FAR *w = wptr(e->h);
        if (w && (w->cr.right <= w->cr.left || w->cr.bottom <= w->cr.top)) {
            sbars(e);
            return;
        }
    }
    if (e->ml) {
        if (k < e->top) e->top = k;
        if (k >= e->top + r) e->top = k - r + 1;
    }
    if (e->prop && !e->wrap) {                  /* Zeichen ab Zeilenanfang */
        WORD ls0 = LS(e)[k], p = e->sc - ls0;
        if (p < e->left) e->left = p > 4 ? p - 4 : 0;
        while (e->left < p && xw(e, ls0 + e->left, e->sc) > tw(e))
            e->left++;
    } else if (!e->wrap) {
        if (c < e->left) e->left = c > 8 ? c - 8 : 0;
        if (c >= e->left + cc) e->left = c - cc + (e->ml ? 8 : 1);
    } else
        e->left = 0;
    if (ot != e->top) notify(e, EN_VSCROLL);
    if (ol != e->left) notify(e, EN_HSCROLL);
    sbars(e);
    update(e, ol, 1);
}

/* Rueckgaengig: ganze Kopie vor einer Aenderungsfolge */
/* ES_UPPERCASE/ES_LOWERCASE: neuer Text wird umgewandelt (3.1, R_CTL) */
static void fold(struct ed FAR *e, char FAR *t, WORD n)
{
    struct wnd FAR *w = wptr(e->h);
    if (!w || !n) return;
    if (w->style & ES_UPPERCASE) AnsiUpperBuff(t, n);
    else if (w->style & ES_LOWERCASE) AnsiLowerBuff(t, n);
}

static void snap(struct ed FAR *e)
{
    if (e->useg) {
        seg_del(e->useg);
        e->useg = 0;
    }
    e->useg = seg_new(e->len ? e->len : 1);
    if (!e->useg) {
        e->ucan = 0;
        return;
    }
    fmemcpy(MKFP(e->useg, 0), T(e), e->len);
    e->ulen = e->len;
    e->uc = e->sc;
    e->ucan = 1;
}

#define NVIS 80                         /* hoechstens sichtbare Zeilen   */
static WORD __far ed_ols[NVIS];
static BYTE ed_quiet, ed_full;          /* Einfuegen in Stuecken: Meldungen
                                           erst am Ende; Grenze erreicht  */
/* a..b durch s[0..n) ersetzen; -> 0 ok */
static int repl(struct ed FAR *e, WORD a, WORD b, const char FAR *s, WORD n, int typing)
{
    WORD need, nh, lim = e->lim && e->lim < 0xFE00u ? e->lim : 0xFE00u, ln, onl = 0, k;
    char FAR *t;
    if (a > b) { WORD x = a; a = b; b = x; }
    if (b > e->len) b = e->len;
    /* Loeschen geht auch, wenn mehr Text drinsteht als EM_LIMITTEXT erlaubt */
    if (n && (long)e->len - (b - a) + n > (long)lim) {
        ed_full = 1;
        notify(e, EN_MAXTEXT);
        ln = e->len - (b - a);
        if (ln >= lim)
            return 1;
        n = lim - ln;
    }
    if (!typing || !e->utyp)
        snap(e);
    e->utyp = typing ? 1 : 0;
    need = e->len - (b - a) + n + 1;
    if (need > lh_size(e->ds, e->ht)) {
        nh = lh_realloc(e->ds, e->ht, need + 256);
        if (!nh) {
            notify(e, EN_ERRSPACE);
            return 1;
        }
        e->ht = nh;
    }
    /* Aenderung nur in der Zeile der Schreibmarke? Dann reicht es, diese
       Zeile neu zu zeichnen (vorher bei jedem Zeichen das ganze Feld).
       Vergleich der sichtbaren Zeilenanfaenge vorher/nachher */
    ln = 0xFFFF;
    if (e->ml && !e->prop && !(e->pfl & (PF_DIRTY | PF_SEL)) && rows(e) < NVIS) {
        ln = line_of(e, a);
        onl = e->nl;
        if (ln != e->pln || ln < e->ptop || ln - e->ptop >= rows(e) || line_of(e, b) != ln)
            ln = 0xFFFF;
        else
            for (k = 0; k < NVIS && ln + k < onl; k++)
                ed_ols[k] = LS(e)[ln + k];
    }
    t = T(e);
    fmove(t + a + n, t + b, e->len - b);
    if (n) {
        fmemcpy(t + a, s, n);
        fold(e, t + a, n);
    }
    e->len = e->len - (b - a) + n;
    t[e->len] = 0;
    e->sa = e->sc = a + n;
    e->mod = 1;
    if (ln != 0xFFFF && !e->wrap && n == 1 && a == b && s[0] != '\r' && s[0] != '\n' &&
        s[0] != '\t') {
        for (k = ln + 1; k < onl; k++)  /* ein Zeichen: Anfaenge ruecken */
            LS(e)[k]++;                 /* nur weiter, kein recalc       */
        k = col_of(e, ln, line_end(e, ln));
        if (k > e->maxw)
            e->maxw = k;
    } else {
        recalc(e);
        if (ln != 0xFFFF && e->nl == onl && LS(e)[ln] == ed_ols[0]) {
            for (k = 1; k < NVIS && ln + k < onl; k++)
                if (LS(e)[ln + k] != (WORD)(ed_ols[k] + n - (b - a)))
                    break;
            if (k == NVIS || ln + k >= onl)
                e->pfl &= ~PF_DIRTY;
        }
    }
    if (ed_quiet)
        return 0;
    notify(e, EN_UPDATE);
    show_caret(e);
    notify(e, EN_CHANGE);
    return 0;
}

static void set_text(struct ed FAR *e, LPCSTR s)
{
    WORD n = s ? fstrlen(s) : 0, nh;
    if (n > 0xFE00u)
        n = 0xFE00u;
    nh = lh_realloc(e->ds, e->ht, n + 64);
    if (nh)
        e->ht = nh;
    if (n + 1 > lh_size(e->ds, e->ht))
        n = lh_size(e->ds, e->ht) ? lh_size(e->ds, e->ht) - 1 : 0;
    if (n)
        fmemcpy(T(e), s, n);
    T(e)[n] = 0;
    fold(e, T(e), n);
    e->len = n;
    e->sa = e->sc = 0;
    e->top = e->left = 0;
    e->mod = 0;
    e->ucan = 0;
    e->utyp = 0;
    recalc(e);
    sbars(e);
    redraw(e);
}

/* ---- Zwischenablage (Win16-Seite in clipbd.c) ---- */
static void copy_sel(struct ed FAR *e)
{
    WORD a = e->sa < e->sc ? e->sa : e->sc, b = e->sa < e->sc ? e->sc : e->sa, s, i;
    char FAR *t = T(e);
    if (a == b || e->pwc)
        return;
    s = seg_new(b - a + 1);
    if (!s)
        return;
    for (i = a; i < b; i++)
        ((char FAR *)MKFP(s, 0))[i - a] = ansi2oem(t[i]);
    fapi_call(NKD_CLIPPUT, s, 0, b - a);
    seg_del(s);
}
/* ohne Markierung und im Kennwortfeld geschieht nichts, auch keine
   Meldung (Windows 3.1, R_US2 "Edit") */
static void cut_sel(struct ed FAR *e)
{
    if (e->sa == e->sc || e->pwc)
        return;
    copy_sel(e);
    repl(e, e->sa, e->sc, "", 0, 0);
}
static void paste(struct ed FAR *e)
{
    char FAR *p = clip_text();
    WORD n, i;
    if (!p)
        return;
    n = fstrlen(p);
    if (!e->ml)                                 /* einzeilig: bis Zeilenende */
        for (i = 0; i < n; i++)
            if (p[i] == '\r' || p[i] == '\n') { n = i; break; }
    if (e->ml) {                                /* LF allein -> CR LF        */
        static char tmp[512];
        WORD k = 0;
        BYTE ch = e->sa != e->sc;
        ed_quiet = 1;
        ed_full = 0;
        if (ch)
            repl(e, e->sa, e->sc, "", 0, 0);
        else
            snap(e);
        for (i = 0; i < n; i++) {
            if (p[i] == '\n' && (i == 0 || p[i - 1] != '\r'))
                tmp[k++] = '\r';
            tmp[k++] = p[i];
            if (k >= sizeof(tmp) - 2 || i + 1 == n) {
                e->utyp = 1;
                if (!repl(e, e->sc, e->sc, tmp, k, 1))
                    ch = 1;
                else
                    break;
                if (ed_full)
                    break;
                k = 0;
            }
        }
        e->utyp = 0;
        ed_quiet = 0;
        if (ch) {
            notify(e, EN_UPDATE);
            show_caret(e);
            notify(e, EN_CHANGE);
        }
        return;
    }
    repl(e, e->sa, e->sc, p, n, 0);
}

static void undo(struct ed FAR *e)
{
    WORD s, l, c;
    if (!e->ucan || !e->useg)
        return;
    s = e->useg; l = e->ulen; c = e->uc;
    e->useg = 0;
    e->utyp = 0;
    snap(e);                                    /* Rueckgaengig des Rueckgaengig */
    if (lh_size(e->ds, e->ht) < l + 1) {
        WORD nh = lh_realloc(e->ds, e->ht, l + 64);
        if (!nh) { seg_del(s); return; }
        e->ht = nh;
    }
    fmemcpy(T(e), MKFP(s, 0), l);
    T(e)[l] = 0;
    e->len = l;
    seg_del(s);
    e->sa = e->sc = c > l ? l : c;
    e->mod = 1;
    recalc(e);
    notify(e, EN_UPDATE);
    show_caret(e);
    notify(e, EN_CHANGE);
}

/* ---- Zeichnen ---- */
static void ed_run(HDC dc, short x0, short y, short lh, const char FAR *lb,
                   WORD a, WORD b, BYTE sel, BYTE fg)
{
    if (a >= b)
        return;
    if (sel)
        dc_rawfill(dc, x0 + a * FONT_W, y, x0 + b * FONT_W, y + lh, sysc(13));
    dc_rawtext(dc, x0 + a * FONT_W, y, lb + a, b - a, sel ? sysc(14) : fg);
}
static HWND er_done;                    /* Grund eben gefuellt (WM_ERASEBKGND) */
static void paint(struct ed FAR *e, struct wnd FAR *w, WORD wp)
{
    /* nicht static: BeginPaint und WM_CTLCOLOR koennen an andere Tasks
       abgeben. Zeichnete dabei ein Textfeld eines anderen Programms, gab
       dieses hier danach dessen DC frei und der eigene blieb belegt - nach
       etwa zehn offenen Notizen waren alle 64 DCs weg, und auf dem
       Bildschirm kam nichts mehr an (26.12.2026) */
    struct { HDC hdc; BOOL er; RECT rc; BOOL r, i; BYTE x[16]; } ps;
    HDC dc = (er_done = 0, ctl_bp(e->h, wp, (void FAR *)&ps));
    char FAR *t = T(e);
    short r = rows(e), x0 = w->cr.left + 2 + e->il, y0 = w->cr.top + 1 + e->it, k;
    WORD a = e->sa < e->sc ? e->sa : e->sc, b = e->sa < e->sc ? e->sc : e->sa;
    int foc = GetFocus() == e->h, nohide = (w->style & 0x0100) != 0;  /* ES_NOHIDESEL */
    BYTE fg;
    RECT cr;
    int filled = er_done == e->h;
    static char __far lb[SCR_WMAX / FONT_W];    /* vorher 96 Spalten: rechts
                                           davon fehlte Text (ab 800x600) */
    if (!e->ml)
        y0 = w->cr.top + (w->cr.bottom - w->cr.top - e->lh) / 2;
    /* wie Windows 3.1 (R_CTL USER.Ctl.Farbe): Grund und Textfarbe ueber
       WM_CTLCOLOR (CTLCOLOR_EDIT) vom Elternteil, auch abgeschaltet weiss */
    fg = w->enabled ? 0 : 8;
    GetClientRect(e->h, &cr);
    /* hat BeginPaint den Grund eben gefuellt, nur noch die Farben holen -
       NOTEPAD fuellte sein ganzes Feld zweimal */
    if (!ctl_color(e->h, dc, 1, filled ? 0 : (const RECT FAR *)&cr, &fg) &&
        !filled)
        dc_rawfill(dc, w->cr.left, w->cr.top, w->cr.right, w->cr.bottom, 15);
    for (k = 0; k < r && e->top + k < e->nl; k++) {
        WORD ln = e->top + k, i = LS(e)[ln], en = line_end(e, ln), c = 0, n = 0, cc = cols(e);
        WORD n0 = 0;                    /* Anfang des laufenden Stuecks  */
        BYTE osel = 0;
        short y = y0 + k * e->lh;
        if (y + e->lh <= w->cr.top + ps.rc.top || y >= w->cr.top + ps.rc.bottom)
            continue;                   /* Zeile nicht im neuen Bereich  */
        if (e->prop) {                  /* proportional, in Punkten      */
            short x = w->cr.left + e->il + pm(w) + pal(e, w, ln), xe = w->cr.right - e->ir - pm(w);
            if (!e->wrap) i += e->left;
            for (; i < en && x < xe; i++) {
                char ch = e->pwc ? (char)e->pwc : t[i];
                short cw = ch == '\t' ? 4 * chw(e, ' ') : chw(e, ch);
                BYTE sel = (foc || nohide) && i >= a && i < b;
                if (sel)
                    dc_rawfill(dc, x, y, x + cw, y + e->lh, sysc(13));
                if (ch != '\t') {
                    lb[0] = ch;
                    dc_ftext(dc, e->fnt, x, y, lb, 1, sel ? sysc(14) : fg);
                }
                x += cw;
            }
            if ((foc || nohide) && a < b && en < (ln + 1 < e->nl ? LS(e)[ln + 1] : e->len) &&
                en >= a && en < b && x < xe)
                dc_rawfill(dc, x, y, x + 4, y + e->lh, sysc(13));
            continue;
        }
        /* in Spalten aufloesen, ab e->left */
        while (i < en && c < e->left + cc) {
            char ch = e->pwc ? (char)e->pwc : t[i];
            WORD nc = ch == '\t' && !e->pwc ? (c + 8) & ~7u : c + 1;
            for (; c < nc; c++) {
                if (c >= e->left && n < sizeof(lb)) {
                    BYTE sel = (foc || nohide) && i >= a && i < b;
                    if (sel != osel) {  /* Text am Stueck, nur an der    */
                        ed_run(dc, x0, y, e->lh, lb, n0, n, osel, fg);
                        n0 = n;         /* Markierung getrennt           */
                        osel = sel;
                    }
                    lb[n] = ch == '\t' ? ' ' : ch;
                    n++;
                }
                if (ch != '\t') { c++; break; }
            }
            if (ch == '\t') c = nc;
            i++;
        }
        ed_run(dc, x0, y, e->lh, lb, n0, n, osel, fg);
        /* Markierung ueber das Zeilenende (CR LF) */
        if ((foc || nohide) && a < b && en < (ln + 1 < e->nl ? LS(e)[ln + 1] : e->len) &&
            en >= a && en < b && n < cc)
            dc_rawfill(dc, x0 + n * FONT_W, y, x0 + n * FONT_W + 4, y + e->lh, sysc(13));
    }
    if (ed_ch == e->h)
        ed_ch = 0;
    if (foc && e->prop) {                       /* Schreibmarke (Punkte) */
        WORD ln = line_of(e, e->sc), s0 = LS(e)[ln] + (e->wrap ? 0 : e->left);
        short cy = ln - e->top, cx;
        if (cy >= 0 && cy < r && e->sc >= s0) {
            cx = w->cr.left + e->il + pm(w) + pal(e, w, ln) + xw(e, s0, e->sc);
            if (cx > w->cr.right - 2)
                cx = w->cr.right - 2;           /* Marke am Ende sichtbar */
            if (cx >= w->cr.left)
                ed_mark(dc, w, e->h, cx, y0 + cy * e->lh, e->lh);
        }
    } else if (foc) {                           /* Schreibmarke          */
        WORD ln = line_of(e, e->sc);
        short cx = col_of(e, ln, e->sc) - e->left, cy = ln - e->top;
        if (cy >= 0 && cy < r && cx >= 0 && cx <= cols(e))
            ed_mark(dc, w, e->h, x0 + cx * FONT_W, y0 + cy * e->lh, e->lh);
    }
    e->pln = line_of(e, e->sc);
    e->ptop = e->top;
    e->pfl = (BYTE)((foc || nohide) && a < b ? PF_SEL : 0);
    ctl_ep(e->h, wp, (void FAR *)&ps);
}

static WORD hit(struct ed FAR *e, struct wnd FAR *w, short x, short y)
{
    short k = e->ml ? (y - e->it) / e->lh : 0, c = ((x -= e->il) - 2 + FONT_W / 2) / FONT_W;
    WORD ln;
    if (k < 0) k = 0;
    if (c < 0) c = 0;
    ln = e->top + k;
    if (ln >= e->nl) ln = e->nl - 1;
    if (e->prop) {                              /* Punkte ablaufen       */
        char FAR *t = T(e);
        WORD i = LS(e)[ln] + (e->wrap ? 0 : e->left), en = line_end(e, ln);
        short px = pm(w) + pal(e, w, ln), cw;
        for (; i < en; i++) {
            cw = t[i] == '\t' ? 4 * chw(e, ' ') : chw(e, t[i]);
            if (x < px + cw / 2)
                break;
            px += cw;
        }
        return i;
    }
    (void)w;
    return pos_at(e, ln, e->left + c);
}

static int is_wc(char c) { return c != ' ' && c != '\t' && c != '\r' && c != '\n'; }

static void move_to(struct ed FAR *e, WORD p, int ext)
{
    e->sc = p;
    if (!ext)
        e->sa = p;
    e->utyp = 0;
    show_caret(e);
}

static void key(struct ed FAR *e, WORD vk)
{
    int sh = GetKeyState(0x10) < 0, ct = GetKeyState(0x11) < 0;
    WORD k = line_of(e, e->sc), p = e->sc;
    char FAR *t = T(e);
    short r = rows(e);
    if (vk != 0x26 && vk != 0x28 && vk != 0x21 && vk != 0x22)
        e->xgoal = 0xFFFF;
    switch (vk) {
    case 0x25:                                  /* links                 */
        if (!sh && e->sa != e->sc) { move_to(e, e->sa < e->sc ? e->sa : e->sc, 0); return; }
        if (p) {
            p--;
            if (p && t[p] == '\n' && t[p - 1] == '\r') p--;
            if (ct) {
                while (p && !is_wc(t[p])) p--;
                while (p && is_wc(t[p - 1])) p--;
            }
        }
        move_to(e, p, sh);
        return;
    case 0x27:                                  /* rechts                */
        if (!sh && e->sa != e->sc) { move_to(e, e->sa > e->sc ? e->sa : e->sc, 0); return; }
        if (p < e->len) {
            if (t[p] == '\r' && t[p + 1] == '\n') p += 2; else p++;
            if (ct) {
                while (p < e->len && is_wc(t[p])) p++;
                while (p < e->len && !is_wc(t[p])) p++;
            }
        }
        move_to(e, p, sh);
        return;
    case 0x26: case 0x28: case 0x21: case 0x22: {   /* hoch/runter/Bild  */
        short d = vk == 0x26 ? -1 : vk == 0x28 ? 1 : vk == 0x21 ? -(r - 1) : r - 1;
        long nk = (long)k + d;
        if (!e->ml) return;
        if (e->xgoal == 0xFFFF) e->xgoal = col_of(e, k, p);
        if (nk < 0) nk = 0;
        if (nk >= (long)e->nl) nk = e->nl - 1;
        if (vk == 0x21 || vk == 0x22) {
            long nt = (long)e->top + d;
            if (nt < 0) nt = 0;
            if (nt > (long)e->nl - 1) nt = e->nl - 1;
            e->top = (WORD)nt;
        }
        move_to(e, pos_at(e, (WORD)nk, e->xgoal), sh);
        return;
    }
    case 0x24:                                  /* Pos1                  */
        move_to(e, ct ? 0 : LS(e)[k], sh);
        return;
    case 0x23:                                  /* Ende                  */
        move_to(e, ct ? e->len : line_end(e, k), sh);
        return;
    case 0x2E:                                  /* Entf                  */
        if (e->ro) return;
        if (sh) { cut_sel(e); return; }
        if (e->sa != e->sc) { repl(e, e->sa, e->sc, "", 0, 0); return; }
        if (p < e->len)
            repl(e, p, p + ((t[p] == '\r' && t[p + 1] == '\n') ? 2 : 1), "", 0, 0);
        return;
    case 0x2D:                                  /* Einfg                 */
        if (ct) copy_sel(e);
        else if (sh && !e->ro) paste(e);
        return;
    }
}

static void chr(struct ed FAR *e, BYTE c)
{
    char FAR *t = T(e);
    WORD p = e->sc;
    if (c == 3) { copy_sel(e); return; }        /* Strg+C               */
    if (e->ro) { MessageBeep_c(); return; }
    if (c == 0x18) { cut_sel(e); return; }
    if (c == 0x16) { paste(e); return; }
    if (c == 0x1A) { undo(e); return; }
    if (c == 8) {
        if (e->sa != e->sc) { repl(e, e->sa, e->sc, "", 0, 0); return; }
        if (!p) return;
        repl(e, p - ((p >= 2 && t[p - 2] == '\r' && t[p - 1] == '\n') ? 2 : 1), p, "", 0, 0);
        return;
    }
    if (c == '\r' || c == '\n') {              /* Strg+Enter: ebenso     */
        if (e->ml) repl(e, e->sa, e->sc, "\r\n", 2, 0);
        return;
    }
    if (c == '\t' && !e->ml)
        return;
    if (c < ' ' && c != '\t')
        return;
    {
        static char b[1];
        b[0] = c;
        repl(e, e->sa, e->sc, b, 1, e->sa == e->sc);
    }
}

LONG WPROC edit_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    struct ed FAR *e = eptr(h);
    if (!w)
        return 0;
    if (m == WM_CREATE) {
        short i;
        WORD hinst = w->hinst != gui_ds ? w->hinst :    /* GWW_HINSTANCE, */
                     *(WORD FAR *)((BYTE FAR *)lp + 4); /* sonst CreateWindow */
        if (!ed_sel) {
            if (!(ed_sel = seg_new(NED * sizeof(struct ed))))
                return -1;
            fmemset(MKFP(ed_sel, 0), 0, NED * sizeof(struct ed));
        }
        for (i = 0; i < NED && EDT[i].h; i++)
            ;
        if (i == NED) {
            if (w16_trace) glogs("ED voll", "");
            return -1;
        }
        e = &EDT[i];
        fmemset((void FAR *)e, 0, sizeof(*e));
        e->h = h;
        e->lh = FONT_H;
        e->ml = (w->style & ES_MULTILINE) ? 1 : 0;
        {                                       /* in einem Dialog:      */
            struct wnd FAR *p = w;                  /* Dialogschrift         */
            short d;
            for (d = 0; d < 4 && p && (p->style & 0x40000000UL); d++) {
                p = wptr(p->parent);
                if (p && p->cls == 6) {         /* cl[5] = #32770        */
                    e->prop = 1;
                    break;
                }
            }
        }
        e->wrap = e->ml && !(w->style & (WS_HSCROLL | ES_AUTOHSCROLL));
        e->ro = (w->style & ES_READONLY) ? 1 : 0;
        e->pwc = (w->style & ES_PASSWORD) && !e->ml ? '*' : 0;
        e->lim = e->ml ? 0 : 0x7FFF;
        e->xgoal = 0xFFFF;
        e->lseg = seg_new(e->ml ? NLINE * 2 : 16);
        if (task_of_inst(hinst) >= 0 && *(WORD FAR *)MKFP(hinst, 6))
            e->ds = hinst;                      /* Win32: keine Halde    */
        else {
            e->own = seg_new(1024);
            e->ds = e->own;
            if (!e->own || !lh_init(e->own, 16, 1022)) {
                if (e->own) seg_del(e->own);
                if (e->lseg) seg_del(e->lseg);
                e->h = 0;
                return -1;
            }
        }
        e->ht = lh_hnew(e->ds, 64, 1);
        if (!e->ht || !e->lseg) {
            if (w16_trace) {
                glogn("ED-Platz ", e->ds);
                glogn(" i ", hinst);
                lh_dump(e->ds);
            }
            if (e->own) seg_del(e->own);
            if (e->lseg) seg_del(e->lseg);
            e->h = 0;
            return -1;
        }
        e->len = 0;
        recalc(e);
        if (*w_text(w)) {
            set_text(e, w_text(w));
            /* wie Windows 3.1 (R_MSG "Kinder"): Feld mit Text meldet
               beim Anlegen EN_UPDATE/EN_CHANGE */
            if (!(w->style & (ES_MULTILINE | ES_COMBOBOX))) {
                notify(e, EN_UPDATE);
                notify(e, EN_CHANGE);
            }
        }
        return 0;
    }
    if (!e)
        return DefWindowProc(h, m, wp, lp);
    switch (m) {
    case WM_DESTROY:
        if (ed_ch == h)                 /* Blinken: das Handle wird wieder vergeben */
            ed_ch = 0;
        if (e->ht) lh_free(e->ds, e->ht);
        if (e->own) seg_del(e->own);
        if (e->lseg) seg_del(e->lseg);
        if (e->useg) seg_del(e->useg);
        e->h = 0;
        return 0;
    case WM_SIZE:
        e->il = e->it = e->ir = e->ib = 0;
        recalc(e);
        if (e->sc > e->len) e->sa = e->sc = e->len;
        show_caret(e);
        return 0;
    case WM_ERASEBKGND: {               /* 3.1: Grund mit dem Pinsel des */
        RECT er;                        /* Elternteils (R_CTL)           */
        GetClientRect(h, &er);
        if (ctl_color(h, (HDC)wp, 1, &er, 0))
            er_done = h;
        return 1;
    }
    case WM_PAINT:
        paint(e, w, wp);
        return 0;
    case WM_SETFOCUS:
        focus_draw(e);
        notify(e, EN_SETFOCUS);
        return 0;
    case WM_KILLFOCUS:
        focus_draw(e);
        /* Feld eines Kombinationsfelds: kein EN_KILLFOCUS, sondern die
           interne 041Bh(0,0) an das Kombinationsfeld, das daraufhin die
           Liste schliesst und CBN_KILLFOCUS meldet (Windows 3.1, R_MSG
           "SetFocus.A.vonCombo"); Excel wertet die Folge in seiner
           Unterklasse XLCOMBO aus */
        if (wptr(h)->style & ES_COMBOBOX) {
            if (wptr(h)->parent)
                send_msg(wptr(h)->parent, 0x041B, 0, 0);
        } else
            notify(e, EN_KILLFOCUS);
        return 0;
    case WM_ENABLE:
        redraw(e);
        return 0;
    case WM_SETTEXT:                            /* wie Windows: meldet EN_CHANGE */
        set_text(e, (LPCSTR)lp);
        /* ausser mehrzeilig oder mit ES_COMBOBOX (in Windows 3.1 gemessen,
           R_USER "USER.Edit"; EM_REPLACESEL meldet dort trotzdem). Excel 5
           legt sein Schriftfeld mit ES_COMBOBOX an und fuellt es per
           WM_SETTEXT; bei uns kamen dabei EN_UPDATE/EN_CHANGE und Excel
           meldete der Symbolleiste CBN_EDITUPDATE/-CHANGE, in Windows nicht */
        if (!(wptr(h)->style & (ES_MULTILINE | ES_COMBOBOX))) {
            notify(e, EN_UPDATE);
            notify(e, EN_CHANGE);
        }
        return 1;
    case WM_GETTEXT: {
        WORD n = e->len < wp ? e->len : (wp ? wp - 1 : 0);
        if (!wp) return 0;
        fmemcpy((LPSTR)lp, T(e), n);
        ((LPSTR)lp)[n] = 0;
        return n;
    }
    case WM_GETTEXTLENGTH:
        return e->len;
    case WM_SETFONT:                    /* wie Windows: Schrift des Dialogs */
        e->fnt = wp;                    /* oder des Programms              */
        w->font = wp;
        e->lh = (BYTE)gfx_fh(wp);
        if (wp)
            e->prop = 1;
        recalc(e);
        if (LOWORD(lp))
            InvalidateRect(h, 0, 1);
        return 0;
    case WM_GETFONT:
        return e->fnt;
    case WM_GETDLGCODE:
        /* wie 3.1 (R_DLG): mehrzeilig will alle Tasten, aber Tab, Esc und
           Enter (ohne ES_WANTRETURN) bleiben beim Dialog, wenn er mit der
           Nachricht fragt (lParam = MSG) */
        if (e->ml && lp && ((MSG FAR *)lp)->message == WM_KEYDOWN) {
            WORD k = ((MSG FAR *)lp)->wParam;
            if (k == 0x09 || k == 0x1B || (k == 0x0D && !(w->style & 0x1000)))
                return 0x0001 | 0x0080 | 0x0008;
        }
        return e->ml ? 0x0001 | 0x0080 | 0x0004 | 0x0008 : 0x0001 | 0x0080 | 0x0008;
    case WM_KEYDOWN:
        {                                       /* Feld einer COMBOBOX:   */
            struct wnd FAR *pw = wptr(w->parent);   /* Liste blaettern        */
            if (pw && (w->style & 0x40000000UL) && pw->cls == 9 &&
                (wp == 0x26 || wp == 0x28 || wp == 0x21 || wp == 0x22 || wp == 0x73)) {
                send_msg(w->parent, WM_KEYDOWN, wp, lp);
                return 0;
            }
        }
        key(e, wp);
        return 0;
    case 0x0104:                                /* WM_SYSKEYDOWN: Alt+Pfeil */
        if (wp == 0x26 || wp == 0x28) {         /* klappt die Liste auf    */
            struct wnd FAR *pw = wptr(w->parent);
            if (pw && (w->style & 0x40000000UL) && pw->cls == 9)
                return send_msg(w->parent, m, wp, lp);
        }
        return DefWindowProc(h, m, wp, lp);
    case WM_CHAR:
        chr(e, (BYTE)wp);
        return 0;
    case WM_SYSCHAR:
        if (wp == 8) { undo(e); return 0; }     /* Alt+Ruecktaste        */
        return DefWindowProc(h, m, wp, lp);
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        WORD p = hit(e, w, LOWORD(lp), HIWORD(lp));
        if (GetFocus() != h)
            SetFocus(h);
        if (m == WM_LBUTTONDBLCLK) {
            char FAR *t = T(e);
            WORD a = p, b = p;
            while (a && is_wc(t[a - 1])) a--;
            while (b < e->len && is_wc(t[b])) b++;
            while (b < e->len && t[b] == ' ') b++;      /* 3.1: Leerzeichen mit */
            e->sa = a;
            e->sc = b;
            show_caret(e);
            return 0;
        }
        e->drag = 1;
        SetCapture(h);
        move_to(e, p, GetKeyState(0x10) < 0);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (e->drag && (wp & 1)) {
            short x = LOWORD(lp), y = HIWORD(lp);
            if (y < 0 && e->top) e->top--;
            if (y - e->it >= rows(e) * e->lh && e->top + rows(e) < e->nl) e->top++;
            move_to(e, hit(e, w, x, y), 1);
        }
        return 0;
    case WM_LBUTTONUP:
        if (e->drag) {
            e->drag = 0;
            ReleaseCapture();
        }
        return 0;
    case WM_VSCROLL: {
        long nt = e->top;
        short r = rows(e);
        switch (wp) {
        case 0: nt--; break;
        case 1:
            if (LOWORD(lp) == 1 && nt + r >= (long)e->nl)
                return 0;               /* Mausrad (wheel.c): Ende sichtbar */
            nt++;
            break;
        case 2: nt -= r - 1; break;
        case 3: nt += r - 1; break;
        case 4: case 5: nt = (short)LOWORD(lp); break;
        default: return 0;
        }
        if (nt > (long)e->nl - 1) nt = e->nl - 1;
        if (nt < 0) nt = 0;
        r = (WORD)nt != e->top;
        e->top = (WORD)nt;
        sbars(e);
        update(e, e->left, 0);          /* Marke wandert mit dem Text     */
        if (r)
            notify(e, EN_VSCROLL);
        return 0;
    }
    case WM_HSCROLL: {
        long nl = e->left;
        short c = cols(e);
        switch (wp) {
        case 0: nl--; break;
        case 1: nl++; break;
        case 2: nl -= c / 2; break;
        case 3: nl += c / 2; break;
        case 4: case 5: nl = (short)LOWORD(lp); break;
        default: return 0;
        }
        if (nl > (long)e->maxw) nl = e->maxw;
        if (nl < 0) nl = 0;
        {
            WORD ol = e->left;
            e->left = e->wrap ? 0 : (WORD)nl;
            sbars(e);
            update(e, ol, 0);
            if (ol != e->left)
                notify(e, EN_HSCROLL);
        }
        return 0;
    }
    case 0x007B:                                /* WM_CONTEXTMENU         */
        return edit_menu(h, lp, e->ro) ? 0 : DefWindowProc(h, m, wp, lp);
    case WM_CUT: if (e->ro) copy_sel(e); else cut_sel(e); return 0;
    case WM_COPY: copy_sel(e); return 0;
    case WM_PASTE: if (!e->ro) paste(e); return 0;
    case WM_CLEAR: if (!e->ro && e->sa != e->sc) repl(e, e->sa, e->sc, "", 0, 0); return 0;
    case WM_UNDO: case 0x0417: undo(e); return 1;
    case 0x0400:                                /* EM_GETSEL             */
        return MAKELONG(e->sa < e->sc ? e->sa : e->sc, e->sa < e->sc ? e->sc : e->sa);
    case 0x0401: {                              /* EM_SETSEL             */
        WORD a = LOWORD(lp), b = HIWORD(lp);
        if (a == 0xFFFF)                        /* 3.1: Markierung weg,   */
            a = b = e->sc;                      /* Schreibmarke bleibt    */
        if (a > e->len) a = e->len;
        if (b > e->len) b = e->len;
        if (a == 0 && b == 0xFFFF) b = e->len;
        e->sa = a;
        e->sc = b;
        e->utyp = 0;
        if (wp) redraw(e); else show_caret(e);
        return 1;
    }
    case 0x0402: {                              /* EM_GETRECT            */
        RECT FAR *r = (RECT FAR *)lp;
        GetClientRect(h, r);
        r->left += e->il; r->top += e->it;
        r->right -= e->ir; r->bottom -= e->ib;
        return 0;
    }
    case 0x0403: case 0x0404: {                 /* EM_SETRECT(NP): Textbereich, */
        const RECT FAR *r = (const RECT FAR *)lp;   /* nur mehrzeilig    */
        RECT c;
        if (!e->ml)
            return 0;
        e->il = e->it = e->ir = e->ib = 0;
        GetClientRect(h, &c);
        if (r && r->right > r->left && r->bottom > r->top) {
            e->il = r->left; e->it = r->top;
            e->ir = c.right - r->right; e->ib = c.bottom - r->bottom;
        }
        recalc(e);
        if (m == 0x0403)
            redraw(e);
        return 0;
    }
    case 0x0405:                                /* EM_SCROLL             */
        send_msg(h, WM_VSCROLL, wp, 0);
        return 1;
    case 0x0406: {                              /* EM_LINESCROLL         */
        long nt = (long)e->top + (short)LOWORD(lp), nl = (long)e->left + (short)HIWORD(lp);
        if (nt > (long)e->nl - 1) nt = e->nl - 1;
        if (nt < 0) nt = 0;
        if (nl < 0) nl = 0;
        e->top = (WORD)nt;
        e->left = e->wrap ? 0 : (WORD)nl;
        sbars(e);
        redraw(e);
        return 1;
    }
    case 0x0408: return e->mod;                 /* EM_GETMODIFY          */
    case 0x0409: e->mod = wp ? 1 : 0; return 0; /* EM_SETMODIFY          */
    case 0x040A: return e->nl;                  /* EM_GETLINECOUNT       */
    case 0x040B: {                              /* EM_LINEINDEX          */
        WORD k = wp == 0xFFFF ? line_of(e, e->sc) : wp;
        return k < e->nl ? (LONG)LS(e)[k] : 0xFFFFL;  /* 3.1: WORD -1 */
    }
    case 0x040C:                                /* EM_SETHANDLE          */
        if (e->own) {
            glog("EM_SETHANDLE ohne Programm-Halde");
            return 0;
        }
        e->ht = wp;
        e->len = wp ? fstrlen(T(e)) : 0;
        e->sa = e->sc = 0;
        e->top = e->left = 0;
        e->mod = 0;
        e->ucan = 0;
        recalc(e);
        sbars(e);
        redraw(e);
        return 0;
    case 0x040D:                                /* EM_GETHANDLE          */
        return e->ht;
    case 0x040E:                                /* EM_GETTHUMB           */
        return e->top;
    case 0x0411: {                              /* EM_LINELENGTH         */
        WORD k;
        if (!e->ml)
            return e->len;
        if (wp == 0xFFFF) {             /* nicht markierte Zeichen vor und */
            WORD a = e->sa < e->sc ? e->sa : e->sc;     /* hinter der      */
            WORD b = e->sa < e->sc ? e->sc : e->sa;     /* Markierung      */
            k = line_of(e, b);
            return a - LS(e)[line_of(e, a)] + (line_end(e, k) > b ? line_end(e, k) - b : 0);
        }
        k = line_of(e, wp);
        return line_end(e, k) - LS(e)[k];
    }
    case 0x0412:                                /* EM_REPLACESEL         */
        repl(e, e->sa, e->sc, (LPCSTR)lp, fstrlen((LPCSTR)lp), 0);
        e->ucan = 0;                            /* 3.1: kein Rueckgaengig */
        e->utyp = 0;
        return 0;
    case 0x0414: {                              /* EM_GETLINE            */
        WORD k = e->ml ? wp : 0, n, max = *(WORD FAR *)lp;
        if (k >= e->nl) return 0;
        n = line_end(e, k) - LS(e)[k];
        if (n > max) n = max;
        fmemcpy((LPSTR)lp, T(e) + LS(e)[k], n);
        return n;
    }
    case 0x0415:                                /* EM_LIMITTEXT          */
        e->lim = wp ? wp : (e->ml ? 0 : 0x7FFF);
        return 0;
    case 0x0416: return e->ucan;                /* EM_CANUNDO            */
    case 0x0418: return 0;                      /* EM_FMTLINES           */
    case 0x0419:                                /* EM_LINEFROMCHAR       */
        return line_of(e, wp != 0xFFFF ? wp : e->sa < e->sc ? e->sa : e->sc);
    case 0x041B: return 1;                      /* EM_SETTABSTOPS        */
    case 0x041C: e->pwc = (BYTE)wp; redraw(e); return 0;
    case 0x0422: return e->pwc;                 /* EM_GETPASSWORDCHAR    */
    case 0x041D: e->ucan = 0; return 0;         /* EM_EMPTYUNDOBUFFER    */
    case 0x041E: return e->top;                 /* EM_GETFIRSTVISIBLELINE */
    case 0x041F: e->ro = wp ? 1 : 0; return 1;  /* EM_SETREADONLY        */
    case 0x041A: case 0x0420: return 0;         /* Wortumbruch-Prozedur  */
    }
    return DefWindowProc(h, m, wp, lp);
}
/* Programm hart beendet: Platz und eigene Segmente frei. Die Halde des
   Programms bleibt unberuehrt (kann nach einem Absturz zerstoert sein) und
   geht gleich mit ihm */
void ed_gone(HWND h)
{
    struct ed FAR *e = eptr(h);
    if (!e || !h)
        return;
    if (ed_ch == h)
        ed_ch = 0;
    if (e->own) seg_del(e->own);
    if (e->lseg) seg_del(e->lseg);
    if (e->useg) seg_del(e->useg);
    e->own = e->lseg = e->useg = e->ht = 0;
    e->h = 0;
}
