/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI16W: Fenster fuer fertige Programme der 6.x
 *
 * Diese Programme bringen apps/atgui.c mit und sprechen damit ueber eine Warteschlange
 * und ein gemeinsames Segment mit GUI.EXE (include/guiproto.h). Deren Rolle spielt hier
 * ein zweiter Stapel im selben Prozess: liest das Programm seine Antwort, laeuft der
 * Dienst, bis er eine hat oder eine Fensterprozedur braucht. Er ruft die Bibliothek,
 * mit der auch die Programme der 7.x gebaut sind (gui/), und setzt dabei nur Zahlen,
 * Strukturen und Zeiger um. */
#define GUI_ANSI
#include "../fapi/fapi32.h"
#include "../gui/atgui.h"
#undef DosClipPut
#undef DosClipGet
#include "f16.h"
#include "../../include/guiproto.h"
#include "../prog/run.h"
#include "guinat.h"

extern u16 self;                        /* eigene Prozessnummer (ipc.c) */
#define HQ_SRV      0xFE01
#define HQ_OWN      0xFE02
#define PX          1                   /* Nummer des Vertreters */
#define NMSG        4
#define SRV_STACK   0x20000             /* belegt wird, was gebraucht ist */

struct post { u16 code; u32 data; };
struct box { struct post p[NMSG]; u8 r, n; };
static struct box in, out;              /* zum Dienst, zum Programm */
static u32 sp_srv, sp_cli;
static u16 ssel;                        /* gemeinsames Segment */
static u8 *shm;
static u32 ssp = GN_SAREA;

#define FRM(o)      ((struct gnfr *)(shm + (o)))
typedef u32 __attribute__((aligned(1), may_alias)) odd32;
#define GET4(p)     (*(const odd32 *)(p))
#define PUT4(p, v)  (*(odd32 *)(p) = (v))

static void put(struct box *b, unsigned code, u32 data)
{
    if (b->n < NMSG)
        b->p[(b->r + b->n++) % NMSG] = (struct post){ (u16)code, data };
}
static struct post take(void)           /* naechster Auftrag des Programms */
{
    struct post p;
    while (!in.n)
        f16_switch(&sp_srv, sp_cli);
    p = in.p[in.r];
    in.r = (u8)((in.r + 1) % NMSG);
    in.n--;
    return p;
}

/* Waehrend die Oberflaeche auf Ereignisse wartet, duerfen andere Threads des
 * Programms rufen (gui/core.c) */
void gui_away(int away)
{
    if (away)
        big_unlock();
    else {
        big_lock();
        cur = &thr0;
    }
}

/* --- Strukturen: links die der 6.x, dicht gepackt --- */

static void to_rect(const u8 *p, RECT *r)
{
    const int16_t *s = (const int16_t *)p;
    *r = (RECT){ s[0], s[1], s[2], s[3] };
}
static void put_rect(u8 *p, const RECT *r)
{
    int16_t *s = (int16_t *)p;
    s[0] = (int16_t)r->left, s[1] = (int16_t)r->top;
    s[2] = (int16_t)r->right, s[3] = (int16_t)r->bottom;
}
static void put_msg(u8 *p, const MSG *m, DWORD lp)
{
    u16 *w = (u16 *)p;
    w[0] = (u16)m->hwnd, w[1] = (u16)m->message, w[2] = (u16)m->wParam;
    PUT4(p + 6, lp);
    PUT4(p + 10, m->time);
    w[7] = (u16)m->pt.x, w[8] = (u16)m->pt.y;
}
static void to_msg(const u8 *p, MSG *m)
{
    const u16 *w = (const u16 *)p;
    *m = (MSG){ w[0], w[1], w[2], GET4(p + 6), GET4(p + 10), { (int16_t)w[7], (int16_t)w[8] } };
}
static void to_font(const u8 *p, LOGFONT *f)
{
    const int16_t *s = (const int16_t *)p;
    f->lfHeight = s[0], f->lfWidth = s[1], f->lfEscapement = s[2], f->lfOrientation = s[3];
    f->lfWeight = s[4];
    memcpy(&f->lfItalic, p + 10, 8 + 32);
}
static void put_font(u8 *p, const LOGFONT *f)
{
    int16_t *s = (int16_t *)p;
    s[0] = (int16_t)f->lfHeight, s[1] = (int16_t)f->lfWidth, s[2] = (int16_t)f->lfEscapement;
    s[3] = (int16_t)f->lfOrientation, s[4] = (int16_t)f->lfWeight;
    memcpy(p + 10, &f->lfItalic, 8 + 32);
}
_Static_assert(offsetof(LOGFONT, lfFaceName) == offsetof(LOGFONT, lfItalic) + 8, "LOGFONT");

/* --- Symbole: hier Zeiger auf struct symbol, im Programm Nummern --- */

/* prog/dsp.h: das erste bekommt der Anzeigedienst als Symbol des Fensters. Hier stehen
 * die des Programms, nicht wie sonst fertig im Abschnitt .atdos */
struct { char magic[4]; uint32_t flags; struct symbol sym[1]; } about32 __asm__("dsp_about");
#define NICON       64
static struct symbol *icons[NICON];
static u16 icon16(const char *file, unsigned nr)
{
    unsigned i;
    uint32_t fl;
    for (i = 1; i < NICON && icons[i]; i++)
        ;
    if (i == NICON || !(icons[i] = GuiAlloc(sizeof **icons)))
        return 0;
    if (run_about(file, nr, icons[i], &fl) > (int)nr)
        return (u16)i;
    GuiFree(icons[i]);
    icons[i] = 0;
    return 0;
}
static HICON icon32(unsigned i) { return i < NICON ? (HICON)icons[i] : 0; }

/* --- Zeiger --- */

/* Fernzeiger des Programms -> hier; das Ende prueft der Prozessor nicht mehr mit */
static void *flat(u32 p) { return p >> 16 ? far_ptr(p, 1) : 0; }

/* Speicher von hier fuer das Programm. Seinen eigenen erkennt es wieder, sonst gibt es
 * einen Selektor, den drop() nach dem Rueckruf freigibt */
static u32 lend(const void *p, u16 *tmp)
{
    static const u16 own[2] = { SEL_DATA, SEL_CODE };
    u32 a = (u32)p;
    unsigned i;
    if (!p)
        return 0;
    if (a - (u32)shm < GN_SEGSIZE)
        return (u32)ssel << 16 | (a - (u32)shm);
    for (i = 0; i < 2; i++)
        if (a - seg[own[i] >> 3].base < seg[own[i] >> 3].size)
            return (u32)own[i] << 16 | (a - seg[own[i] >> 3].base);
    *tmp = seg_new(a, 0x10000, SK_ALIAS);
    return (u32)*tmp << 16;
}
static void drop(u16 tmp)
{
    if (tmp)
        seg_free(tmp);
}

/* --- Nachrichten --- */

enum { K_OTHER, K_EDIT, K_LIST, K_COMBO, K_MDI };
static int kind(HWND h)
{
    char n[12];
    GuiGetClassName(h, n, sizeof n);
    switch (n[0]) {
    case 'E': return n[1] == 'D' && n[4] == 0 ? K_EDIT : K_OTHER;
    case 'L': return n[1] == 'I' && n[4] == 'B' ? K_LIST : K_OTHER;
    case 'C': return n[1] == 'O' && n[4] == 'O' ? K_COMBO : K_OTHER;
    case 'M': return n[1] == 'D' && n[2] == 'I' && n[3] == 'C' ? K_MDI : K_OTHER;
    }
    return K_OTHER;
}

/* Was steht in lParam? */
enum { L_RAW, L_STR, L_BUF, L_RECT_IN, L_RECT_OUT, L_INTS_OUT, L_INTS_IN, L_CREATE, L_MINMAX, L_DRAW,
       L_MEASURE, L_MDI };
static int lkind(HWND h, WORD m)
{
    int k;
    switch (m) {
    case WM_CREATE:
    case WM_NCCREATE:       return L_CREATE;
    case WM_SETTEXT:
    case WM_WININICHANGE:   return L_STR;
    case WM_GETTEXT:        return L_BUF;
    case WM_GETMINMAXINFO:  return L_MINMAX;
    case WM_DRAWITEM:       return L_DRAW;
    case WM_MEASUREITEM:    return L_MEASURE;
    case WM_MDICREATE:      return kind(h) == K_MDI ? L_MDI : L_RAW;
    }
    if (m < WM_USER || m > WM_USER + 64 || (k = kind(h)) == K_OTHER)
        return L_RAW;
    if (k == K_LIST)
        switch (m) {
        case LB_ADDSTRING: case LB_INSERTSTRING: case LB_FINDSTRING: case LB_FINDSTRINGEXACT:
        case LB_SELECTSTRING:   return L_STR;
        case LB_GETTEXT:        return L_BUF;
        case LB_GETSELITEMS:    return L_INTS_OUT;
        case LB_SETTABSTOPS:    return L_INTS_IN;
        case LB_GETITEMRECT:    return L_RECT_OUT;
        }
    else if (k == K_COMBO)
        switch (m) {
        case CB_ADDSTRING: case CB_INSERTSTRING: case CB_FINDSTRING: case CB_FINDSTRINGEXACT:
        case CB_SELECTSTRING:   return L_STR;
        case CB_GETLBTEXT:      return L_BUF;
        }
    else if (k == K_EDIT)
        switch (m) {
        case EM_REPLACESEL:     return L_STR;
        case WM_USER + 20:      return L_BUF;           /* EM_GETLINE */
        case WM_USER + 2:       return L_RECT_OUT;      /* EM_GETRECT */
        case WM_USER + 3:
        case WM_USER + 4:       return L_RECT_IN;
        case WM_USER + 27:      return L_INTS_IN;
        }
    return L_RAW;
}
/* Ein selbst gezeichnetes Feld ohne Texte bekommt Zahlen statt Zeigern */
static int numbers(HWND h)
{
    DWORD s = (DWORD)GuiGetWindowLong(h, GWL_STYLE);
    int k = kind(h);
    return k == K_LIST ? s & LBS_OWNERDRAWFIXED && !(s & LBS_HASSTRINGS)
         : k == K_COMBO ? s & CBS_OWNERDRAWFIXED && !(s & CBS_HASSTRINGS) : 0;
}

typedef long (*SEND)(void *c, HWND h, WORD m, WORD wp, DWORD lp);

/* Programm -> Oberflaeche: go ruft mit umgesetztem lParam */
static long down(SEND go, void *c, HWND h, WORD m, WORD wp, DWORD lp)
{
    union {
        CREATESTRUCT cs;
        DRAWITEMSTRUCT di;
        MEASUREITEMSTRUCT mi;
        MINMAXINFO mm;
        RECT r;
        int v[64];
    } u;
    int k = lkind(h, m);
    u8 *p = k == L_RAW ? 0 : flat(lp);
    u16 *w = (u16 *)p;
    unsigned i;
    int *v;
    long r;

    if (m >= WM_USER && wp == 0xFFFF && kind(h) != K_OTHER)
        wp = (WORD)-1;
    else if (m == WM_MOUSEWHEEL)
        wp = (WORD)(int16_t)wp;
    if (!p || ((k == L_STR || k == L_BUF) && m >= WM_USER && numbers(h)))
        return go(c, h, m, wp, k == L_BUF && p ? (DWORD)p : lp);
    switch (k) {
    case L_STR:
    case L_BUF:
        return go(c, h, m, wp, (DWORD)p);
    case L_RECT_IN:
        to_rect(p, &u.r);
        break;
    case L_INTS_IN:
        for (i = 0; i < wp && i < 64; i++)
            u.v[i] = (int16_t)w[i];
        break;
    case L_INTS_OUT:
        v = GuiAlloc((wp + 1) * sizeof *v);
        if (!v)
            return LB_ERR;
        r = go(c, h, m, wp, (DWORD)v);
        for (i = 0; (int)i < r && i < wp; i++)
            w[i] = (u16)v[i];
        GuiFree(v);
        return r;
    case L_CREATE:
        u.cs = (CREATESTRUCT){ GET4(p), w[2], w[3], w[4], (int16_t)w[5], (int16_t)w[6], (int16_t)w[7],
                               (int16_t)w[8], GET4(p + 18), flat(GET4(p + 22)), flat(GET4(p + 26)),
                               GET4(p + 30) };
        break;
    case L_DRAW:
        u.di = (DRAWITEMSTRUCT){ w[0], w[1], (int16_t)w[2] < 0 ? (WORD)-1 : w[2], w[3], w[4], w[5], w[6],
                                 { 0 }, GET4(p + 22) };
        to_rect(p + 14, &u.di.rcItem);
        break;
    case L_MEASURE:
        u.mi = (MEASUREITEMSTRUCT){ w[0], w[1], w[2], w[3], w[4], GET4(p + 10) };
        break;
    case L_MINMAX:
        for (i = 0; i < 10; i++)
            ((int *)&u.mm)[i] = (int16_t)w[i];
        break;
    case L_MDI:
        return (long)GuiMDICreate(h, flat(GET4(p)), flat(GET4(p + 4)), (int16_t)w[5], (int16_t)w[6],
                                  (int16_t)w[7], (int16_t)w[8], GET4(p + 18), GET4(p + 22));
    }
    r = go(c, h, m, wp, (DWORD)&u);
    if (k == L_RECT_OUT)
        put_rect(p, &u.r);
    else if (k == L_MEASURE)
        w[3] = (u16)u.mi.itemWidth, w[4] = (u16)u.mi.itemHeight;
    else if (k == L_MINMAX)
        for (i = 0; i < 10; i++)
            w[i] = (u16)((int *)&u.mm)[i];
    return r;
}

/* Oberflaeche -> Fensterprozedur id des Programms. Der Rahmen samt Strukturen liegt im
 * oberen Teil des Segments; bis die Antwort da ist, bedient serve() das Programm */
static int serve(u32 until);
static long up(unsigned id, HWND h, WORD m, WORD wp, DWORD lp)
{
    u32 off = ssp, l = lp;
    struct gnfr *f = FRM(off);
    u8 *p = (u8 *)&f->w[5];
    u16 *w = (u16 *)p, tmp = 0, t2 = 0, t3 = 0;
    void *q = (void *)lp;
    unsigned i, n = 0;
    int k = lkind(h, m);
    long r;

    if (off + GN_FRHDR + 10 + 64 > GN_SEGSIZE)
        return 0;
    if (!q)
        k = L_RAW;
    switch (k) {
    case L_STR:
    case L_BUF:
        if (m < WM_USER || !numbers(h))
            l = lend(q, &tmp);
        break;
    case L_CREATE: {
        CREATESTRUCT *c = q;
        PUT4(p, c->lpCreateParams);
        w[2] = PX, w[3] = (u16)c->hMenu, w[4] = (u16)c->hwndParent;
        w[5] = (u16)c->cy, w[6] = (u16)c->cx, w[7] = (u16)c->y, w[8] = (u16)c->x;
        PUT4(p + 18, c->style);
        PUT4(p + 22, lend(c->lpszName, &t2));
        PUT4(p + 26, lend(c->lpszClass, &t3));
        PUT4(p + 30, c->dwExStyle);
        n = 34;
        break;
    }
    case L_DRAW: {
        DRAWITEMSTRUCT *d = q;
        w[0] = (u16)d->CtlType, w[1] = (u16)d->CtlID, w[2] = (u16)d->itemID, w[3] = (u16)d->itemAction;
        w[4] = (u16)d->itemState, w[5] = (u16)d->hwndItem, w[6] = (u16)d->hDC;
        put_rect(p + 14, &d->rcItem);
        PUT4(p + 22, d->itemData);
        n = 26;
        break;
    }
    case L_MEASURE: {
        MEASUREITEMSTRUCT *d = q;
        w[0] = (u16)d->CtlType, w[1] = (u16)d->CtlID, w[2] = (u16)d->itemID;
        w[3] = (u16)d->itemWidth, w[4] = (u16)d->itemHeight;
        PUT4(p + 10, d->itemData);
        n = 14;
        break;
    }
    case L_MINMAX:
        for (i = 0; i < 10; i++)
            w[i] = (u16)((int *)q)[i];
        n = 20;
        break;
    case L_RECT_IN:
    case L_RECT_OUT:
        put_rect(p, q);
        n = 8;
        break;
    case L_INTS_IN:
    case L_INTS_OUT:
        n = wp * 2;
        if (off + GN_FRHDR + 10 + n > GN_SEGSIZE)
            return LB_ERR;
        for (i = 0; k == L_INTS_IN && i < wp; i++)
            w[i] = (u16)((int *)q)[i];
        break;
    }
    if (n)
        l = (u32)ssel << 16 | (u32)(p - shm);
    f->fn = (u16)id;
    f->nw = 5;
    f->done = 0;
    f->res = 0;
    f->size = (u16)(GN_FRHDR + 10 + ((n + 1) & ~1u));
    f->w[0] = (u16)h, f->w[1] = (u16)m, f->w[2] = (u16)wp;
    f->w[3] = (u16)(l >> 16), f->w[4] = (u16)l;
    ssp = off + f->size;
    put(&out, GQ_PROC, off);
    serve(off);
    ssp = off;
    r = (long)f->res;
    if (k == L_MEASURE)
        ((MEASUREITEMSTRUCT *)q)->itemWidth = w[3], ((MEASUREITEMSTRUCT *)q)->itemHeight = w[4];
    else if (k == L_MINMAX)
        for (i = 0; i < 10; i++)
            ((int *)q)[i] = (int16_t)w[i];
    else if (k == L_RECT_OUT)
        to_rect(p, q);
    else if (k == L_INTS_OUT)
        for (i = 0; (int)i < r && i < wp; i++)
            ((int *)q)[i] = (int16_t)w[i];
    drop(tmp);
    drop(t2);
    drop(t3);
    return r;
}

/* Je Nummer eine Prozedur mit der Adresse, die die Oberflaeche will */
#define P1(n) static long pr_##n(HWND h, WORD m, WORD wp, DWORD lp) { return up(0x##n, h, m, wp, lp); }
#define P16(n) P1(n##0) P1(n##1) P1(n##2) P1(n##3) P1(n##4) P1(n##5) P1(n##6) P1(n##7) \
               P1(n##8) P1(n##9) P1(n##A) P1(n##B) P1(n##C) P1(n##D) P1(n##E) P1(n##F)
P16(0) P16(1) P16(2) P16(3)
#define Q16(n) pr_##n##0, pr_##n##1, pr_##n##2, pr_##n##3, pr_##n##4, pr_##n##5, pr_##n##6, pr_##n##7, \
               pr_##n##8, pr_##n##9, pr_##n##A, pr_##n##B, pr_##n##C, pr_##n##D, pr_##n##E, pr_##n##F
static const GUIPROC procs[GN_NPROC] = { Q16(0), Q16(1), Q16(2), Q16(3) };

static GUIPROC proc32(u32 p)            /* andere Werte stammen aus proc16 */
{
    return p >> 16 == GN_PROCSEL ? procs[p & (GN_NPROC - 1)] : (GUIPROC)p;
}
static u32 proc16(u32 p)
{
    unsigned i;
    for (i = 0; i < GN_NPROC; i++)
        if ((u32)procs[i] == p)
            return GN_PROCSEL << 16 | PX << 8 | i;
    return p;
}

/* --- Aufrufe, die mehr brauchen als die Tabelle --- */

#define L(i)        ((u32)w[i] << 16 | w[(i) + 1])
#define Z(i)        ((char *)flat(L(i)))
#define S(i)        ((int16_t)w[i])

static long c_class(const u16 *w)
{
    const u8 *p = flat(L(0));
    const u16 *c = (const u16 *)p;
    /* Zusatzworte: gui/ zaehlt nur in ganzen Longs, deshalb doppelt (extra) */
    return p ? (long)GuiRegisterClass(flat(GET4(p + 22)), proc32(GET4(p + 2)), c[0], c[8], icon32(c[6]),
                                      c[4] * 2u) : 0;
}
static long c_create(const u16 *w)
{
    const char *n = Z(2);
    const u16 *d;
    HWND h;
    if (n && (n[0] & 0xDF) == 'M' && (n[1] & 0xDF) == 'D' && (n[2] & 0xDF) == 'I' && (d = flat(L(15))) != 0) {
        h = GuiCreateMDIClient(w[12], d[0], d[1], w[13]);
        if (h)
            GuiMoveWindow(h, S(8), S(9), S(10), S(11), 1);
        return (long)h;
    }
    return (long)GuiCreateWindow(L(0), n, Z(4), L(6), S(8), S(9), S(10), S(11), w[12], w[13], L(15));
}
static int extra(HWND h, int i)         /* Platz eines Zusatzwortes, siehe c_class */
{
    char n[8];
    if (i <= 0)
        return i;
    GuiGetClassName(h, n, sizeof n);
    return n[0] == '#' ? i : i * 2;
}
static long c_getlong(const u16 *w)
{
    u32 v = (u32)GuiGetWindowLong(w[0], extra(w[0], S(1)));
    return (long)(S(1) == GWL_WNDPROC ? proc16(v) : v);
}
static long c_setlong(const u16 *w)
{
    u32 v = L(2);
    if (S(1) == GWL_WNDPROC)
        return (long)proc16((u32)GuiSetWindowLong(w[0], S(1), (long)(u32)proc32(v)));
    return GuiSetWindowLong(w[0], extra(w[0], S(1)), (long)v);
}
static long c_getword(const u16 *w) { return (long)GuiGetWindowWord(w[0], extra(w[0], S(1))); }
static long c_setword(const u16 *w) { return (long)GuiSetWindowWord(w[0], extra(w[0], S(1)), w[2]); }

static long g_send(void *c, HWND h, WORD m, WORD wp, DWORD lp) { (void)c; return GuiSendMessage(h, m, wp, lp); }
static long g_call(void *c, HWND h, WORD m, WORD wp, DWORD lp) { return ((GUIPROC)c)(h, m, wp, lp); }
static long g_def(void *c, HWND h, WORD m, WORD wp, DWORD lp) { (void)c; return GuiDefWindowProc(h, m, wp, lp); }
static long g_frame(void *c, HWND h, WORD m, WORD wp, DWORD lp)
{
    return GuiDefFrameProc(h, (HWND)c, m, wp, lp);
}
static long g_child(void *c, HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)c;
    return GuiDefMDIChildProc(h, m, wp, lp);
}
static long c_send(const u16 *w) { return down(g_send, 0, w[0], w[1], w[2], L(3)); }
static long c_item(const u16 *w) { return down(g_send, 0, GuiGetDlgItem(w[0], S(1)), w[2], w[3], L(4)); }
static long c_call(const u16 *w) { return down(g_call, (void *)proc32(L(0)), w[2], w[3], w[4], L(5)); }
static long c_def(const u16 *w) { return down(g_def, 0, w[0], w[1], w[2], L(3)); }
static long c_frame(const u16 *w) { return down(g_frame, (void *)(u32)w[1], w[0], w[2], w[3], L(4)); }
static long c_child(const u16 *w) { return down(g_child, 0, w[0], w[1], w[2], L(3)); }

static long c_getmsg(const u16 *w)
{
    MSG m;
    long r = GuiGetMessage(&m, w[2], w[3], w[4]);
    put_msg(flat(L(0)), &m, m.lParam);
    return r;
}
static long c_peek(const u16 *w)
{
    MSG m;
    if (!GuiPeekMessage(&m, w[2], w[3], w[4], w[5]))
        return 0;
    put_msg(flat(L(0)), &m, m.lParam);
    return 1;
}
static long c_dispatch(const u16 *w)
{
    MSG m;
    to_msg(flat(L(0)), &m);
    if (m.message == WM_PAINT || !m.hwnd)
        return GuiDispatchMessage(&m);
    return down(g_send, 0, m.hwnd, m.message, m.wParam, m.lParam);
}
static long c_begin(const u16 *w)
{
    u8 *p = flat(L(1));
    u16 *s = (u16 *)p;
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(w[0], &ps);
    memset(p, 0, 32);
    s[0] = (u16)ps.hdc;
    s[1] = (u16)ps.fErase;
    put_rect(p + 4, &ps.rcPaint);
    return (long)dc;
}
static long c_end(const u16 *w)
{
    const u8 *p = flat(L(1));
    PAINTSTRUCT ps;
    memset(&ps, 0, sizeof ps);
    ps.hdc = *(const u16 *)p;
    to_rect(p + 4, &ps.rcPaint);
    GuiEndPaint(w[0], &ps);
    return 0;
}
static long c_metrics(const u16 *w)
{
    TEXTMETRIC t;
    u8 *p = flat(L(1));
    unsigned i;
    GuiGetTextMetrics(w[0], &t);
    for (i = 0; i < 8; i++)
        ((int16_t *)p)[i] = (int16_t)(&t.tmHeight)[i];
    memcpy(p + 16, &t.tmItalic, 9);
    for (i = 0; i < 3; i++) {
        int v = (&t.tmOverhang)[i];
        p[25 + 2 * i] = (u8)v;
        p[26 + 2 * i] = (u8)(v >> 8);
    }
    return 1;
}
static long c_font(const u16 *w)
{
    LOGFONT f;
    to_font(flat(L(0)), &f);
    return (long)GuiCreateFontIndirect(&f);
}
static long c_poly(const u16 *w)
{
    const int16_t *s = flat(L(1));
    int n = S(3), i;
    POINT *p = n > 0 ? GuiAlloc((unsigned)n * sizeof *p) : 0;
    if (!p)
        return 0;
    for (i = 0; i < n; i++)
        p[i] = (POINT){ s[2 * i], s[2 * i + 1] };
    GuiPolygon(w[0], p, n);
    GuiFree(p);
    return 1;
}
static long c_track(const u16 *w) { return GuiTrackPopupMenu(w[0], w[1], S(2), S(3), w[5]); }
static long c_cursor(const u16 *w) { return (long)GuiLoadCursor(w[2]); }
static long c_icon(const u16 *w) { return (long)GuiLoadIcon(w[2]); }
static long c_exicon(const u16 *w) { return Z(1) ? icon16(Z(1), w[3]) : 0; }
static long c_drawicon(const u16 *w) { GuiDrawIcon(w[0], S(1), S(2), icon32(w[3])); return 1; }
static long c_delicon(const u16 *w)
{
    if (w[0] < NICON) {
        GuiFree(icons[w[0]]);
        icons[w[0]] = 0;
    }
    return 1;
}
static long c_about(const u16 *w) { return GuiAbout(w[0], Z(1), Z(3), icon32(w[5])); }
static long c_cmdicon(const u16 *w)     /* Symbol zu einer Befehlszeile */
{
    const char *s = Z(0);
    char n[FAPI_PATHLEN], p[FAPI_PATHLEN];
    unsigned i = 0, q = s && *s == '"';
    if (s)
        for (s += q; *s && *s != (q ? '"' : ' ') && i < sizeof n - 1; )
            n[i++] = *s++;
    n[i] = 0;
    return run_find(n, "", p, sizeof p) ? icon16(p, 0) : 0;
}
static long c_dialog(const u16 *w)
{
    return GuiDialogBox(flat(L(1)), w[3], w[4], proc32(L(5)), L(7));
}
static long c_isdlg(const u16 *w)
{
    MSG m;
    to_msg(flat(L(1)), &m);
    return GuiIsDialogMessage(w[0], &m);
}
const char gui_ini_raw = 1;
static long c_rdini(const u16 *w) { return GuiGetProfile(Z(9), Z(0), Z(2), Z(4), Z(6), S(8)); }
static long c_rdint(const u16 *w) { return (long)GuiGetProfileInt(Z(5), Z(0), Z(2), S(4)); }
static long c_wrini(const u16 *w) { return GuiWriteProfile(Z(6), Z(0), Z(2), Z(4)); }

/* Oeffnen und Speichern: OPENFILENAME, der Filter mit Nullen getrennt */
static long filedlg(const u16 *w, BOOL save)
{
    u8 *o = flat(L(0));
    char f[512], n[FAPI_PATHLEN];
    const char *s = flat(GET4(o + 8)), *d = flat(GET4(o + 40));
    char *file = flat(GET4(o + 24));
    unsigned i = 0, k = 0;
    if (!(GET4(o + 48) & 0x200000))     /* OFN_LONGNAMES */
        save |= GFD_SHORTNAME;
    if (s)
        for (; i < sizeof f - 1 && (s[i] || s[i + 1]); i++)
            f[i] = s[i] ? s[i] : '|';
    f[i] = 0;
    if (d && (!file[0] || (file[0] != '\\' && file[1] != ':'))) {
        for (; d[k] && k < sizeof n - 2; k++)
            n[k] = d[k];
        if (k && n[k - 1] != '\\')
            n[k++] = '\\';
    }
    for (i = 0; file[i] && k < sizeof n - 1; i++)
        n[k++] = file[i];
    n[k] = 0;
    if (!GuiFileDialog(((u16 *)o)[2], save, flat(GET4(o + 44)), f, n, sizeof n))
        return 0;
    k = (unsigned)GET4(o + 28);
    for (i = 0; i + 1 < k && n[i]; i++)
        file[i] = n[i];
    file[i] = 0;
    return 1;
}
static long c_open(const u16 *w) { return filedlg(w, 0); }
static long c_save(const u16 *w) { return filedlg(w, 1); }

static long c_choose(const u16 *w)
{
    u8 *c = flat(L(0)), *l = flat(GET4(c + 8));
    DWORD col = GET4(c + 18);
    LOGFONT f;
    to_font(l, &f);
    if (!GuiChooseFont(((u16 *)c)[2], &f, GET4(c + 14) & 0x100 ? &col : 0))
        return 0;
    put_font(l, &f);
    PUT4(c + 18, col);
    return 1;
}
static long c_text(const u16 *w)        /* GnGetText */
{
    unsigned n = (unsigned)GuiGetWindowTextLength(w[0]), k;
    char *t = w[1] < n && w[4] ? GuiAlloc(n + 1) : 0;
    if (!t)
        return 0;
    GuiGetWindowText(w[0], t, (int)n + 1);
    k = n - w[1] < w[4] ? n - w[1] : w[4];
    memcpy(flat(L(2)), t + w[1], k);
    GuiFree(t);
    return (long)k;
}
static long c_colors(const u16 *w)
{
    const int16_t *x = flat(L(1));
    const u8 *v = flat(L(3));
    int i, n = S(0), idx[32];
    DWORD val[32];
    for (i = 0; i < n && i < 32; i++) {
        idx[i] = x[i];
        val[i] = GET4(v + 4 * i);
    }
    GuiSetSysColors(i, idx, val);
    return 1;
}
static long c_widths(const u16 *w)
{
    int v[256];
    u16 *d = flat(L(3));
    unsigned i, n = w[2] - w[1] + 1u;
    if (w[2] < w[1] || n > 256)
        return 0;
    GuiGetCharWidth(w[0], w[1], w[2], v);
    for (i = 0; i < n; i++)
        d[i] = (u16)v[i];
    return 1;
}
static u32 rest(u32 p)                  /* bis zum Ende des Segments */
{
    return seg_ok(p >> 16) ? seg[p >> 19].size - (p & 0xFFFF) : 0;
}
static long c_dib(const u16 *w)
{
    return GuiSetDIBitsToDevice(w[0], S(1), S(2), S(3), S(4), S(5), S(6), w[7], w[8], flat(L(9)), rest(L(9)),
                                flat(L(11)), rest(L(11)));
}
static long c_stretch(const u16 *w)
{
    return GuiStretchDIBits(w[0], S(1), S(2), S(3), S(4), S(5), S(6), S(7), S(8), flat(L(9)), rest(L(9)),
                            flat(L(11)), rest(L(11)), L(14));
}
static long c_doc(const u16 *w) { return GuiStartDoc(w[0], flat(GET4((u8 *)flat(L(1)) + 2))); }
static long c_mci(const u16 *w) { return (long)GuiMciSend(Z(0), Z(2), w[4]); }
static long c_param(const u16 *w) { return GuiSysParam(w[0], w[1], flat(L(2)), rest(L(2)), w[4]); }
static long c_exit(const u16 *w) { return w[1] ? GuiExitWindowsRc(w[1]) : GuiExitWindows(); }
static long c_regget(const u16 *w) { return (long)L(4); }       /* keine Registry */
static long c_fail(const u16 *w) { (void)w; return -1; }
static long c_none(const u16 *w) { (void)w; return 0; }

/* Zwischenablage: Text und Bilder; Griffe und eigene Formate bleiben aus */
static long c_clipput(const u16 *w)
{
    static u8 *b;
    static u32 n;
    u32 total = L(1), off = L(3);
    const u8 *p = flat(L(5));
    long r;
    if (!off && total == w[7])
        return GuiSetClipboardData(w[0], p, total);
    if (!off) {
        GuiFree(b);
        b = GuiAlloc(total);
        n = b ? total : 0;
    }
    if (!b || total != n || off > n || w[7] > n - off)
        return 0;
    memcpy(b + off, p, w[7]);
    if (off + w[7] < n)
        return 1;
    r = GuiSetClipboardData(w[0], b, n);
    GuiFree(b);
    b = 0;
    return r;
}
static const u16 fmts[] = { CF_TEXT, CF_OEMTEXT, CF_DIB };
static long c_clipenum(const u16 *w)
{
    unsigned i = 0;
    if (w[0])
        while (i < 3 && fmts[i++] != w[0])
            ;
    for (; i < 3; i++)
        if (GuiIsClipboardFormatAvailable(fmts[i]))
            return fmts[i];
    return 0;
}
static long c_clipcount(const u16 *w)
{
    unsigned i, n = 0;
    (void)w;
    for (i = 0; i < 3; i++)
        n += GuiIsClipboardFormatAvailable(fmts[i]) != 0;
    return (long)n;
}

/* Makrorecorder: struct GUIJOURNAL, 20 Byte */
static long c_jrnread(const u16 *w)
{
    GUIJOURNAL e;
    u8 *p = flat(L(0));
    unsigned i;
    for (i = 0; i < w[2] && GuiJournalRead(&e, 1); i++, p += 20) {
        u16 *d = (u16 *)p;
        d[0] = (u16)e.msg, d[1] = (u16)e.pl, d[2] = (u16)e.ph;
        PUT4(p + 6, e.t);
        d[5] = (u16)e.k, d[6] = (u16)e.sh, d[7] = (u16)e.top, d[8] = (u16)e.ox, d[9] = (u16)e.oy;
    }
    return (long)i;
}
static long c_jrnplay(const u16 *w)
{
    const u8 *p = flat(L(1));
    unsigned i, n = w[3];
    GUIJOURNAL *e;
    long r;
    if (!n)
        return (long)GuiJournalPlay(w[0], 0, 0);
    if (!(e = GuiAlloc(n * sizeof *e)))
        return 0;
    for (i = 0; i < n; i++, p += 20) {
        const u16 *d = (const u16 *)p;
        e[i] = (GUIJOURNAL){ d[0], d[1], d[2], GET4(p + 6), d[5], d[6], d[7], (int16_t)d[8], (int16_t)d[9] };
    }
    r = (long)GuiJournalPlay(w[0], e, n);
    GuiFree(e);
    return r;
}

/* --- Tabelle: Ergebnis v (keins) oder r, dann je Argument w Wort, s mit Vorzeichen,
 * l lang, z Zeiger auf Text oder Bytes, R Rechteck, P Punkt; "" = eigene Funktion --- */

static const struct gfn { void *f; const char *s; } tab[GA_COUNT + 1] = {
#define T(n, f, s)  [GA_##n] = { (void *)(f), s }
#define G(n, s)     T(n, Gui##n, s)
#define C(n, f)     T(n, f, "")
    C(RegisterClass, c_class), G(UnregisterClass, "rz"), C(CreateWindowEx, c_create),
    G(DestroyWindow, "rw"), G(ShowWindow, "rws"), G(UpdateWindow, "vw"), G(MoveWindow, "vwssssw"),
    G(SetWindowPos, "vwsssssw"), G(GetClientRect, "vwR"), G(GetWindowRect, "vwR"),
    G(InvalidateRect, "vwRw"), G(SetWindowText, "vwz"), G(GetWindowText, "rwzs"),
    G(GetWindowTextLength, "rw"), G(SetFocus, "rw"), G(GetFocus, "r"), G(EnableWindow, "rww"),
    G(IsWindow, "rw"), G(IsWindowVisible, "rw"), G(IsIconic, "rw"), G(IsZoomed, "rw"), G(GetParent, "rw"),
    G(GetDlgItem, "rws"), G(SetDlgItemText, "vwsz"), G(GetDlgItemText, "rwszs"),
    G(CheckDlgButton, "vwsw"), G(IsDlgButtonChecked, "rws"), C(SendDlgItemMessage, c_item),
    G(GetActiveWindow, "r"), G(SetActiveWindow, "rw"), G(BringWindowToTop, "vw"),
    G(GetDesktopWindow, "r"), G(ScreenToClient, "vwP"), G(ClientToScreen, "vwP"), G(SetCapture, "rw"),
    G(ReleaseCapture, "v"), G(GetCursorPos, "vP"), G(GetKeyState, "rs"), G(GetSystemMetrics, "rs"),
    G(GetSysColor, "rs"), C(SetWindowLong, c_setlong), C(GetWindowLong, c_getlong),
    C(SetWindowWord, c_setword), C(GetWindowWord, c_getword), C(CallWindowProc, c_call),
    C(DefWindowProc, c_def), C(DefFrameProc, c_frame), C(DefMDIChildProc, c_child),
    C(GetMessage, c_getmsg), C(PeekMessage, c_peek), G(TranslateMessage, "rM"),
    C(DispatchMessage, c_dispatch), C(SendMessage, c_send), G(PostMessage, "rwwwl"),
    G(PostQuitMessage, "vs"), G(SetTimer, "rwww"), G(KillTimer, "rww"), G(MessageBox, "rwzzw"),
    G(MessageBeep, "vw"), C(ExitWindows, c_exit),
    C(BeginPaint, c_begin), C(EndPaint, c_end), G(GetDC, "rw"), G(ReleaseDC, "vww"),
    G(FillRect, "vwRw"), G(FrameRect, "vwRw"), G(InvertRect, "vwR"), G(DrawText, "rwzsRw"),
    G(DrawFocusRect, "vwR"), G(TextOut, "vwsszs"), G(GetTextExtent, "rwzs"), C(GetTextMetrics, c_metrics),
    G(SetTextColor, "vwl"), G(SetBkColor, "vwl"), G(SetBkMode, "vws"), G(SelectObject, "rww"),
    G(DeleteObject, "vw"), G(GetStockObject, "rs"), G(CreatePen, "rssl"), G(CreateSolidBrush, "rl"),
    C(CreateFontIndirect, c_font), G(MoveTo, "vwss"), G(LineTo, "vwss"), G(Rectangle, "vwssss"),
    G(RoundRect, "vwssssss"), G(Ellipse, "vwssss"), C(Polygon, c_poly), G(SetPixel, "vwssl"),
    G(PatBlt, "vwssssl"), G(BitBlt, "vwsssswssl"), G(CreateCompatibleDC, "rw"),
    G(CreateCompatibleBitmap, "rwss"), G(DeleteDC, "vw"),
    G(CreateMenu, "r"), G(CreatePopupMenu, "r"), G(AppendMenu, "vwwwz"), G(InsertMenu, "vwwwwz"),
    G(ModifyMenu, "vwwwwz"), G(DeleteMenu, "vwww"), G(DestroyMenu, "vw"), G(SetMenu, "vww"),
    G(GetSubMenu, "rws"), G(GetMenuItemCount, "rw"), G(CheckMenuItem, "vwww"), G(EnableMenuItem, "vwww"),
    G(DrawMenuBar, "vw"), C(TrackPopupMenu, c_track),
    C(LoadCursor, c_cursor), G(SetCursor, "vw"), C(LoadIcon, c_icon), C(ExtractIcon, c_exicon),
    C(DrawIcon, c_drawicon), C(DestroyIcon, c_delicon),
    C(GnDialogBox, c_dialog), G(EndDialog, "vws"), C(IsDialogMessage, c_isdlg),
    C(GetOpenFileName, c_open), C(GetSaveFileName, c_save),
    G(OpenClipboard, "rw"), G(CloseClipboard, "r"), G(EmptyClipboard, "r"), C(SetClipboardData, c_none),
    C(GetClipboardData, c_none),
    G(WinExec, "rzw"), G(GetWindow, "rww"), G(GetMenu, "rw"), C(GetPrivateProfileString, c_rdini),
    C(WritePrivateProfileString, c_wrini), C(GetPrivateProfileInt, c_rdint), G(GetWindowsDirectory, "rzw"),
    G(GetClassName, "rwzs"), G(IsWindowEnabled, "rw"), G(OpenIcon, "rw"),
    C(GnGetText, c_text), G(SetScrollRange, "vwsssw"), G(SetScrollPos, "rwssw"), G(GetScrollPos, "rws"),
    G(GetDeviceCaps, "rws"), C(SetSysColors, c_colors), G(SetDoubleClickTime, "vw"),
    G(GetDoubleClickTime, "r"), G(SwapMouseButton, "rw"), C(ChangeDisplay, c_fail), C(RegSetDword, c_fail),
    C(RegGetDword, c_regget), T(GnTaskInfo, GuiTaskInfo, "rwz"), T(GnEndTask, GuiEndTask, "rww"),
    C(GetCharWidth, c_widths), T(GnHelpReq, GuiHelpReq, "rzw"), C(SetDIBitsToDevice, c_dib),
    G(CreateDC, "rzzz"), C(StartDoc, c_doc), G(StartPage, "rw"), G(EndPage, "rw"), G(EndDoc, "rw"),
    C(StretchDIBits, c_stretch), T(sndPlaySound, GuiPlaySound, "rzw"), C(mciSendString, c_mci),
    T(mciGetErrorString, GuiMciError, "rlzw"), G(ScrollWindow, "vwssRR"),
    T(GnSetHotKey, GuiSetHotKey, "rwww"), T(GnExecDir, GuiExecDir, "rzwz"), C(SystemParametersInfo, c_param),
    G(SetCaretBlinkTime, "vw"), G(ShowCursor, "vw"),
    C(GnClipPut, c_clipput), T(GnClipGet, GuiGetClipboardData, "rwlzw"), T(GnClipSize, GuiGetClipboardSize, "rw"),
    G(IsClipboardFormatAvailable, "rw"), C(EnumClipboardFormats, c_clipenum),
    C(CountClipboardFormats, c_clipcount), G(GetClipboardOwner, "r"), C(SetClipboardViewer, c_none),
    C(ChangeClipboardChain, c_none), C(RegisterClipboardFormat, c_none),
    C(GnCmdIcon, c_cmdicon), C(ShellAbout, c_about),
    T(GnFontList, GuiFontList, "rzw"), C(ChooseFont, c_choose),
    T(GnJrnRec, GuiJournalRecord, "rw"), C(GnJrnRead, c_jrnread), C(GnJrnPlay, c_jrnplay),
    T(GnJrnWin, GuiJournalWindow, "rwzw"), T(GnJrnFind, GuiJournalFind, "rzw"), G(WinHelp, "rwzwl"),
    T(GnDropAccept, GuiDropAccept, "vww"), C(GnDropFiles, c_none), T(GnDropGet, GuiDropGet, "rwzw"),
};

static void call1(struct gnfr *f)
{
    const struct gfn *g = f->fn <= GA_COUNT ? &tab[f->fn] : 0;
    const u16 *w = f->w;
    union { RECT r; POINT p; MSG m; } u[2];
    u8 *back[2];
    char kb[2];
    unsigned i = 0, n = 0, nu = 0;
    u32 a[10] = { 0 }, r;
    const char *s;

    f->res = 0;
    if (!g || !g->f)
        return;
    if (!*g->s) {
        f->res = (u32)((long (*)(const u16 *))g->f)(w);
        return;
    }
    for (s = g->s + 1; *s; s++) {
        void *p;
        switch (*s) {
        case 'w': a[n++] = w[i++]; break;
        case 's': a[n++] = (u32)(int16_t)w[i++]; break;
        case 'l': a[n++] = L(i); i += 2; break;
        default:
            p = flat(L(i));
            i += 2;
            if (*s != 'z' && p) {
                if (*s == 'R')
                    to_rect(p, &u[nu].r);
                else if (*s == 'M')
                    to_msg(p, &u[nu].m);
                else
                    u[nu].p = (POINT){ ((int16_t *)p)[0], ((int16_t *)p)[1] };
                back[nu] = p;
                kb[nu] = *s;
                p = &u[nu++];
            }
            a[n++] = (u32)p;
        }
    }
    /* cdecl: wer weniger Argumente hat, sieht die uebrigen nicht */
    r = ((u32 (*)(u32, u32, u32, u32, u32, u32, u32, u32, u32, u32))g->f)(a[0], a[1], a[2], a[3], a[4], a[5],
                                                                          a[6], a[7], a[8], a[9]);
    while (nu--)
        if (kb[nu] == 'R')
            put_rect(back[nu], &u[nu].r);
        else if (kb[nu] == 'P') {
            ((int16_t *)back[nu])[0] = (int16_t)u[nu].p.x;
            ((int16_t *)back[nu])[1] = (int16_t)u[nu].p.y;
        }
    if (g->s[0] == 'r')
        f->res = r;
}

static void connect(u32 data)
{
    static const struct symbol leer;
    uint32_t fl;
    struct gnhdr *h = far_ptr(data, GN_SEGSIZE);
    if (!h || h->magic != GN_MAGIC || h->version != GN_VERSION)
        f16_die("Oberfl\x84""che: unbekannte Fassung");
    ssel = (u16)(data >> 16);
    shm = (u8 *)h;
    run_about(f16_name, 0, about32.sym, &fl);
    if (!memcmp(about32.sym, &leer, sizeof leer))
        run_about("C:\\DOS\\TERM.EXE", 0, about32.sym, &fl);
    if (!GuiInit(h->name))
        f16_die("braucht die Oberfl\x84""che (GUI)");
    h->ssel = ssel;
    h->px = PX;
    h->hinst = PX;
    h->ok = 1;
    put(&out, GQ_REPLY, 0);
}

/* Auftraege ausfuehren, bis die Prozedur zum Rahmen until fertig ist (0: immer) */
static int serve(u32 until)
{
    for (;;) {
        struct post p = take();
        u32 o = p.data & 0xFFFF, e = p.data >> 16;
        switch (p.code & 0xFF) {
        case GQ_CONNECT:
            connect(p.data);
            break;
        case GQ_CALL:
            call1(FRM(o));
            put(&out, GQ_REPLY, o);
            break;
        case GQ_BATCH:
            for (; o < e && FRM(o)->size; o += FRM(o)->size)
                call1(FRM(o));
            put(&out, GQ_REPLY, p.data & 0xFFFF);
            break;
        case GQ_PROCRET:
            if (o == until)
                return 1;
            break;
        case GQ_BYE:
            GuiTerm();
            break;
        }
    }
}

static void start(void) { serve(0); }

/* Aufrufe der Warteschlangen, soweit sie die Oberflaeche meinen; 1 = erledigt */
int gui_queue(unsigned op, struct fapi_queue *q, const char *name)
{
    static const char srv[] = GN_QUEUE;
    unsigned i;
    if (op == QUEUE_OPEN || op == QUEUE_CREATE) {
        for (i = 0; srv[i]; i++)
            if (lib_up(name[i]) != srv[i])
                return 0;
        if (op == QUEUE_OPEN ? name[i] : name[i] != '\\')
            return 0;
        q->hq = op == QUEUE_OPEN ? HQ_SRV : HQ_OWN;
        q->pid = (u16)self;
        return 1;
    }
    if (q->hq != HQ_SRV && q->hq != HQ_OWN)
        return 0;
    if (op == QUEUE_WRITE)
        put(&in, q->request, q->data);
    else if (op == QUEUE_READ) {
        struct post p;
        if (!sp_srv) {
            u32 a = DosAllocMem(SRV_STACK), *s = (u32 *)(a + SRV_STACK) - 8;
            if (FAPI_FAILED(a))
                f16_die("Zu wenig Speicher");
            s[4] = (u32)start;          /* f16_switch: vier Register, Ruecksprung */
            sp_srv = (u32)s;
        }
        while (!out.n)
            f16_switch(&sp_cli, sp_srv);
        p = out.p[out.r];
        out.r = (u8)((out.r + 1) % NMSG);
        out.n--;
        q->request = p.code;
        q->data = p.data;
        q->len = 0;
    }
    return 1;
}
