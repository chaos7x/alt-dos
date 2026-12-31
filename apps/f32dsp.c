/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * f32dsp.c - Fenster der FAPI32-Programme (FAPI32W.EXE, docs/FAPI32S.md)
 *
 * Ein Programm der 7.x spricht mit dem Dienst DISPLAY ueber zwei Pipes: Saetze
 * zum Zeichnen hinein, Ereignisse heraus. Hier endet beides in der Oberflaeche
 * der 6.x: jeder Satz wird zu Gui...-Aufrufen, jede Nachricht zu Ereignissen.
 * Was die 7.x den Programmen zusagt (Reihenfolge der Meldungen, Koordinaten ab dem
 * Inhalt, Rahmen 4 und Titel 20 Punkte), gilt auch hier.
 *
 * Alles vom Programm ist ungeprueft: Laengen vor Gebrauch, Zeichnen nur
 * innerhalb des Fensters.
 */
#include <i86.h>
#define FAPI_NO_IMPL
#include "fapi.h"
#include "atgui.h"
#include "atguiint.h"
#include "../build/guinat.h"
#include "f32disp.h"
#include "uifont.h"

typedef char chk_open[sizeof(struct dm_open) == 20 ? 1 : -1];
typedef char chk_icon[sizeof(struct dm_icon) == 644 ? 1 : -1];
typedef char chk_set[sizeof(struct dm_set) == 232 ? 1 : -1];
typedef char chk_de[sizeof(struct de) == 12 ? 1 : -1];

unsigned f_in(void *d, u32 s, unsigned n, unsigned sel);
#pragma aux f_in __parm [__di] [__dx __ax] [__cx] [__bx] __value [__ax] __modify [];
unsigned f_out(u32 d, const void *s, unsigned n, unsigned sel);
#pragma aux f_out __parm [__dx __ax] [__si] [__cx] [__bx] __value [__ax] __modify [];

#define EDGE     4                      /* so rechnen die Programme          */
#define BAR      20
#define WS_EX_   0L
#define SW_SHOWNOACTIVATE 4
#define WM_NCLBUTTONDOWN  0x00A1
#define WM_NCRBUTTONDOWN  0x00A4
#define WM_MOUSEACTIVATE  0x0021
#define WM_SYSKEYUP       0x0105
#define WM_QUERYDRAGICON  0x0037
#define VK_MENU           0x12
#define OEM_FIXED_FONT    10
#define SRCAND            0x008800C6L
#define SRCPAINT          0x00EE0086L

/* ---- Verbindungen -------------------------------------------------------- */
#define NCONN    4
#define QSIZE    2048                   /* je Verbindung, Zweierpotenz       */
static struct conn {
    u8  used, dead;
    u16 rd, wr;                         /* laufen frei                       */
    u16 last;                           /* Platz der letzten Mausmeldung + 1 */
    u32 put, putn;                      /* DM_PUT: Stelle, gesamt            */
    u32 text;                           /* DM_GET: Laenge des Texts          */
} cn[NCONN];
static u8 __far *cq;                    /* NCONN * QSIZE                     */

static void q_put(struct conn *c, const void *p, unsigned n)
{
    const u8 *s = p;
    u8 __far *q = cq + (unsigned)(c - cn) * QSIZE;
    if ((u16)(c->wr - c->rd) + n > QSIZE) {
        c->dead = 1;                    /* holt nichts ab                    */
        return;
    }
    while (n--)
        q[c->wr++ & QSIZE - 1] = *s++;
}

/* ---- Fenster ------------------------------------------------------------- */
#define NWIN     24
static struct win {
    u8  used, win, conn, state;         /* state: DS_*                       */
    u8  live, blocked;                  /* live: Programm weiss Bescheid     */
    u8  flags, owner;                   /* DW_*; Platz + 1                   */
    HWND h;
    HDC  dc;
    short ox, oy;                       /* Inhalt auf dem Bildschirm         */
    u16 w, hh;
    RECT clip;
    u32 ground;
} wn[NWIN];
static struct win *making;
static struct symbol sym;               /* Symbol des Programms              */
static u8 has_sym, btn, keyed;          /* keyed: seit Alt kam eine Taste    */
static u32 color[NCOLOR];
static u16 sw, sh, clicks;
static HFONT fixed;

static struct win *w_of(HWND h)
{
    unsigned i;
    for (i = 0; i < NWIN; i++)
        if (wn[i].used && wn[i].h == h)
            return &wn[i];
    if (making && !making->h) {
        making->h = h;
        return making;
    }
    return 0;
}
static struct win *w_num(unsigned c, unsigned n)
{
    unsigned i;
    for (i = 0; i < NWIN; i++)
        if (wn[i].used && wn[i].win == n && wn[i].conn == c)
            return &wn[i];
    return 0;
}

static struct de ev;
static u8 asleep;                       /* dsp_wait wartet auf eine Nachricht */
static void event(struct win *w, unsigned type, short x, short y, u16 a, u16 b)
{
    struct conn *c = &cn[w->conn];
    unsigned k;
    if (!w->live)
        return;
    if (asleep) {                       /* geschickt, nicht gestellt: weckt nicht */
        asleep = 0;
        GuiPostMessage(w->h, 0, 0, 0);
    }
    ev.type = (u8)type;
    ev.win = w->win;
    ev.x = x;
    ev.y = y;
    ev.w = a;
    ev.h = b;
    if (type == DE_MOUSE && !a && c->last && c->last - 1 == (u16)(c->wr - 12) && (u16)(c->wr - c->rd) >= 12) {
        u8 __far *q = cq + w->conn * QSIZE;    /* nur bewegt: die vorige ersetzen */
        k = c->last - 1;
        if (q[k + 1 & QSIZE - 1] == ev.win && q[k + 3 & QSIZE - 1] == ev.buttons)
            c->wr = k;
    }
    q_put(c, &ev, sizeof(ev));
    c->last = type == DE_MOUSE && !a ? c->wr - 12 + 1 : 0;
}
static u8 mods(void)
{
    u8 m = (u8)(KbdShift() & 0x6F);
    return m & NKM_ALTGR ? m & ~(NKM_CTRL | NKM_ALT) : m;
}
static void place(struct win *w)
{
    struct win *o = w->owner ? &wn[w->owner - 1] : 0;
    ev.mods = ev.buttons = 0;
    if (w->flags & DW_POPUP && o)
        event(w, DE_PLACE, w->ox - o->ox, w->oy - o->oy, w->state, 0);
    else if (w->flags & DW_SCREEN)
        event(w, DE_PLACE, w->ox, w->oy, w->state, 0);
    else
        event(w, DE_PLACE, w->ox - EDGE, w->oy - EDGE - BAR, w->state, 0);
}

/* Klick bei t (0 = daneben): Klappmenues, die nicht dazugehoeren, zu */
static int kin(struct win *a, struct win *b)    /* b ueber a?               */
{
    for (;; a = &wn[a->owner - 1]) {
        if (a == b)
            return 1;
        if (!a->owner)
            return 0;
    }
}
static void popdown(struct win *t)
{
    struct win *w;
    for (w = wn; w < wn + NWIN; w++)
        if (w->used && w->flags & DW_POPUP && !(t && (kin(w, t) || kin(t, w))))
            event(w, DE_CLOSE, 0, 0, 0, 0);
}

/* ---- Farben, Pinsel ------------------------------------------------------ */
static u32 rgb(u32 c)                   /* RRGGBB <-> COLORREF               */
{
    return (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
}
#define NBRUSH   10
static struct { u32 c; HBRUSH b; } br[NBRUSH];
static unsigned brn;
static HBRUSH brush(u32 c)
{
    unsigned i;
    c &= 0xFFFFFFUL;
    for (i = 0; i < NBRUSH; i++)
        if (br[i].b && br[i].c == c)
            return br[i].b;
    i = brn;
    brn = (brn + 1) % NBRUSH;
    if (br[i].b)
        GuiDeleteObject(br[i].b);
    br[i].c = c;
    return br[i].b = GuiCreateSolidBrush(rgb(c));
}
static u32 groundof(struct win *w)
{
    return w->ground & DC_ROLE && (w->ground & 0xFF) < NCOLOR ?
           color[(unsigned)w->ground & 0xFF] : w->ground;
}
static void colors(void)
{
    unsigned i;
    for (i = 0; i < NCOLOR; i++)
        color[i] = rgb(GuiGetSysColor(i));
}
static void q_colors(struct conn *c)
{
    unsigned i;
    ev.mods = ev.buttons = 0;
    ev.x = ev.y = 0;
    ev.type = DE_COLOR;
    for (i = 0; i < NCOLOR; i++) {
        ev.win = (u8)i;
        ev.w = (u16)color[i];
        ev.h = (u16)(color[i] >> 16);
        q_put(c, &ev, sizeof(ev));
    }
}

/* ---- Zeichnen ------------------------------------------------------------ */
#define BITS     12288                  /* Platz fuer ein Bild               */
static u8 __far *px;                    /* BITS Byte                         */
static struct {
    u32 size, w, h;
    u16 planes, bpp;
    u32 comp, isize, xp, yp, used, imp;
    u32 pal[256];                       /* 00RRGGBB, so steht es im DIB      */
} bi;
static struct win *dw;                  /* hier wird gezeichnet              */

static int isect(RECT *r, const RECT *c)
{
    if (r->left < c->left) r->left = c->left;
    if (r->top < c->top) r->top = c->top;
    if (r->right > c->right) r->right = c->right;
    if (r->bottom > c->bottom) r->bottom = c->bottom;
    return r->left < r->right && r->top < r->bottom;
}
/* Rechteck, auf das Fenster und DM_CLIP gestutzt; 0 = nichts uebrig */
static int area(RECT *r, short x, short y, u16 w, u16 h)
{
    long k;
    RECT c;
    r->left = x;
    r->top = y;
    k = (long)x + w; r->right = k > 32000 ? 32000 : (short)k;
    k = (long)y + h; r->bottom = k > 32000 ? 32000 : (short)k;
    c.left = c.top = 0;
    c.right = dw->w;
    c.bottom = dw->hh;
    return isect(r, &c) && (dw->clip.left >= dw->clip.right || isect(r, &dw->clip));
}

/* Bild in px (Zeilen von unten, stride Byte) an x, y */
static void blit(short x, short y, u16 w, u16 h, unsigned bpp, unsigned stride, unsigned ncol, u32 rop)
{
    RECT r;
    unsigned nb = stride * h, nh = 40 + ncol * 4;
    if (!area(&r, x, y, w, h))
        return;
    bi.size = 40;
    bi.w = (u32)stride * 8 / bpp;       /* die Zeilen koennen breiter sein    */
    bi.h = h;
    bi.planes = 1;
    bi.bpp = bpp;
    bi.used = ncol;
    guii_room = nb + nh + 48;           /* passt es, kommt es ins Buendel    */
    if (rop == SRCCOPY)
        gb(GA_SetDIBitsToDevice, GA_NW_SetDIBitsToDevice, 1);
    else
        gb(GA_StretchDIBits, GA_NW_StretchDIBits, 1);
    guii_room = 300;
    gw(dw->dc);
    gw(r.left); gw(r.top);
    gw(r.right - r.left); gw(r.bottom - r.top);
    gw(r.left - x); gw(y + h - r.bottom);
    if (rop == SRCCOPY) {
        gw(0); gw(h);
    } else {
        gw(r.right - r.left); gw(r.bottom - r.top);
    }
    gfdat(px, nb);
    gfdat(&bi, nh);
    gw(0);
    if (rop != SRCCOPY) {
        gw(HIWORD(rop)); gw(LOWORD(rop));
    }
    gv();
}
/* schwarzweisses Bild in px: gesetzt = fg, sonst bg (DC_NONE: bleibt) */
static void mono(short x, short y, u16 w, u16 h, unsigned stride, u32 fg, u32 bg)
{
    if (!(bg & DC_NONE)) {
        bi.pal[0] = bg;
        bi.pal[1] = fg & 0xFFFFFFUL;
        blit(x, y, w, h, 1, stride, 2, SRCCOPY);
        return;
    }
    bi.pal[0] = 0xFFFFFFUL;
    bi.pal[1] = 0;
    blit(x, y, w, h, 1, stride, 2, SRCAND);
    if (fg & 0xFFFFFFUL) {
        bi.pal[0] = 0;
        bi.pal[1] = fg & 0xFFFFFFUL;
        blit(x, y, w, h, 1, stride, 2, SRCPAINT);
    }
}
static void fill(short x, short y, u16 w, u16 h, u32 c)
{
    RECT r;
    if (area(&r, x, y, w, h))
        GuiFillRect(dw->dc, &r, brush(c));
}

/* Text in AT Sans: als Bild, damit er so breit ist, wie das Programm rechnet */
static void label(short x, short y, const u8 *s, u32 fg, u32 bg, unsigned bold)
{
    const u8 __far *wd = (const u8 __far *)ui_width + bold * 256;
    const u16 __far *gl = (const u16 __far *)ui_glyph + bold * 256 * UI_H;
    RECT r;
    long n = 0;
    unsigned i, k, st, at, g, sft, b;
    const u8 *p;
    for (p = s; *p; p++)
        n += wd[*p];
    if (!n || !area(&r, x, y, n > 32000 ? 32000 : (u16)n, UI_H))
        return;
    for (; *s && x + wd[*s] <= r.left; s++)
        x += wd[*s];
    for (n = 0, p = s; *p && x + n < r.right; p++)
        n += wd[*p];
    k = (unsigned)n;
    st = (k + 47) / 32 * 4;             /* ein Zeichen darf ueberstehen      */
    if (st * UI_H > BITS)
        return;
    for (i = 0; i < st * UI_H; i += 2)
        *(u16 __far *)(px + i) = 0;
    for (at = 0; s < p; at += wd[*s++]) {
        const u16 __far *q = gl + *s * UI_H;
        u8 __far *d = px + st * (UI_H - 1) + (at >> 3);
        sft = at & 7;
        for (i = 0; i < UI_H; i++, d -= st) {
            g = q[i];
            if (!g)
                continue;
            b = g >> sft;
            d[0] |= (u8)(b >> 8);
            d[1] |= (u8)b;
            if (sft)
                d[2] |= (u8)(g << 8 - sft);
        }
    }
    mono(x, y, k, UI_H, st, fg, bg);
}
static void text(short x, short y, const char *s, u32 fg, u32 bg)
{
    RECT r;
    unsigned n = slen(s), k;
    if (n > 1000 || !n || !area(&r, x, y, n * 8, 16))
        return;
    if (x < r.left) {
        k = (r.left - x) / 8;
        s += k;
        x += k * 8;
        n -= k;
    }
    k = (r.right - x + 7) / 8;
    if (n > k)
        n = k;
    GuiSelectObjectB(dw->dc, fixed);
    GuiSetTextColor(dw->dc, rgb(fg));
    GuiSetBkMode(dw->dc, bg & DC_NONE ? TRANSPARENT : OPAQUE);
    if (!(bg & DC_NONE))
        GuiSetBkColor(dw->dc, rgb(bg));
    for (; n; n -= k, s += k, x += k * 8) {
        k = n > 200 ? 200 : n;
        GuiTextOut(dw->dc, x, y, s, k);
    }
}

static const u32 vga[16] = {
    0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080, 0xC0C0C0,
    0x808080, 0xFF0000, 0x00FF00, 0xFFFF00, 0x0000FF, 0xFF00FF, 0x00FFFF, 0xFFFFFF };
static void icon(short x, short y, const struct symbol *s)
{
    unsigned r, i, m, v;
    for (r = 0; r < 32; r++)
        for (i = 0; i < 4; i++)
            px[(31 - r) * 4 + i] = s->mask[r * 4 + i];
    bi.pal[0] = 0;
    bi.pal[1] = 0xFFFFFFUL;
    blit(x, y, 32, 32, 1, 4, 2, SRCAND);
    for (r = 0; r < 32; r++)
        for (i = 0; i < 16; i++) {
            m = s->mask[r * 4 + (i >> 2)] << (i & 3) * 2;
            v = s->px[r * 16 + i];
            if (m & 0x80) v &= 0x0F;
            if (m & 0x40) v &= 0xF0;
            px[(31 - r) * 16 + i] = (u8)v;
        }
    for (i = 0; i < 16; i++)
        bi.pal[i] = vga[i];
    blit(x, y, 32, 32, 4, 16, 16, SRCPAINT);
}

static int runs(const struct dm_runs *o, unsigned n)
{
    const u8 *d = (const u8 *)(o + 1), *e = d + o->n;
    const u32 *pal;
    unsigned st = o->w + 3 & ~3, band, r = 0, i, k = 0, one = 0, c = 0, rows;
    u8 __far *q;
    if (!o->w || o->w > RUNS_W || !o->colors || o->colors > 256 || o->n > n ||
        (o->n + 3 & ~3) + (u32)o->colors * 4 > n)
        return 0;
    pal = (const u32 *)(d + (o->n + 3 & ~3));
    for (i = 0; i < o->colors; i++)
        bi.pal[i] = pal[i];
    for (band = BITS / st; r < o->h; r += rows) {
        rows = o->h - r < band ? o->h - r : band;
        for (i = rows; i--; ) {
            unsigned x = o->w, m;
            q = px + i * st;
            while (x) {
                if (!k) {
                    if (e - d < 2)
                        return 0;
                    c = *d++;
                    one = c < 0x80;
                    k = one ? c + 1 : c - 0x7E;
                    if (one && (unsigned)(e - d) < k)
                        return 0;
                    if (!one)
                        c = *d++;
                    if (!one && c >= o->colors)
                        return 0;
                }
                m = k < x ? k : x;
                k -= m;
                x -= m;
                if (one)
                    while (m--) {
                        if (*d >= o->colors)
                            return 0;
                        *q++ = *d++;
                    }
                else
                    while (m--)
                        *q++ = (u8)c;
            }
        }
        blit(o->x, o->y + r, o->w, rows, 8, st, o->colors, SRCCOPY);
    }
    return 1;
}

static void image(const struct dm_image *o)
{
    const u8 *s = (const u8 *)(o + 1);
    unsigned st = o->w * 3 + 3 & ~3, i, k;
    for (i = o->h; i--; ) {
        u8 __far *q = px + i * st;
        for (k = o->w; k--; s += 4) {
            *q++ = s[0];
            *q++ = s[1];
            *q++ = s[2];
        }
    }
    blit(o->x, o->y, o->w, o->h, 24, st, 0, SRCCOPY);
}

static struct win *moving;
static RECT moved, around;
static void copy(const struct dm_copy *o)
{
    RECT s, d;
    struct conn *c = &cn[dw->conn];
    u8 __far *q = cq + dw->conn * QSIZE;
    short dx = o->dx - o->sx, dy = o->dy - o->sy;
    u16 at;
    if (!area(&d, o->dx, o->dy, o->w, o->h))
        return;
    s.left = d.left - dx; s.right = d.right - dx;
    s.top = d.top - dy; s.bottom = d.bottom - dy;
    if (s.left < 0) s.left = 0;
    if (s.top < 0) s.top = 0;
    if (s.right > (short)dw->w) s.right = dw->w;
    if (s.bottom > (short)dw->hh) s.bottom = dw->hh;
    d.left = s.left + dx; d.right = s.right + dx;
    d.top = s.top + dy; d.bottom = s.bottom + dy;
    if (s.left >= s.right || s.top >= s.bottom)
        return;
    if (s.left < d.right && d.left < s.right && s.top < d.bottom && d.top < s.bottom) {
        /* beides zusammen rollen: in diesem Rechteck kommt genau d an. Den frei
           gewordenen Streifen zeichnet das Programm selbst (moved: WM_PAINT) */
        moved = d;
        if (s.left > d.left) s.left = d.left;
        if (s.top > d.top) s.top = d.top;
        if (s.right < d.right) s.right = d.right;
        if (s.bottom < d.bottom) s.bottom = d.bottom;
        around = s;
        GuiScrollWindow(dw->h, dx, dy, &s, 0);
        moving = dw;
        GuiUpdateWindow(dw->h);
        GuiFlush();
        moving = 0;
    } else {
        GuiInvalidateRect(dw->h, &d, 1); /* weit weg: neu zeichnen lassen    */
        return;
    }
    /* ein DE_EXPOSE, das noch nicht abgeholt ist, gilt der alten Stelle */
    for (at = c->rd; at != c->wr && !((c->wr - at) % 12) && c->wr - at >= 12; at += 12)
        if (q[at & QSIZE - 1] == DE_EXPOSE && q[at + 1 & QSIZE - 1] == dw->win) {
            ev.mods = ev.buttons = 0;
            event(dw, DE_EXPOSE, d.left, d.top, d.right - d.left, d.bottom - d.top);
            break;
        }
}

/* ---- Fenster anlegen, schliessen ----------------------------------------- */
static const char cls[] = "FAPI32";

static void w_size(struct win *w, short x, short y, u16 cw, u16 ch, int move)
{
    RECT a, b;                          /* x, y: Ecke des Inhalts            */
    short dx, dy;
    GuiGetWindowRect(w->h, &a);
    GuiGetClientRect(w->h, &b);
    dx = a.right - a.left - b.right;
    dy = a.bottom - a.top - b.bottom;
    if (!move) {
        x = a.left;
        y = a.top;
    } else {
        x -= w->ox - a.left;
        y -= w->oy - a.top;
    }
    if (!cw) cw = b.right;
    if (!ch) ch = b.bottom;
    if (x + (short)cw + dx > (short)sw) x = sw - cw - dx;
    if (y + (short)ch + dy > (short)sh) y = sh - ch - dy;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    GuiSetWindowPos(w->h, 0, x, y, cw + dx, ch + dy, SWP_NOZORDER | SWP_NOACTIVATE);
    GuiFlush();
}

static void origin(struct win *w)
{
    POINT p;
    RECT r;
    p.x = p.y = 0;
    GuiClientToScreen(w->h, &p);
    GuiGetClientRect(w->h, &r);
    w->ox = p.x;
    w->oy = p.y;
    w->w = r.right;
    w->hh = r.bottom;
}

/* Ende der Oberflaeche: das 7.x-Programm kann erst nach der Rueckkehr
   antworten. Darum lehnt es ab, und geht es danach von selbst, ohne etwas zu
   fragen, beendet dsp_end die Oberflaeche doch */
static u8 leaving;
static int w_open(unsigned cno, unsigned num, const struct dm_open *o, char *title)
{
    struct win *w, *ow = o->owner ? w_num(cno, o->owner) : 0;
    u32 st = WS_CAPTION | WS_SYSMENU;
    short x = CW_USEDEFAULT, y = 0, cw = o->w, ch = o->h;
    unsigned i, show = SW_SHOWNORMAL;
    if (w_num(cno, num))
        return 0;
    for (w = wn; w->used; )
        if (++w == wn + NWIN)
            return 0;
    for (i = 0; i < sizeof(*w); i++)
        ((u8 *)w)[i] = 0;
    w->used = 1;
    w->win = (u8)num;
    w->conn = (u8)cno;
    w->flags = (u8)o->flags;
    w->ground = o->ground;
    w->owner = ow ? (u8)(ow - wn + 1) : 0;
    if (w->flags & DW_SCREEN) {
        st = WS_POPUP;
        x = y = 0;
        cw = sw;
        ch = sh;
    } else if (w->flags & DW_POPUP) {
        if (!ow) {
            w->used = 0;
            return 0;
        }
        st = WS_POPUP;
        show = SW_SHOWNOACTIVATE;
        x = ow->ox + o->x;
        y = ow->oy + o->y;
        if (x + cw > (short)sw) x = sw - cw;
        if (y + ch > (short)sh) y = sh - ch;
        if (x < 0) x = 0;
        if (y < 0) y = 0;
    } else {
        if (w->flags & DW_MODAL)
            st |= WS_POPUP;
        else
            st |= WS_MINIMIZEBOX;
        if (w->flags & DW_SIZEABLE)
            st |= WS_THICKFRAME | WS_MAXIMIZEBOX;
    }
    GuiOemToAnsi(title, title);
    making = w;
    w->h = GuiCreateWindow(w->flags & DW_SCREEN ? WS_EX_TOPMOST : 0L, cls, title, st, x, y, cw, ch,
                           ow ? ow->h : 0, 0, 0);
    making = 0;
    if (!w->h) {
        w->used = 0;
        return 0;
    }
    w->dc = GuiGetDC(w->h);
    origin(w);
    if (!(w->flags & (DW_POPUP | DW_SCREEN))) {
        x = o->x + EDGE;
        y = o->y + EDGE + BAR;
        if (w->flags & DW_MODAL && ow && !(w->flags & DW_PLACE)) {
            x = ow->ox + ((short)ow->w - cw) / 2;
            y = ow->oy + ((short)ow->hh - ch) / 2;
        }
        w_size(w, x, y, cw, ch, w->flags & (DW_PLACE | DW_MODAL));
        origin(w);
    }
    if (w->flags & DW_MODAL && ow)
        GuiEnableWindow(ow->h, 0);
    if (w->flags & DW_BIG)
        show = SW_SHOWMAXIMIZED;
    else if (w->flags & DW_SYMBOL)
        show = SW_SHOWMINIMIZED;
    w->live = 1;
    ev.mods = ev.buttons = 0;
    if (w->w != o->w || w->hh != o->h)
        event(w, DE_SIZE, 0, 0, w->w, w->hh);
    place(w);
    GuiShowWindow(w->h, show);
    if (leaving && !(w->flags & DW_POPUP)) {
        leaving = 0;                    /* es fragt: die Frage nach vorn     */
        GuiSetActiveWindow(w->h);
    }
    GuiUpdateWindow(w->h);
    return 1;
}

static void w_close(struct win *w)
{
    struct win *v, *o = w->owner ? &wn[w->owner - 1] : 0;
    int other = 0;
    w->live = 0;
    for (v = wn; v < wn + NWIN; v++)    /* was daran haengt, geht mit        */
        if (v->used && v != w && v->owner == (u8)(w - wn + 1))
            w_close(v);
        else if (v->used && v != w && v->flags & DW_MODAL && v->owner == w->owner)
            other = 1;
    if (w->flags & DW_MODAL && o && !other) {
        GuiEnableWindow(o->h, 1);
        GuiSetActiveWindow(o->h);
    }
    GuiReleaseDC(w->h, w->dc);
    GuiDestroyWindow(w->h);
    w->used = 0;
}

/* ---- Nachrichten --------------------------------------------------------- */
static void m_mouse(struct win *w, WORD m, WORD wp, short x, short y, int wheel)
{
    u8 b = (u8)(wp & 3 | (wp & 0x10 ? 4 : 0));
    if (b & ~btn) {
        popdown(w);
        if (!btn)
            GuiSetCapture(w->h);
    }
    if (btn && !b)
        GuiReleaseCapture();
    btn = b;
    ev.mods = mods();
    ev.buttons = b;
    event(w, DE_MOUSE, x, y, (u16)wheel, 0);
    m = m;
}

static long proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct win *w = w_of(h);
    PAINTSTRUCT ps;
    MSG c;
    unsigned scan;
    if (!w)
        return GuiDefWindowProc(h, m, wp, lp);
    ev.mods = ev.buttons = 0;
    switch (m) {
    case WM_ERASEBKGND:
        return 1;                       /* WM_PAINT fuellt selbst            */
    case WM_PAINT:
        GuiBeginPaint(h, &ps);
        if (GuiIsIconic(h)) {
            HDC alt = w->dc;
            u16 aw = w->w, ah = w->hh;
            if (has_sym) {
                w->dc = ps.hdc;
                w->w = w->hh = 36;
                dw = w;
                icon(2, 2, &sym);
                w->dc = alt;
                w->w = aw;
                w->hh = ah;
            }
        } else if (w == moving && ps.rcPaint.left >= around.left && ps.rcPaint.top >= around.top &&
                   ps.rcPaint.right <= around.right && ps.rcPaint.bottom <= around.bottom &&
                   (ps.rcPaint.left >= moved.right || ps.rcPaint.right <= moved.left ||
                    ps.rcPaint.top >= moved.bottom || ps.rcPaint.bottom <= moved.top)) {
            ;                           /* DM_COPY: das macht das Programm   */
        } else {
            GuiFillRect(ps.hdc, &ps.rcPaint, brush(groundof(w)));
            if (ps.rcPaint.left < ps.rcPaint.right)
                event(w, DE_EXPOSE, ps.rcPaint.left, ps.rcPaint.top,
                      ps.rcPaint.right - ps.rcPaint.left, ps.rcPaint.bottom - ps.rcPaint.top);
        }
        GuiEndPaint(h, &ps);
        return 0;
    case WM_SIZE:
        w->state = wp == 1 ? DS_SYMBOL : wp == 2 ? DS_BIG : DS_NORMAL;
        if (wp != 1 && (w->w != LOWORD(lp) || w->hh != HIWORD(lp))) {
            w->w = LOWORD(lp);
            w->hh = HIWORD(lp);
            event(w, DE_SIZE, 0, 0, w->w, w->hh);
        }
        place(w);
        return 0;
    case WM_MOVE:
        if (!GuiIsIconic(h)) {
            w->ox = (short)LOWORD(lp);
            w->oy = (short)HIWORD(lp);
            place(w);
        }
        return 0;
    case WM_CLOSE:
        event(w, DE_CLOSE, 0, 0, 0, 0);
        return 0;
    case WM_QUERYENDSESSION:            /* erst fragen, ob etwas zu sichern ist */
        if (w->owner)
            return 1;
        leaving = 1;
        event(w, DE_CLOSE, 0, 0, 0, 0);
        return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        event(w, DE_FOCUS, 0, 0, m == WM_SETFOCUS, 0);
        if (m == WM_KILLFOCUS && !(w->flags & DW_POPUP))
            popdown(0);
        return 0;
    case WM_NCLBUTTONDOWN:
    case WM_NCRBUTTONDOWN:
        popdown(0);
        break;
    case WM_MOUSEACTIVATE:
        if (w->flags & DW_POPUP)
            return 3;                   /* MA_NOACTIVATE                     */
        break;
    case WM_SYSCOLORCHANGE:
        colors();
        if (w->live) {
            q_colors(&cn[w->conn]);
            ev.win = 0;
            ev.type = DE_LOOK;
            ev.w = ev.h = 0;
            q_put(&cn[w->conn], &ev, sizeof(ev));
        }
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN: case WM_MBUTTONUP:
        m_mouse(w, m, wp, (short)LOWORD(lp), (short)HIWORD(lp), 0);
        return 0;
    case WM_MOUSEWHEEL:
        ev.mods = mods();
        ev.buttons = btn;
        event(w, DE_MOUSE, (short)LOWORD(lp) - w->ox, (short)HIWORD(lp) - w->oy, (short)wp / 120, 0);
        return 0;
    case WM_CONTEXTMENU:
        return 0;
    case WM_SYSKEYDOWN:
    case WM_KEYDOWN:
        leaving = 0;
        scan = HIWORD(lp) & 0x7F;
        if (m == WM_SYSKEYDOWN && (wp == VK_F4 || wp == VK_SPACE || wp == VK_TAB || wp == VK_ESCAPE))
            break;                      /* Alt+F4 usw.: Oberflaeche          */
        keyed = wp != VK_MENU;
        if (wp == VK_MENU || wp == VK_SHIFT || wp == VK_CONTROL)
            scan |= 0x80;               /* allein kein Zeichen               */
        c.wParam = 0;
        if (!(scan & 0x80)) {
            char t[2];
            c.hwnd = h;
            c.message = m;
            c.wParam = wp;
            c.lParam = lp;
            c.time = 0;
            c.pt.x = c.pt.y = 0;
            GuiTranslateMessage(&c);
            if (GuiPeekMessage(&c, h, WM_CHAR, WM_SYSCHAR, PM_REMOVE) &&
                (c.message == WM_CHAR || c.message == WM_SYSCHAR) && m == WM_KEYDOWN) {
                t[0] = (char)c.wParam;
                t[1] = 0;
                GuiAnsiToOem(t, t);
                c.wParam = (u8)t[0];
            } else
                c.wParam = 0x100 | scan;
        }
        ev.mods = mods();
        event(w, DE_KEY, 0, 0, c.wParam, scan & 0x7F);
        return 0;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        ev.mods = mods();
        event(w, DE_KEY, 0, 0, 0, HIWORD(lp) & 0x7F | 0x100);
        if (wp == VK_MENU && !keyed)
            event(w, DE_KEY, 0, 0, NKK_ALT, 0x38);
        keyed = 1;
        return 0;
    case WM_CHAR:
    case WM_SYSCHAR:
        if (m == WM_SYSCHAR && wp == ' ')
            break;                      /* Systemmenue                       */
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static void disp(MSG *m)
{
    if (!m->hwnd)
        return;                         /* unsere Uhr                        */
    if (m->message == WM_SYSKEYDOWN && m->wParam == VK_SPACE)
        GuiTranslateMessage(m);
    GuiDispatchMessage(m);
}

static int pump(void)                   /* was da ist; 0 = nichts            */
{
    MSG m;
    unsigned n = 0;
    while (n < 24 && GuiPeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
        disp(&m);
        n++;
    }
    return n;
}

int dsp_ready(unsigned c)
{
    if (cn[c].rd == cn[c].wr && !cn[c].dead && !c)
        pump();
    return cn[c].rd != cn[c].wr || cn[c].dead;
}

void dsp_wait(u32 ms)
{
    MSG m;
    WORD t = 0;
    BOOL got;
    if (!ms)
        return;
    if (ms != NK_FOREVER)
        t = GuiSetTimer(0, 1, ms > 60000UL ? 60000U : ms < 10 ? 10 : (WORD)ms);
    asleep = 1;
    got = GuiGetMessage(&m, 0, 0, 0);
    asleep = 0;
    if (got)
        disp(&m);
    if (t)
        GuiKillTimer(0, t);
}

/* ---- Auftraege ----------------------------------------------------------- */
static u8 rec[DM_MAX];

static void answer(struct conn *c, u32 count, u32 total, const void *p, unsigned n)
{
    struct dm_data d;
    d.count = count;
    d.total = total;
    d.n = n;
    q_put(c, &d, sizeof(d));
    if (n)
        q_put(c, p, n);
}

/* n Byte von Stelle at eines Bereichs mit total Byte */
static u8 piece[DM_PIECE];
static unsigned part(u32 at, u32 total)
{
    return at >= total ? 0 : total - at > DM_PIECE ? DM_PIECE : (unsigned)(total - at);
}
static void clip_get(struct conn *c, u32 at, u32 kind)
{
    WORD fmt = kind == DK_DIB ? CF_DIB : CF_OEMTEXT;
    unsigned n, i;
    u32 total, k;
    if (kind > DK_DIB || !GuiOpenClipboard(wn[0].used ? wn[0].h : 0)) {
        answer(c, 1, 0, 0, 0);
        return;
    }
    total = GuiGetClipboardSize(fmt);
    if (total && kind == DK_TEXT) {     /* bis zur Null                      */
        if (!at) {
            for (k = 0; k < total; k += n) {
                n = GuiGetClipboardData(fmt, k, piece, part(k, total));
                for (i = 0; i < n && piece[i]; i++)
                    ;
                if (i < n || !n) {
                    total = k + i;
                    break;
                }
            }
            c->text = total;
        }
        total = c->text;
    }
    n = part(at, total);
    if (n)
        n = GuiGetClipboardData(fmt, at, piece, n);
    GuiCloseClipboard();
    answer(c, 1, total, piece, n);
}
static int clip_put(struct conn *c, const struct dm_put *p, unsigned n)
{
    WORD fmt = p->kind == DK_DIB ? CF_DIB : CF_OEMTEXT;
    u32 total = p->total + (fmt == CF_OEMTEXT);
    if (p->kind > DK_DIB || p->total > 0x100000UL)
        return 0;
    if (!p->at) {
        c->put = 0;
        c->putn = 0;
        if (!GuiOpenClipboard(wn[0].used ? wn[0].h : 0))
            return 1;
        GuiEmptyClipboard();
        c->putn = p->total + 1;
    }
    if (!c->putn || p->at != c->put || p->total + 1 != c->putn)
        return 1;
    if (n > p->total - p->at)
        n = (unsigned)(p->total - p->at);
    if (n)
        GuiSetClipboardPart(fmt, total, p->at, p + 1, n);
    c->put += n;
    if (c->put == p->total) {
        if (fmt == CF_OEMTEXT)
            GuiSetClipboardPart(fmt, total, c->put, "", 1);
        GuiCloseClipboard();
        c->putn = 0;
    }
    return 1;
}

/* ein Satz; b = Rumpf mit n Byte. 0 = falsch, die Verbindung endet */
static int order(unsigned cno, const struct dm *m, u8 *b, unsigned n)
{
    struct conn *c = &cn[cno];
    u32 *q = (u32 *)b;
#define NEED(t) if (n < sizeof(struct t)) return 0
    switch (m->op) {
    case DM_OPEN:
        NEED(dm_open);
        if (n == sizeof(struct dm_open) || b[n - 1])
            return 0;
        return w_open(cno, m->win, (struct dm_open *)b, (char *)b + sizeof(struct dm_open));
    case DM_PUT:
        NEED(dm_put);
        return clip_put(c, (struct dm_put *)b, n - sizeof(struct dm_put));
    case DM_GET:
        if (n < 8)
            return 0;
        clip_get(c, q[0], q[1]);
        return 1;
    case DM_FONT:
        if (n < 8 || q[1] > DF_BOLD)
            return 0;
        if (q[1] != DF_FIXED) {
            unsigned i, k = part(q[0], 256 * UI_H * 2);
            const u8 __far *s = (const u8 __far *)(ui_glyph + (q[1] == DF_BOLD ? 256 * UI_H : 0));
            for (i = 0; i < k; i++)
                piece[i] = s[(unsigned)q[0] + i];
            answer(c, 0, 256 * UI_H * 2, piece, k);
        } else
            answer(c, 0, 0, 0, 0);
        return 1;
    case DM_TASKS:
        answer(c, 0, 0, 0, 0);
        return 1;
    case DM_ASK: {
        struct dm_set *s = (struct dm_set *)piece;
        unsigned i;
        for (i = 0; i < sizeof(*s); i++)
            piece[i] = 0;
        for (i = 0; i < NCOLOR; i++)
            s->color[i] = color[i];
        s->click_ms = clicks;
        answer(c, 0, sizeof(*s), piece, sizeof(*s));
        return 1;
    }
    }
    dw = w_num(cno, m->win);
    if (!dw)
        return 1;                       /* gibt es nicht mehr                */
    switch (m->op) {
    case DM_CLOSE:
        w_close(dw);
        return 1;
    case DM_TITLE:
        if (!n || b[n - 1])
            return 0;
        GuiOemToAnsi((char *)b, (char *)b);
        GuiSetWindowText(dw->h, (char *)b);
        return 1;
    case DM_FILL: {
        struct dm_fill *o = (struct dm_fill *)b;
        NEED(dm_fill);
        fill(o->x, o->y, o->w, o->h, o->color);
        return 1;
    }
    case DM_TEXT: {
        struct dm_text *o = (struct dm_text *)b;
        NEED(dm_text);
        if (n == sizeof(*o) || b[n - 1] || o->font > DF_BOLD)
            return 0;
        if (o->font == DF_FIXED)
            text(o->x, o->y, (char *)(o + 1), o->fg, o->bg);
        else
            label(o->x, o->y, (u8 *)(o + 1), o->fg, o->bg, o->font == DF_BOLD);
        return 1;
    }
    case DM_MONO: {
        struct dm_mono *o = (struct dm_mono *)b;
        unsigned s, st, i, k;
        NEED(dm_mono);
        s = (o->w + 7) / 8;
        if (o->w > 16384 || (u32)s * o->h > n - sizeof(*o))
            return 0;
        st = s + 3 & ~3;
        b += sizeof(*o);
        if (!o->w || !o->h || (u32)st * o->h > BITS)
            return 1;
        for (i = o->h; i--; )
            for (k = 0; k < s; k++)
                px[i * st + k] = *b++;
        mono(o->x, o->y, o->w, o->h, st, o->fg, o->bg);
        return 1;
    }
    case DM_IMAGE: {
        struct dm_image *o = (struct dm_image *)b;
        NEED(dm_image);
        if ((u32)o->w * o->h > (n - sizeof(*o)) / 4)
            return 0;
        if (o->w && o->h)
            image(o);
        return 1;
    }
    case DM_RUNS:
        NEED(dm_runs);
        return runs((struct dm_runs *)b, n - sizeof(struct dm_runs));
    case DM_COPY:
        NEED(dm_copy);
        copy((struct dm_copy *)b);
        return 1;
    case DM_CLIP: {
        struct dm_clip *o = (struct dm_clip *)b;
        NEED(dm_clip);
        dw->clip.left = dw->clip.right = 0;
        if (o->w) {
            dw->clip.left = o->x;
            dw->clip.top = o->y;
            dw->clip.right = o->x + (o->w > 8192 ? 8192 : o->w);
            dw->clip.bottom = o->y + (o->h > 8192 ? 8192 : o->h);
        }
        return 1;
    }
    case DM_INVERT: {
        struct dm_clip *o = (struct dm_clip *)b;
        RECT r;
        NEED(dm_clip);
        if (area(&r, o->x, o->y, o->w, o->h))
            GuiInvertRect(dw->dc, &r);
        return 1;
    }
    case DM_ICON: {
        struct dm_icon *o = (struct dm_icon *)b;
        NEED(dm_icon);
        if (o->x != DI_OWN)
            icon(o->x, o->y, &o->s);
        else if (!has_sym) {
            for (n = 0; n < sizeof(sym); n++)
                ((u8 *)&sym)[n] = ((u8 *)&o->s)[n];
            has_sym = 1;
            if (dw->state == DS_SYMBOL)
                GuiInvalidateRect(dw->h, 0, 1);
        }
        return 1;
    }
    case DM_STATE:
        if (n < 4)
            return 0;
        if (q[0] == DS_FRONT)
            GuiSetActiveWindow(dw->h);
        else if (q[0] <= DS_BIG && (u8)q[0] != dw->state)
            GuiShowWindow(dw->h, q[0] == DS_SYMBOL ? SW_MINIMIZE :
                          q[0] == DS_BIG ? SW_SHOWMAXIMIZED : SW_RESTORE);
        return 1;
    case DM_PLACE: {
        struct dm_clip *o = (struct dm_clip *)b;
        NEED(dm_clip);
        if (dw->state == DS_NORMAL)
            w_size(dw, o->x + EDGE, o->y + EDGE + BAR, o->w, o->h, o->x != DI_OWN);
        return 1;
    }
    case DM_JOURNAL:
    case DM_PLAY:                       /* Makrorecorder: der der 6.x        */
        ev.mods = ev.buttons = 0;
        event(dw, DE_JEND, 0, 0, JR_BUSY, 0);
        return 1;
    }
    return 1;                           /* DM_SIZED, DM_STAY, Einstellungen  */
}

long dsp_write(unsigned c, u32 p, u32 len)
{
    u32 done = 0;
    unsigned n, k;
    struct dm *m;
    if (cn[c].dead)
        return NK_E_PIPE;
    while (done < len) {
        n = len - done > sizeof(rec) ? sizeof(rec) : (unsigned)(len - done);
        if (f_in(rec, p + done, n, 0))
            return NK_E_PTR;
        for (k = 0; n - k >= sizeof(*m); k += m->len) {
            m = (struct dm *)(rec + k);
            if (m->len < sizeof(*m) || m->len & 3 || m->len > DM_MAX || m->len > len - done - k)
                goto falsch;
            if (m->len > n - k)
                break;                  /* der Rest beim naechsten Mal       */
            if (!order(c, m, rec + k + sizeof(*m), m->len - sizeof(*m)))
                goto falsch;
        }
        if (!k)
            goto falsch;
        done += k;
    }
    GuiFlush();
    return (long)done;
falsch:
    cn[c].dead = 1;
    return NK_E_PIPE;
}

long dsp_read(unsigned c, u32 p, u32 len)
{
    struct conn *q = &cn[c];
    unsigned n, k, at;
    while (!dsp_ready(c)) {
        if (c)                          /* Antworten stehen gleich da        */
            return 0;
        dsp_wait(NK_FOREVER);
    }
    n = q->wr - q->rd;
    if (n > len)
        n = (unsigned)len;
    for (k = 0; k < n; k += at) {
        at = QSIZE - (q->rd & QSIZE - 1);
        if (at > n - k)
            at = n - k;
        if (f_out(p + k, (void *)(FP_OFF(cq) + c * QSIZE + (q->rd & QSIZE - 1)), at, FP_SEG(cq)))
            return k ? (long)k : NK_E_PTR;
        q->rd += at;
    }
    return (long)n;
}

int dsp_connect(void)
{
    unsigned c;
    for (c = 0; c < NCONN && cn[c].used; c++)
        ;
    if (c == NCONN)
        return -1;
    cn[c].used = 1;
    cn[c].dead = 0;
    cn[c].rd = cn[c].wr = cn[c].last = 0;
    cn[c].putn = 0;
    if (!c)
        q_colors(&cn[c]);
    ev.mods = ev.buttons = ev.win = 0;
    ev.x = ev.y = 0;
    ev.type = DE_CLICKS;
    ev.w = clicks;
    ev.h = 0;
    q_put(&cn[c], &ev, sizeof(ev));
    ev.type = DE_SCREEN;
    ev.w = sw;
    ev.h = sh;
    q_put(&cn[c], &ev, sizeof(ev));
    return (int)c;
}

void dsp_shut(unsigned c)
{
    unsigned i;
    for (i = 0; i < NWIN; i++)
        if (wn[i].used && wn[i].conn == c)
            w_close(&wn[i]);
    if (cn[c].putn)
        GuiCloseClipboard();
    cn[c].used = 0;
}

int dsp_init(const char *name)
{
    unsigned s;
    if (!GuiInit(name))
        return 0;
    s = DosAllocSeg(BITS);
    if (FAPI_FAILED(s))
        return 0;
    px = MK_FP(s, 0);
    s = DosAllocSeg(NCONN * QSIZE);
    if (FAPI_FAILED(s))
        return 0;
    cq = MK_FP(s, 0);
    sw = GuiGetSystemMetrics(SM_CXSCREEN);
    sh = GuiGetSystemMetrics(SM_CYSCREEN);
    clicks = GuiGetDoubleClickTime();
    fixed = GuiGetStockObject(OEM_FIXED_FONT);
    colors();
    GuiRegisterClass(cls, proc, CS_HREDRAW | CS_VREDRAW | 0x20, 0, 0, 0);  /* eigener DC */
    return 1;
}
void dsp_end(void)
{
    if (leaving)
        GuiExitWindows();
}
void dsp_say(const char *t)
{
    GuiMessageBox(0, t, "AT-DOS", MB_OK | MB_ICONEXCLAMATION);
}
