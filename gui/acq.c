/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * acq.c - Auftragsliste fuer die 2D-Einheit (DDI_LIST, docs/DDI.md)
 *
 * Die Karte zeichnet Flaechen, Text und Bitmaps selbst (6.7), statt dass
 * die Oberflaeche die fertigen Bildpunkte aus dem Schattenbild ueber den
 * Bus kopiert. Die Auftraege sammeln sich hier und gehen mit einem Treiber-
 * aufruf hinaus - vor jedem anderen Zugriff auf die Karte (acc_sync) und am
 * Ende jeder Runde der Hauptschleife (gdi_flush in gdi.c).
 */
#include "gui.h"
#include "../include/fapi_abi.h"
#include "acq.h"
#include "ttf.h"

#define QMAX 2048
BYTE acq_on;                            /* Karte kann DDI_LIST            */
WORD acq_n;                             /* belegte Byte                   */
BYTE acq_buf[QMAX];
static WORD acq_m;                      /* Anfang der letzten Bitmap      */

/* Platz fuer n Byte, sonst erst abschicken */
static BYTE *room(WORD n)
{
    BYTE *p;
    if (acq_n + n > QMAX)
        acq_send();
    p = acq_buf + acq_n;
    acq_n += n;
    return p;
}

void acq_fill(short x, short y, short w, short h, DWORD c, BYTE rop)
{
    struct ddi_lfill *f = (struct ddi_lfill *)room(sizeof(struct ddi_lfill));
    f->art = DDIL_FILL;
    f->fl = rop;
    f->x = x; f->y = y; f->w = w; f->h = h;
    f->c = c;
}

/* schraege Linie (nur mit DDIC_LINE), alles ausser art */
void acq_line(const struct ddi_lline FAR *l)
{
    struct ddi_lline *f = (struct ddi_lline *)room(sizeof(struct ddi_lline));
    fmemcpy((void FAR *)f, l, sizeof(struct ddi_lline));
    f->art = DDIL_LINE;
}

/* Kopie im Bild, r = Verknuepfung (DDL_ROP), nur mit DDIC_ROP */
void acq_copy(short sx, short sy, short dx, short dy, short w, short h, BYTE r)
{
    struct ddi_lcopy *f = (struct ddi_lcopy *)room(sizeof(struct ddi_lcopy));
    f->art = DDIL_COPY;
    f->fl = r;
    f->sx = sx; f->sy = sy; f->dx = dx; f->dy = dy; f->w = w; f->h = h;
}

/* farbige Bitmap: -> Platz fuer h Zeilen zu st Byte (ganze Doppelworte,
   zusammen hoechstens ACQ_BITS) */
BYTE *acq_bits(short x, short y, short w, short h, WORD st)
{
    struct ddi_lcolor *m = (struct ddi_lcolor *)room(sizeof(struct ddi_lcolor) + st * (WORD)h);
    m->art = DDIL_COLOR;
    m->fl = 0;
    m->x = x; m->y = y; m->w = w; m->h = h;
    m->res = 0;
    return (BYTE *)(m + 1);
}

/* einfarbige Bitmap w x h bei x, y (ganz auf dem Bild), Beschnitt c;
   -> geloeschte Bits zu ((w + 31) / 32) Doppelworten je Zeile, 0 = zu gross */
static BYTE *mono(short x, short y, short w, short h, const RECT FAR *c,
               DWORD fg, DWORD bg, BYTE durch)
{
    WORD st = ((WORD)(w + 31) >> 5) << 2, n;
    struct ddi_lmono *m;
    BYTE *b;
    if (h > 128 || (n = st * (WORD)h) > QMAX - sizeof(struct ddi_lmono))
        return 0;
    m = (struct ddi_lmono *)room(sizeof(struct ddi_lmono) + n);
    acq_m = (BYTE *)m - acq_buf;
    m->art = DDIL_MONO;
    m->fl = durch;
    m->x = x; m->y = y; m->w = w; m->h = h;
    m->cx0 = c->left > x ? c->left : x;
    m->cy0 = c->top > y ? c->top : y;
    m->cx1 = c->right < x + w ? c->right : x + w;
    m->cy1 = c->bottom < y + h ? c->bottom : y + h;
    m->fg = fg;
    m->bg = bg;
    b = (BYTE *)(m + 1);
    fmemset((BYTE FAR *)b, 0, n);
    return b;
}

/* dasselbe ohne Beschnitt, fl fertig; h hoechstens 128, zusammen ACQ_BITS */
BYTE *acq_mono(short x, short y, short w, short h, DWORD fg, DWORD bg, BYTE fl)
{
    static RECT __far c;
    c.left = x; c.top = y; c.right = x + w; c.bottom = y + h;
    return mono(x, y, w, h, &c, fg, bg, fl);
}

/* a = a und b: groesseres links/oben, kleineres rechts/unten. Laeuft je
   Rechteck jeder Ausgabe - in C lud Watcom ES fuer jeden Wert neu.
   Hier statt in gdi.c, sonst setzt Watcom sie dort ueberall ein (GDI2_TEXT
   ist fast voll) */
void rand_(RECT FAR *a, const RECT FAR *b);
#pragma aux rand_ = "push ds" "mov ds,dx" \
    "mov ax,[si]" "cmp ax,es:[di]" "jle l1" "mov es:[di],ax" \
    "l1: mov ax,[si+2]" "cmp ax,es:[di+2]" "jle l2" "mov es:[di+2],ax" \
    "l2: mov ax,[si+4]" "cmp ax,es:[di+4]" "jge l3" "mov es:[di+4],ax" \
    "l3: mov ax,[si+6]" "cmp ax,es:[di+6]" "jge l4" "mov es:[di+6],ax" \
    "l4: pop ds" parm [es di] [dx si] modify exact [ax];
void rect_and(RECT FAR *a, const RECT FAR *b)
{
    rand_(a, b);
}

/* h > 0 Zeilen zu einem bzw. zwei Byte (letztes mit CH maskiert), um CL
   nach rechts geschoben, in die Bitmap verodern: ROR stellt die beiden
   Zielbytes gleich in der richtigen Reihenfolge hin (6.9) */
void orb1(const BYTE FAR *s, BYTE *b, WORD c, WORD h, WORD st);
#pragma aux orb1 = "push ds" "push ds" "pop es" "mov ds,dx" "mov dx,ax" "cld" \
    "l1: lodsb" "and al,ch" "xor ah,ah" "ror ax,cl" "or es:[di],ax" "add di,dx" \
    "dec bx" "jnz l1" "pop ds" \
    parm [dx si] [di] [cx] [bx] [ax] modify exact [ax bx dx si di es];
void orb2(const BYTE FAR *s, BYTE *b, WORD c, WORD h, WORD st);
#pragma aux orb2 = "push ds" "push ds" "pop es" "mov ds,dx" "mov dx,ax" "dec dx" "cld" \
    "l1: lodsb" "xor ah,ah" "ror ax,cl" "or es:[di],ax" "inc di" \
    "lodsb" "and al,ch" "xor ah,ah" "ror ax,cl" "or es:[di],ax" "add di,dx" \
    "dec bx" "jnz l1" "pop ds" \
    parm [dx si] [di] [cx] [bx] [ax] modify exact [ax bx dx si di es];
/* Zeichen (h Zeilen zu pitch Byte, w Punkte) an Punkt o der Bitmap b
   einfuegen, b zeigt schon auf seine erste Zeile */
static void orbits(BYTE *b, WORD st, WORD o, const BYTE FAR *s, WORD w, WORD h, WORD pitch)
{
    BYTE sh = (BYTE)(o & 7), lm = (BYTE)(0xFF00u >> (w & 7));
    WORD nb = (w + 7) >> 3, i;
    if (!lm)
        lm = 0xFF;
    b += o >> 3;
    if (nb == pitch && nb <= 2) {       /* meist                          */
        if (nb == 1)
            orb1(s, b, sh | (WORD)lm << 8, h, st);
        else
            orb2(s, b, sh | (WORD)lm << 8, h, st);
        return;
    }
    for (; h; h--, b += st, s += pitch)
        for (i = 0; i < nb; i++) {
            BYTE g = i + 1 == nb ? (BYTE)(s[i] & lm) : s[i];
            WORD v = (WORD)(g << 8) >> sh;
            b[i] |= (BYTE)(v >> 8);
            if ((BYTE)v)
                b[i + 1] |= (BYTE)v;
        }
}

/* ---- Text: acq_open vor den Zeichen, acq_put je Zeichen (aus bits_draw
   und glyph in gdi.c, die den Schatten zeichnen), acq_close danach.
   Der Kasten x0..x1, y0..y1 fasst alle Zeichen; was hinausragt, nimmt die
   Bitmap zurueck - dann kommt der Text wie bisher aus dem Schatten. */
BYTE acq_o;                             /* offen                          */
static BYTE ok;
static BYTE *tb;
static short tx0, ty0, tx1, ty1, tcl, tcr, tct, tcb, tt, tbo;
static WORD tst;
void acq_open(short x0, short y0, short x1, short y1, const RECT FAR *c, DWORD fg)
{
    acq_o = ok = 1;
    tb = 0;
    tt = y0; tbo = y1;
    tcl = c->left; tcr = c->right;
    tct = c->top; tcb = c->bottom;
    if (x0 < tcl - 32) x0 = tcl - 32;
    if (x1 > tcr + 32) x1 = tcr + 32;
    if (y0 < c->top) y0 = c->top;
    if (y1 > c->bottom) y1 = c->bottom;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    if (y1 > SCR_H) y1 = SCR_H;
    tx0 = x0; ty0 = y0; tx1 = x1; ty1 = y1;
    if (x0 >= x1 || y0 >= y1 || x0 >= tcr || x1 <= tcl)
        return;                         /* nichts zu sehen                */
    tst = ((WORD)(x1 - x0 + 31) >> 5) << 2;
    if ((tb = mono(x0, y0, x1 - x0, y1 - y0, c, fg, 0, 1)) == 0)
        ok = 0;
}
void acq_put(short x, short y, const BYTE FAR *s, short w, short h, WORD pitch)
{
    if (!ok || !w || !h || x + w <= tcl || x >= tcr)
        return;
    if (y + h <= ty0 || y >= ty1)       /* ausserhalb des Beschnitts oder */
        if (y >= tt && y + h <= tbo)    /* des Kastens?                   */
            return;
    if (!tb || x < tx0 || x + w > tx1 || y < tt || y + h > tbo) {
        if (tb)
            acq_n = acq_m;
        tb = 0;
        ok = 0;
        return;
    }
    if (y < ty0) {
        s += (WORD)(ty0 - y) * pitch;
        h -= ty0 - y;
        y = ty0;
    }
    if (y + h > ty1)
        h = ty1 - y;
    orbits(tb + (WORD)(y - ty0) * tst, tst, x - tx0, s, w, h, pitch);
}
/* fertig gerasterte Zeichen einer Zeile am Stueck: wie acq_put je Zeichen,
   ohne den Weg ueber bits_draw (Neuzeichnen in Word: ein Zehntel der Zeit,
   29.12.2026). Haelt vor dem ersten Zeichen, das noch zu rastern ist
   -> Zahl der erledigten; *px laeuft mit */
WORD acq_str(const struct ttg FAR *tab, LPCSTR s, WORD n, const short FAR *dx,
             short FAR *px, short base)
{
    short p = *px, x, y, w, h;
    WORD i;
    for (i = 0; i < n; i++) {
        WORD k = TT_IX((BYTE)s[i]) << 1;        /* * 10 ohne IMUL       */
        const struct ttg FAR *g = (const struct ttg FAR *)((const BYTE FAR *)tab + k + (k << 2));
        typedef char ttg_ok[sizeof(struct ttg) == 10 ? 1 : -1];
        if (!g->ok)
            break;
        if ((w = g->w) != 0) {
            const BYTE FAR *b = (const BYTE FAR *)MKFP(SELOF(g), g->off);
            x = p + g->xo;
            y = base + g->yo;
            h = g->h;
            if (x < tcr && x + w > tcl && y < tcb && y + h > tct) {
                if (tb && x >= tx0 && x + w <= tx1 && y >= ty0 && y + h <= ty1 && h)
                    orbits(tb + (WORD)(y - ty0) * tst, tst, x - tx0, b, w, h, (WORD)(w + 7) >> 3);
                else
                    acq_put(x, y, b, w, h, (WORD)(w + 7) >> 3);
            }
        }
        p += dx ? dx[i] : (short)g->adv;
    }
    *px = p;
    return i;
}
/* -> 1: alles steht in der Liste */
BYTE acq_close(void)
{
    acq_o = 0;
    return ok;
}
