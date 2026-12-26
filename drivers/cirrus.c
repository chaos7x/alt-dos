/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CIRRUS.SYS - BitBLT und Mauszeiger der Cirrus Logic GD5426 bis GD5480
 * fuer die Oberflaeche - AT-DOS 6.6 (286-tauglicher Code fuer den
 * Rueckport nach 5.x; nur Ports und das Fenster bei A0000h)
 *
 * CONFIG.SYS:  DEVICE=CIRRUS.SYS
 *
 * Wie MGA.SYS und W32.SYS: den Bildmodus stellt das VESA-BIOS der Karte
 * ein, die Oberflaeche ruft den Treiber ueber DosDevIOCtl mit denselben
 * Auftraegen (MGA_* in include/fapi_abi.h) zum Fuellen von Rechtecken,
 * Kopieren auf dem Bildschirm und fuer den Mauszeiger.
 *
 * Register nach der 86Box-Nachbildung (vid_cl54xx.c, nur gelesen) und
 * VGADOC; eigene Umsetzung, alles ueber die Grafikregister (3CEh):
 *   GR20h/21h Breite - 1 (Byte), GR22h/23h Zeilen - 1, GR24h/25h und
 *   GR26h/27h Zeilenabstand von Ziel und Quelle, GR28h-2Ah Ziel-,
 *   GR2Ch-2Eh Quelladresse, GR2Fh Maske (0), GR30h Art (Bit 0
 *   rueckwaerts, Bit 4/5 Byte je Punkt, Bit 6 Muster, Bit 7 Farbe
 *   aufweiten), GR32h ROP (0Dh = Quelle), GR33h erweitert (ab GD5436),
 *   GR31h Bit 1 startet, Bit 0 = beschaeftigt, Bit 2 setzt zurueck.
 *   Vordergrundfarbe in GR01h/GR11h/GR13h/GR15h (Byte 0-3).
 *   Fuellen: Muster mit aufgeweiteter Farbe aus 8 Byte FFh im
 *   unsichtbaren Bildspeicher; Kopieren: normaler BLT, rueckwaerts
 *   (letztes Byte der letzten Zeile), wenn das Ziel hinter der Quelle
 *   liegt.
 *   DDI_LIST (6.7): einfarbige Bitmaps mit GR30h Bit 7 + Bit 2 (Bits
 *   kommen von der CPU ueber das Fenster, je Zeile ganze Byte, links =
 *   Bit 7, am Ende auf 4 Byte aufgefuellt; Bit 3 = nur gesetzte), farbige
 *   mit Bit 2 allein (je Zeile auf 4 Byte aufgefuellt). Hintergrund in
 *   GR00h/GR10h/GR12h/GR14h; XOR = ROP 59h.
 *   Zeiger 32 x 32 ueber die Sequencer-Register: SR10h/SR11h x/y (die
 *   unteren 3 Bit im Index, Bit 5-7), SR12h Bit 0 an, Bit 1 erweiterte
 *   Palette (Farbe 0 und 15 des Zeigers ueber 3C8h/3C9h), SR13h Platz
 *   in den letzten 16 KB (je 256 Byte: Ebene 0 = XOR, ab 80h Ebene 1 =
 *   NICHT UND, Bit 7 = linker Punkt): 00 durchsichtig, 01 Farbe 0
 *   (schwarz), 10 umkehren, 11 Farbe 15 (weiss). Keine Versatzregister:
 *   am linken/oberen Rand wird die Form verschoben neu geladen.
 *   Erweiterungen frei mit SR06h = 12h; Kennung CR27h Bit 2-7.
 *   Bildspeicher schreibt der Treiber ueber das Fenster bei A0000h
 *   (GR09h, Schritte zu 16 KB mit GR0Bh Bit 5) und stellt danach alles
 *   zurueck - mit linearem Bildspeicher (SR07h Bit 4-7) lehnt er ab.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "../include/fapi_abi.h"
#include "gfxddi.h"
#include "drvinfo.h"

unsigned long mul16(unsigned a, unsigned b);
#pragma aux mul16 = "mul dx" __parm [__ax] [__dx] __value [__dx __ax] \
    __modify __exact [__ax __dx];

static unsigned mw;                     /* 16 KB bei A0000h               */
static unsigned id;                     /* CR27h & FCh                    */
static unsigned scr_w, scr_h, pitch, bpb;       /* Byte je Punkt          */
static unsigned maxw, maxh;             /* Grenzen des BLT (Byte, Zeilen) */
static unsigned char pwbits;            /* GR30h Bit 4/5                  */
static unsigned long vtop;              /* Ende des Bildspeichers (Byte)  */
static unsigned char ready;
static char line[100];
static unsigned char iob[sizeof(struct mga_cursor)];

static unsigned char c_and[128], c_xor[128];
static short c_hx, c_hy, c_x = -32768, c_y;
static unsigned c_sx = 0xFFFF, c_sy;    /* geladene Verschiebung          */
static unsigned char c_have, c_ok, owner, front;

/* die letzten 16 KB: Muster vorn, Zeiger im letzten Platz (3Fh) */
#define RES      0x4000UL
#define PAT_OFF  0x0000
#define CUR_OFF  0x3F00

#define ID_5426 0x90
#define ID_5428 0x98
#define ID_5429 0x9C
#define ID_5430 0xA0
#define ID_5434 0xA8
#define ID_5436 0xAC

static unsigned char gr_rd(unsigned i)
{
    outp(0x3CE, (unsigned char)i);
    return inp(0x3CF);
}
static void gr_wr(unsigned i, unsigned v)
{
    outp(0x3CE, (unsigned char)i);
    outp(0x3CF, (unsigned char)v);
}
static unsigned char sr_rd(unsigned i)
{
    outp(0x3C4, (unsigned char)i);
    return inp(0x3C5);
}
static void sr_wr(unsigned i, unsigned v)
{
    outp(0x3C4, (unsigned char)i);
    outp(0x3C5, (unsigned char)v);
}
static void gr_w16(unsigned i, unsigned v)
{
    gr_wr(i, v & 0xFF);
    gr_wr(i + 1, v >> 8);
}
static void gr_w24(unsigned i, unsigned long v)
{
    gr_wr(i, (unsigned)v & 0xFF);
    gr_wr(i + 1, (unsigned)v >> 8);
    gr_wr(i + 2, (unsigned)(v >> 16));
}

/* ---- Zustand sichern ---------------------------------------------------- */
static unsigned char ogi, osi, og0, og1;

/* -> 0 = Grafikmodus mit Fenster bei A0000h; Indizes gesichert */
static int enter(void)
{
    unsigned char g6;
    ogi = inp(0x3CE);
    osi = inp(0x3C4);
    if (sr_rd(0x06) != 0x12)
        sr_wr(0x06, 0x12);              /* Erweiterungen frei             */
    g6 = gr_rd(0x06);
    if (!(g6 & 1) || (g6 & 0x08) || (sr_rd(0x07) & 0xF0) || !(sr_rd(0x07) & 1)) {
        outp(0x3C4, osi);               /* Text, linear oder kein SVGA    */
        outp(0x3CE, ogi);
        return 1;
    }
    og0 = gr_rd(0x00);
    og1 = gr_rd(0x01);
    return 0;
}

static void leave(void)
{
    gr_wr(0x00, og0);                   /* Setzen/Ruecksetzen der VGA     */
    gr_wr(0x01, og1);
    outp(0x3C4, osi);
    outp(0x3CE, ogi);
}

/* Einheit frei? -> 0, 1 = haengt (dann zurueckgesetzt) */
static int idle(void)
{
    unsigned n, t0;
    for (n = 0; n < 4000; n++)
        if (!(gr_rd(0x31) & 0x09))
            return 0;
    t0 = ticks();
    while (gr_rd(0x31) & 0x09)
        if ((unsigned)(ticks() - t0) > 20) {
            gr_wr(0x31, 0x04);
            gr_wr(0x31, 0x00);
            ready = 0;
            return 1;
        }
    return 0;
}

/* letzte 16 KB in das Fenster bei A0000h, fn ausfuehren, zurueck; mit
   CLI, weil der Kernel GR09h auch aus Interrupts stellt (hwbank) */
static void with_win(void (*fn)(unsigned char __far *))
{
    unsigned char o9, ob;
    cli();
    ob = gr_rd(0x0B);
    o9 = gr_rd(0x09);
    gr_wr(0x0B, (ob & ~0x01) | 0x20);   /* ein Fenster, 16-KB-Schritte    */
    gr_wr(0x09, (unsigned)((vtop - RES) >> 14));
    fn(MK_FP(mw, 0));
    gr_wr(0x09, o9);
    gr_wr(0x0B, ob);
    sti();
}

static void put_pat(unsigned char __far *v)
{
    unsigned i;
    for (i = 0; i < 8; i++)
        v[PAT_OFF + i] = 0xFF;
}

/* ---- Zeiger ------------------------------------------------------------ */
static void cur_off(void)
{
    unsigned char o = inp(0x3C4);
    sr_wr(0x12, sr_rd(0x12) & ~0x03);
    outp(0x3C4, o);
}

/* Form um (c_sx, c_sy) nach links/oben verschoben */
static void put_cur(unsigned char __far *v)
{
    unsigned r, b;
    v += CUR_OFF;
    for (r = 0; r < 32; r++)
        for (b = 0; b < 4; b++) {
            unsigned sr = r + c_sy, k = b * 8 + c_sx;   /* erster Punkt   */
            unsigned char x = 0, a = 0xFF;
            if (sr < 32 && k < 32) {
                unsigned i = sr * 4 + (k >> 3), s = k & 7;
                x = c_xor[i] << s;
                a = c_and[i] << s;
                if (s && (k >> 3) < 3) {
                    x |= c_xor[i + 1] >> (8 - s);
                    a |= c_and[i + 1] >> (8 - s);
                } else if (s)
                    a |= 0xFF >> (8 - s);       /* rechts durchsichtig    */
            }
            v[r * 4 + b] = x;
            v[0x80 + r * 4 + b] = (unsigned char)~a;
        }
}

/* Lage setzen; am Rand Form verschoben laden (braucht enter()) */
static void cur_pos(void)
{
    short x, y;
    unsigned sx = 0, sy = 0;
    unsigned char o;
    if (c_x == -32768 || !c_have) {
        cur_off();
        return;
    }
    x = c_x - c_hx;
    y = c_y - c_hy;
    if (x < 0) {
        sx = x < -31 ? 31 : -x;
        x = 0;
    }
    if (y < 0) {
        sy = y < -31 ? 31 : -y;
        y = 0;
    }
    if (sx != c_sx || sy != c_sy) {
        c_sx = sx;
        c_sy = sy;
        with_win(put_cur);
    }
    o = inp(0x3C4);
    outp(0x3C4, (unsigned char)(0x10 | ((x & 7) << 5)));
    outp(0x3C5, (unsigned char)((unsigned)x >> 3));
    outp(0x3C4, (unsigned char)(0x11 | ((y & 7) << 5)));
    outp(0x3C5, (unsigned char)((unsigned)y >> 3));
    sr_wr(0x13, 0x3F);
    sr_wr(0x12, (sr_rd(0x12) & ~0x06) | 0x01);  /* 32 x 32, an          */
    outp(0x3C4, o);
}

/* Farben 0/15 der erweiterten Palette: schwarz, weiss */
static void cur_pal(void)
{
    unsigned char s12 = sr_rd(0x12);
    unsigned i;
    cli();
    sr_wr(0x12, s12 | 0x02);
    outp(0x3C8, 0x00);
    for (i = 0; i < 3; i++)
        outp(0x3C9, 0x00);
    outp(0x3C8, 0x0F);
    for (i = 0; i < 3; i++)
        outp(0x3C9, 0x3F);
    sr_wr(0x12, s12 & ~0x02);
    sti();
}

static void cur_show(void)
{
    if (!c_ok || !front || !c_have || enter())
        return;
    if (!idle()) {
        cur_pal();
        c_sx = 0xFFFF;                  /* Form neu (Box kann sie ueber-  */
        cur_pos();                      /* schrieben haben)               */
    }
    leave();
}

/* ---- BLT ---------------------------------------------------------------- */
static unsigned char b_rop = 0x0D;      /* Quelle; 59h = XOR              */
static void blt(unsigned char mode, unsigned long src, unsigned long dst,
                unsigned bytes, unsigned rows)
{
    gr_w16(0x20, bytes - 1);
    gr_w16(0x22, rows - 1);
    gr_w16(0x24, pitch);
    gr_w16(0x26, pitch);
    gr_w24(0x28, dst);
    gr_w24(0x2C, src);
    gr_wr(0x2F, 0);
    gr_wr(0x30, mode);
    gr_wr(0x32, b_rop);
    if (id >= ID_5436)
        gr_wr(0x33, 0);
    gr_wr(0x31, 0x02);                  /* los                            */
}

/* eingebauter Bildspeicher nach SR0Fh (wie Linux cirrusfb): Bit 3/4
   Busbreite 512 KB / 1 MB / 2 MB, Bit 7 (vor GD5436) zweite Bank. Der
   Zeiger liegt fest in den letzten 16 KB des echten Speichers - meldet
   die Oberflaeche weniger (5.x-Chipweg ohne VESA: 512 KB), gilt dieser
   Wert. Nach enter() rufen (SR06h) */
static unsigned long cl_mem(void)
{
    unsigned char f = sr_rd(0x0F);
    unsigned long m = (f & 0x18) == 0x08 ? 0x80000UL :
                      (f & 0x18) == 0x18 ? 0x200000UL : 0x100000UL;
    if (id < ID_5436 && (f & 0x80))
        m <<= 1;
    return m;
}

/* ---- Auftraege der Oberflaeche ---------------------------------------- */
static unsigned setup(void)
{
    struct mga_setup *s = (struct mga_setup *)iob;
    unsigned b = s->bpp == 8 ? 1 : s->bpp == 32 ? 4 : 2;
    unsigned long need, need2;
    ready = 0;
    c_ok = 0;
    if ((s->bpp != 8 && s->bpp != 15 && s->bpp != 16 && s->bpp != 32) ||
        (s->bpp == 32 && id < ID_5434) ||
        !s->w || !s->h || s->pitch % b || s->pitch > 8191 ||
        s->w > s->pitch / b || s->mem_kb < 512 ||
        s->mem_kb > (id >= ID_5434 ? 4096 : 2048) || (s->mem_kb & 15))
        return DRV_ERR_CMD;
    if (s->w > maxw / b)
        return DRV_ERR_CMD;             /* Zeile zu breit fuer den BLT    */
    need = mul16(s->pitch, s->h);
    vtop = (unsigned long)s->mem_kb << 10;
    if (enter())
        return DRV_ERR_NOTREADY;
    need2 = cl_mem();
    if (need2 > vtop && need2 <= (id >= ID_5434 ? 0x400000UL : 0x200000UL))
        vtop = need2;
    if (need + RES > vtop) {
        leave();
        return DRV_ERR_CMD;             /* kein Platz fuer Muster/Zeiger  */
    }
    if (idle()) {
        leave();
        return DRV_ERR_IO;
    }
    leave();
    scr_w = s->w;
    scr_h = s->h;
    pitch = s->pitch;
    bpb = b;
    pwbits = b == 1 ? 0x00 : b == 2 ? 0x10 : 0x30;
    owner = (unsigned char)devhlp(DH_GFXFG, 0, 1, 0);
    front = devhlp(DH_GFXFG, 0, 0, 0) == owner && owner;
    c_ok = 1;
    c_sx = 0xFFFF;
    ready = 1;
    cur_show();
    return DRV_OK;
}

static void color(unsigned lo, unsigned hi, unsigned long c)
{
    gr_wr(lo, (unsigned)c & 0xFF);
    gr_wr(hi, (unsigned)c >> 8);
    if (id >= 0xA4) {                   /* Byte 2/3 erst ab GD5434        */
        gr_wr(hi + 2, (unsigned)(c >> 16) & 0xFF);
        gr_wr(hi + 4, (unsigned)(c >> 24));
    }
}

/* Flaeche; das Muster (put_pat) muss schon stehen */
static unsigned rect(unsigned x, unsigned y, unsigned w, unsigned h, unsigned long c)
{
    unsigned long d;
    unsigned n;
    color(0x01, 0x11, c);
    d = mul16(y, pitch) + x * bpb;
    for (; h; h -= n) {
        n = h > maxh ? maxh : h;
        blt(0xC0 | pwbits, vtop - RES + PAT_OFF, d, w * bpb, n);
        if (idle())
            return DRV_ERR_IO;
        d += mul16(n, pitch);
    }
    return DRV_OK;
}

static unsigned fill(void)
{
    struct mga_fill *f = (struct mga_fill *)iob;
    unsigned long c = f->c;
    unsigned rc;
    if (!f->w || !f->h || f->x >= scr_w || f->y >= scr_h ||
        f->w > scr_w - f->x || f->h > scr_h - f->y)
        return DRV_ERR_CMD;
#ifdef CL_TEST
    c = ~c;                             /* Pruefbau: Flaechen der Einheit sichtbar */
#endif
    if (enter())
        return DRV_ERR_NOTREADY;
    if (idle()) {
        leave();
        return DRV_ERR_IO;
    }
    with_win(put_pat);
    rc = rect(f->x, f->y, f->w, f->h, c);
    leave();
    return rc;
}

/* ---- DDI_LIST ----------------------------------------------------------- */
/* n Byte in das Datenfenster */
void dout(const void __far *s, void __far *d, unsigned n);
#pragma aux dout = "push ds" "mov ds,dx" "shr cx,1" "rep movsw" "adc cx,cx" \
    "rep movsb" "pop ds" __parm [__dx __si] [__es __di] [__cx] \
    __modify __exact [__si __di __cx];

static unsigned char dq[4], dn;         /* angefangene 4 Byte             */

/* Zeile aus m Byte ab Bit o; die Karte nimmt immer 4 Byte auf einmal,
   der Rest wartet in dq auf die naechste Zeile */
static void mrow(const unsigned char __far *s, unsigned st, unsigned o, unsigned m)
{
    unsigned char sh = (unsigned char)(o & 7), v;
    unsigned i = o >> 3, k;
    if (!sh && !dn && m >= 4) {
        k = m & ~3u;
        dout(s + i, MK_FP(mw, 0), k);
        i += k;
        m -= k;
    }
    for (; m; m--) {
        v = s[i++];
        if (sh) {
            v <<= sh;
            if (i < st)
                v |= s[i] >> (8 - sh);
        }
        dq[dn++] = v;
        if (dn == 4) {
            dn = 0;
            dout(dq, MK_FP(mw, 0), 4);
        }
    }
}

/* Flaechen, einfarbige und farbige Bitmaps am Stueck; die Karte beschneidet
   nicht, das geschieht hier. Kehrt erst zurueck, wenn alles steht. */
static unsigned list(struct drv_ioc __far *q)
{
    const unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len, o = 0, y, st;
    unsigned long l;
    if (enter())
        return DRV_ERR_NOTREADY;
    if (idle()) {
        leave();
        return DRV_ERR_IO;
    }
    with_win(put_pat);
    while (o < n) {
        if (u[o] == DDIL_FILL && n - o >= sizeof(struct ddi_lfill)) {
            const struct ddi_lfill __far *f = (const struct ddi_lfill __far *)(u + o);
            if (!f->w || !f->h || f->x >= scr_w || f->y >= scr_h ||
                f->w > scr_w - f->x || f->h > scr_h - f->y)
                break;
            b_rop = f->fl ? 0x59 : 0x0D;
            y = rect(f->x, f->y, f->w, f->h, f->c);
            b_rop = 0x0D;
            if (y != DRV_OK)
                break;
            o += sizeof(struct ddi_lfill);
        } else if (u[o] == DDIL_MONO && n - o >= sizeof(struct ddi_lmono)) {
            const struct ddi_lmono __far *m = (const struct ddi_lmono __far *)(u + o);
            unsigned w;
            unsigned long bg;
            o += sizeof(struct ddi_lmono);
            if (!m->w || !m->h || m->x >= scr_w || m->y >= scr_h ||
                m->w > scr_w - m->x || m->h > scr_h - m->y ||
                m->cx0 >= m->cx1 || m->cy0 >= m->cy1 || m->cx0 < m->x || m->cy0 < m->y ||
                m->cx1 > m->x + m->w || m->cy1 > m->y + m->h || m->h > maxh)
                break;
            st = ((m->w + 31) >> 5) << 2;
            l = mul16(st, m->h);
            if (l > n - o)
                break;
            w = m->cx1 - m->cx0;
            bg = (m->fl & 1) ? ~m->fg : m->bg;
            color(0x00, 0x10, bg);
            color(0x01, 0x11, m->fg);
            if (m->fl & 1) {            /* GD5426/28 vergleichen die Farbe */
                gr_w16(0x34, bpb == 1 ? ((unsigned)bg & 0xFF) * 0x101 : (unsigned)bg);
                gr_w16(0x38, 0);
            }
            blt(((m->fl & 1) ? 0x8C : 0x84) | pwbits, 0,
                mul16(m->cy0, pitch) + m->cx0 * bpb, w * bpb, m->cy1 - m->cy0);
            dn = 0;
            for (y = m->cy0 - m->y; y < m->cy1 - m->y; y++)
                mrow(u + o + y * st, st, m->cx0 - m->x, (w + 7) >> 3);
            if (dn)
                dout(dq, MK_FP(mw, 0), 4);
            if (idle())
                break;
            o += (unsigned)l;
        } else if (u[o] == DDIL_COLOR && n - o >= sizeof(struct ddi_lcolor)) {
            const struct ddi_lcolor __far *m = (const struct ddi_lcolor __far *)(u + o);
            o += sizeof(struct ddi_lcolor);
            if (!m->w || !m->h || m->x >= scr_w || m->y >= scr_h ||
                m->w > scr_w - m->x || m->h > scr_h - m->y || m->h > maxh)
                break;
            st = (m->w * bpb + 3) & ~3u;
            l = mul16(st, m->h);
            if (l > n - o)
                break;
            blt(0x04 | pwbits, 0, mul16(m->y, pitch) + m->x * bpb, m->w * bpb, m->h);
            for (y = 0; y < m->h; y++)
                dout(u + o + y * st, MK_FP(mw, 0), st);
            if (idle())
                break;
            o += (unsigned)l;
        } else
            break;
    }
    leave();
    return o >= n ? DRV_OK : DRV_ERR_CMD;
}

static unsigned copy(void)
{
    struct mga_copy *k = (struct mga_copy *)iob;
    unsigned w = k->w, h = k->h, sy = k->sy, dy = k->dy, n, m, rc = DRV_OK;
    unsigned char back;
    unsigned long s, d;
    if (!w || !h || k->sx >= scr_w || k->dx >= scr_w || sy >= scr_h || dy >= scr_h ||
        w > scr_w - k->sx || w > scr_w - k->dx || h > scr_h - sy || h > scr_h - dy)
        return DRV_ERR_CMD;
    n = w * bpb;
    s = mul16(sy, pitch) + k->sx * bpb;
    d = mul16(dy, pitch) + k->dx * bpb;
    back = d > s;                       /* Ziel hinter der Quelle: von hinten */
    if (back) {                         /* letztes Byte der letzten Zeile */
        s += mul16(h - 1, pitch) + n - 1;
        d += mul16(h - 1, pitch) + n - 1;
    }
    if (enter())
        return DRV_ERR_NOTREADY;
    if (idle()) {
        leave();
        return DRV_ERR_IO;
    }
    for (; h; h -= m) {
        m = h > maxh ? maxh : h;
        blt(back | pwbits, s, d, n, m);
        if (idle()) {
            rc = DRV_ERR_IO;
            break;
        }
        if (back) {
            s -= mul16(m, pitch);
            d -= mul16(m, pitch);
        } else {
            s += mul16(m, pitch);
            d += mul16(m, pitch);
        }
    }
    leave();
    return rc;
}

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len > sizeof(iob) ? sizeof(iob) : q->len, i;

    if (q->fn == DDI_LIST) {
        q->status = !ready || !devhlp(DH_GFXFG, 0, 0, 0) ? DRV_ERR_NOTREADY : list(q);
        return;
    }
    for (i = 0; i < n; i++)
        iob[i] = u[i];
    switch (q->fn) {
    case DDI_INFO:                      /* 32 Bit erst ab GD5434         */
        ddi_info_put(q, 0x5400, id, DDIC_FILL | DDIC_COPY | DDIC_ROWS | DDIC_CURSOR |
                     DDIC_LIST,
                     DDIB_8 | DDIB_15 | DDIB_16 | (id >= ID_5434 ? DDIB_32 : 0),
                     0, "CIRRUS.SYS");
        return;
    case MGA_SETUP:
        q->status = n < sizeof(struct mga_setup) ? DRV_ERR_CMD : setup();
        return;
    case MGA_CURSOR: {
        struct mga_cursor *c = (struct mga_cursor *)iob;
        if (n < sizeof(struct mga_cursor) || !ready || !c_ok) {
            q->status = DRV_ERR_CMD;
            return;
        }
        c_hx = c->hx;
        c_hy = c->hy;
        for (i = 0; i < 128; i++) {
            c_and[i] = c->andm[i];
            c_xor[i] = c->xorm[i];
        }
        c_have = 1;
        if (devhlp(DH_GFXFG, 0, 0, 0) == owner && owner)
            cur_show();
        q->status = DRV_OK;
        return;
    }
    case MGA_CURPOS: {
        struct mga_curpos *c = (struct mga_curpos *)iob;
        if (n < sizeof(struct mga_curpos) || !c_ok) {
            q->status = DRV_ERR_CMD;
            return;
        }
        c_x = c->x;
        c_y = c->y;
        if (front && owner && devhlp(DH_GFXFG, 0, 0, 0) == owner && !enter()) {
            cur_pos();
            leave();
        }
        q->status = DRV_OK;
        return;
    }
    case MGA_FILL:
    case MGA_COPY:
    case DDI_ROWS:
        if (q->fn != DDI_ROWS && n < (q->fn == MGA_FILL ? sizeof(struct mga_fill) : sizeof(struct mga_copy))) {
            q->status = DRV_ERR_CMD;
            return;
        }
        if (!ready || !devhlp(DH_GFXFG, 0, 0, 0)) {
            q->status = DRV_ERR_NOTREADY;   /* Sitzung hinten, Textmodus */
            return;
        }
        if (q->fn == DDI_ROWS)
            ddi_rows_do(q, (struct ddi_copy *)iob, copy);
        else
            q->status = q->fn == MGA_FILL ? fill() : copy();
        return;
    }
    q->status = DRV_ERR_CMD;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned crt = (inp(0x3CC) & 1) ? 0x3D4 : 0x3B4;
    unsigned char o, oc, s6, v;
    const char *nm;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    /* erst lesen: SR06h liest bei Cirrus 0Fh (gesperrt) oder 12h (frei),
       sonst steht dort nichts - nur dann 12h schreiben und zuruecklesen */
    o = inp(0x3C4);
    s6 = sr_rd(0x06);
    if (s6 == 0x0F) {
        outp(0x3C5, 0x12);
        v = inp(0x3C5);
    } else
        v = s6;
    if (v != 0x12) {
        outp(0x3C4, o);
        dputs("  CIRRUS.SYS: keine Cirrus-Karte gefunden\n");
        return;
    }
    oc = inp(crt);
    outp(crt, 0x27);
    id = inp(crt + 1) & 0xFC;
    outp(crt, oc);
    outp(0x3C4, o);
    if (id != ID_5426 && id != ID_5428 && id != ID_5429 && id < ID_5430) {
        dputs("  CIRRUS.SYS: Cirrus-Karte ohne BitBLT\n");
        return;
    }
    maxw = id >= ID_5434 ? 8192 : 2048;
    maxh = id >= ID_5436 ? 2048 : 1024;
    mw = devhlp(DH_PHYSMAP, 0x000A, 0x4000, 0x0000);
    if (!mw) {
        dputs("  CIRRUS.SYS: kein Platz zum Einblenden des Fensters\n");
        return;
    }
    nm = id == ID_5426 ? "GD5426" : id == ID_5428 ? "GD5428" :
         id == ID_5429 ? "GD5429" : id == ID_5430 ? "GD5430/40" :
         id == 0xA4 || id == ID_5434 ? "GD5434" : id == ID_5436 ? "GD5436" :
         id == 0xB8 ? "GD5446" : id == 0xBC ? "GD5480" : "GD54xx";
    p = scat(line, "  Cirrus Logic ");
    p = scat(p, nm);
    p = scat(p, " (ID ");
    p = hex(p, id, 2);
    p = scat(p, "), BitBLT f\x81r die Oberfl\x84" "che\n");
    dputs(line);
    devhlp(DH_GFXREG, 0, 1, 0);         /* DRV_GFX bei jedem Wechsel      */
    r->units = 0;
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISPLAY, DRVB_OTHER, DRVF_IOCTL | DRVF_SUSPEND | DRVF_DEINIT,
                     "Cirrus Logic GD54xx", 0x3C0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    case DRV_SUSPEND:                   /* Zustand stellt jede Operation  */
    case DRV_RESUME:                    /* selbst ein                    */
        r->status = DRV_OK;
        break;
    case DRV_GFX:                       /* Sitzungswechsel (Kernel)       */
        if (r->unit && r->count == owner && owner) {
            front = 1;
            cur_show();
        } else {
            if (front && c_ok)
                cur_off();
            front = 0;
        }
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:
        if (front && c_ok)
            cur_off();
        devhlp(DH_GFXREG, 0, 0, 0);
        ready = 0;
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
