/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MGA.SYS - 2D-Einheit der Matrox Millennium, Mystique und Millennium II
 * fuer die Oberflaeche - AT-DOS 6.6, braucht einen 386
 *
 * CONFIG.SYS:  DEVICE=MGA.SYS
 *
 * Den Bildmodus stellt weiter das VESA-BIOS der Karte ein (GUI.EXE wie
 * bisher); der Treiber nimmt der Oberflaeche nur das Fuellen von
 * Rechtecken und das Kopieren von Bereichen auf dem Bildschirm ab
 * (Fenster verschieben, Rollen). Die Oberflaeche ruft ihn ueber
 * DosDevIOCtl (MGA_* in include/fapi_abi.h); jede Operation stellt den
 * Zustand der Einheit vollstaendig ein (nach einem Sitzungswechsel hat
 * das BIOS oder Windows in der DOS-Box alles umgestellt) und wartet, bis
 * sie fertig ist - die Oberflaeche schreibt danach wieder selbst in den
 * Bildspeicher.
 *
 * Register nach den Unterlagen von Matrox (MGA-2064W/1064SG/2164W) und
 * dem XFree86-Treiber mga (MIT) nachgelesen, die Aufteilung der BARs in
 * der Nachbildung von 86Box (vid_mga.c, nur gelesen); eigene Umsetzung:
 *   Millennium (2064W, 102B:0519) und Mystique (1064SG, 051A Rev. < 3):
 *     BAR 0 = Register (16 KB), BAR 1 = Bildspeicher
 *   Mystique 220 (1164SG, 051A Rev. >= 3), Millennium II (2164W, 051B
 *   PCI, 051F AGP): BAR 0 = Bildspeicher, BAR 1 = Register
 * Zeichenregister ab 1C00h, Schreiben auf Register + 100h startet die
 * Operation; STATUS (1E14h) Bit 16 = Einheit beschaeftigt; CRTCEXT ueber
 * 1FDEh/1FDFh, Index 3 Bit 7 = MGA-Modus (hohe Aufloesungen des BIOS).
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "../include/fapi_abi.h"

unsigned long mrd(void __far *p);
#pragma aux mrd = "push ecx" "mov ecx,es:[bx]" "mov ax,cx" "shr ecx,16" \
    "mov dx,cx" "pop ecx" \
    __parm [__es __bx] __value [__dx __ax] __modify __exact [__ax __dx];
void mwr(void __far *p, unsigned lo, unsigned hi);
#pragma aux mwr = "push ecx" "mov cx,dx" "shl ecx,16" "mov cx,ax" \
    "mov es:[bx],ecx" "pop ecx" \
    __parm [__es __bx] [__ax] [__dx] __modify __exact [];
unsigned long mul16(unsigned a, unsigned b);
#pragma aux mul16 = "mul dx" __parm [__ax] [__dx] __value [__dx __ax] \
    __modify __exact [__ax __dx];

#define DWGCTL      0x1C00
#define MACCESS     0x1C04
#define PLNWT       0x1C1C
#define FCOL        0x1C24
#define SGN         0x1C58
#define AR0         0x1C60
#define AR3         0x1C6C
#define AR5         0x1C74
#define CXBNDRY     0x1C80
#define FXBNDRY     0x1C84
#define YDSTLEN     0x1C88
#define PITCH       0x1C8C
#define YDSTORG     0x1C94
#define YTOP        0x1C98
#define YBOT        0x1C9C
#define EXEC        0x0100
#define STATUS      0x1E14
#define CRTCEXT_I   0x1FDE
#define CRTCEXT_D   0x1FDF

/* DWGCTL */
#define OP_TRAP     0x00000004UL
#define OP_BITBLT   0x00000008UL
#define D_SOLID     0x00000800UL
#define D_ARZERO    0x00001000UL
#define D_SGNZERO   0x00002000UL
#define D_SHFTZERO  0x00004000UL
#define BOP_COPY    0x000C0000UL
#define BLT_BFCOL   0x04000000UL

#define SGN_LEFT    1                   /* von rechts nach links          */
#define SGN_UP      4                   /* von unten nach oben            */

static unsigned mm;                     /* Selektor der Register          */
static unsigned dev, rev;
static unsigned scr_w, scr_h, pp;       /* Bild, Punkte je Zeile          */
static unsigned long macc;              /* MACCESS fuer den Modus         */
static unsigned char ready;             /* MGA_SETUP angenommen           */
static char line[100];
static unsigned char iob[sizeof(struct mga_cursor)];   /* Programm (Kopie) */

/* Zeiger in Hardware: TVP3026 (Millennium, Millennium II) hat 1 KB
   Zeiger-RAM, die Mystique liest ihn aus dem Bildspeicher (hier das
   letzte KB, mem_kb aus MGA_SETUP). Beide 64 x 64, je Zeile eine UND-
   und eine XOR-Ebene, Betrieb "XGA" wie Windows: UND 0 -> XOR waehlt
   Farbe 1 (weiss) oder 0 (schwarz), UND 1 -> XOR 1 kehrt um, 0 ist
   durchsichtig. Form und Stelle merkt sich der Treiber auch, solange
   die Oberflaeche hinten ist; DRV_GFX holt sie zurueck. */
static unsigned char c_and[128], c_xor[128];
static short c_hx, c_hy, c_x = -32768, c_y;
static unsigned char c_have;            /* Form da                        */
static unsigned char c_ok;              /* Hardware-Zeiger moeglich       */
static unsigned char owner;             /* Sitzung der Oberflaeche + 1    */
static unsigned char front;             /* sie steht vorn                 */
static unsigned cvr;                    /* Mystique: Seite im Bildspeicher */
static unsigned long fb_ph, cvr_ph;     /* Bildspeicher, eingeblendete Seite */
static unsigned long c_addr;            /* Mystique: Stelle des Zeigers   */
#define TVP (dev != 0x051A)

#define W(r, v) do { unsigned long v_ = (v); \
    mwr(MK_FP(mm, (r)), (unsigned)v_, (unsigned)(v_ >> 16)); } while (0)

/* Einheit frei? -> 0, 1 = haengt (dann aus) */
static int idle(void)
{
    unsigned n, t0;
    for (n = 0; n < 4000; n++)
        if (!((unsigned)(mrd(MK_FP(mm, STATUS)) >> 16) & 1))
            return 0;
    t0 = ticks();
    while ((unsigned)(mrd(MK_FP(mm, STATUS)) >> 16) & 1)
        if ((unsigned)(ticks() - t0) > 20) {
            ready = 0;
            return 1;
        }
    return 0;
}

/* steht die Karte im MGA-Modus (hohe Aufloesung des BIOS)? Index
   sichern - eine DOS-Box kann zwischen ihren beiden Zugriffen stehen */
static int mga_mode(void)
{
    unsigned char __far *i = MK_FP(mm, CRTCEXT_I);
    unsigned char o = *i, v;
    *i = 3;
    v = *(unsigned char __far *)MK_FP(mm, CRTCEXT_D);
    *i = o;
    return (v & 0x80) != 0;
}

/* Zustand der Einheit fuer den Modus der Oberflaeche */
static void state(void)
{
    W(MACCESS, macc);
    W(PITCH, pp);
    W(YDSTORG, 0);
    W(PLNWT, 0xFFFFFFFFUL);
    W(CXBNDRY, (unsigned long)(scr_w - 1) << 16);
    W(YTOP, 0);
    W(YBOT, mul16(scr_h - 1, pp));
}

#define DAC(r) (*(unsigned char __far *)MK_FP(mm, 0x3C00 + (r)))
static void xw(unsigned i, unsigned char v)    /* indirektes Register   */
{
    DAC(0) = (unsigned char)i;
    DAC(0x0A) = v;
}

static void cur_off(void)
{
    if (!mm)
        return;
    if (TVP)
        DAC(0x09) = 0;                  /* Direct Cursor Control          */
    else
        xw(0x06, 0);                    /* XCURCTRL                       */
}

static void cur_pos(void)
{
    short x, y;
    if (c_x == -32768 || !c_have) {
        cur_off();
        return;
    }
    x = c_x - c_hx + 64;                /* Stelle der rechten unteren     */
    y = c_y - c_hy + 64;                /* Ecke eines 64er-Feldes         */
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (TVP) {
        DAC(0x0C) = (unsigned char)x;
        DAC(0x0D) = (unsigned char)(x >> 8);
        DAC(0x0E) = (unsigned char)y;
        DAC(0x0F) = (unsigned char)(y >> 8);
        DAC(0x09) = 2;                  /* XGA                            */
    } else {
        W(0x3C0C, ((unsigned long)y << 16) | (unsigned)x);
        xw(0x06, 2);
    }
}

/* Form in die Hardware: oben links 32 x 32 aus dem Programm, der Rest
   durchsichtig (UND 1, XOR 0) */
static unsigned char cbyte(int plane, unsigned r, unsigned b)
{
    if (r >= 32 || b >= 4)
        return plane ? 0xFF : 0;
    return plane ? c_and[r * 4 + b] : c_xor[r * 4 + b];
}
static void cur_load(void)
{
    unsigned i, r, b;
    if (TVP) {
        DAC(0x09) = 0;
        for (i = 0; i < 4; i++) {       /* 4 x 256 Byte: XOR, dann UND    */
            xw(0x06, (unsigned char)(0x80 | (i << 2)));
            DAC(0) = 0;
            for (b = 0; b < 256; b++) {
                unsigned k = (i << 8) + b;
                DAC(0x0B) = cbyte(k >= 512, (k & 511) >> 3, k & 7);
            }
        }
        xw(0x06, 0x80);                 /* Steuerung ueber Register 09h   */
        DAC(0x04) = 1;                  /* Zeigerfarben 1 (schwarz) und   */
        DAC(0x05) = 0; DAC(0x05) = 0; DAC(0x05) = 0;        /* 2 (weiss)  */
        DAC(0x05) = 0xFF; DAC(0x05) = 0xFF; DAC(0x05) = 0xFF;
    } else {
        unsigned char __far *v = MK_FP(cvr, (unsigned)(c_addr - cvr_ph + fb_ph) & 0xFFF);
        xw(0x06, 0);
        for (r = 0; r < 64; r++)        /* je Zeile 8 Byte XOR, 8 UND;    */
            for (b = 0; b < 8; b++) {   /* Punkt 0 = Bit 63 des Quadworts */
                v[r * 16 + 7 - b] = cbyte(0, r, b);
                v[r * 16 + 15 - b] = cbyte(1, r, b);
            }
        xw(0x04, (unsigned char)(c_addr >> 10));
        xw(0x05, (unsigned char)(c_addr >> 18));
        xw(0x08, 0); xw(0x09, 0); xw(0x0A, 0);              /* schwarz    */
        xw(0x0C, 0xFF); xw(0x0D, 0xFF); xw(0x0E, 0xFF);     /* weiss      */
    }
}

/* Zeiger herstellen, wenn die Oberflaeche vorn im MGA-Modus steht */
static void cur_show(void)
{
    if (!c_ok || !front || !c_have || !mga_mode())
        return;
    cur_load();
    cur_pos();
}

static unsigned setup(void)
{
    struct mga_setup *s = (struct mga_setup *)iob;
    unsigned b = s->bpp == 8 ? 1 : s->bpp == 32 ? 4 : 2;
    ready = 0;
    if ((s->bpp != 8 && s->bpp != 15 && s->bpp != 16 && s->bpp != 32) ||
        !s->w || !s->h || s->pitch % b)
        return DRV_ERR_CMD;
    pp = s->pitch / b;
    if ((pp & 31) || pp > 4096 || s->w > pp || s->w > 4096 || s->h > 4096)
        return DRV_ERR_CMD;             /* PITCH: Vielfaches von 32       */
    scr_w = s->w;
    scr_h = s->h;
    macc = (s->bpp == 8 ? 0UL : s->bpp == 32 ? 2UL : 1UL) | 0x40000000UL;  /* NODITHER */
    if (s->bpp == 15)
        macc |= 0x80000000UL;           /* DIT555                         */
    owner = (unsigned char)devhlp(DH_GFXFG, 0, 1, 0);  /* auch von hinten */
    front = devhlp(DH_GFXFG, 0, 0, 0) == owner && owner;
    c_ok = TVP;
    if (!TVP && s->mem_kb >= 64 && fb_ph &&
        mul16(s->pitch, s->h) + 1024 <= ((unsigned long)s->mem_kb << 10)) {
        c_addr = ((unsigned long)s->mem_kb << 10) - 1024;
        if (!cvr || cvr_ph != ((fb_ph + c_addr) & ~0xFFFUL)) {
            if (!cvr) {                 /* einmal einblenden (Plaetze sind
                                           knapp); andere Karte -> ohne  */
                cvr_ph = (fb_ph + c_addr) & ~0xFFFUL;
                cvr = devhlp(DH_PHYSMAP, (unsigned)(cvr_ph >> 16), 0x1000,
                             (unsigned)cvr_ph);
            }
        }
        c_ok = cvr && cvr_ph == ((fb_ph + c_addr) & ~0xFFFUL);
    }
    ready = 1;
    cur_show();
    return DRV_OK;
}

static unsigned fill(void)
{
    struct mga_fill *f = (struct mga_fill *)iob;
    unsigned long c = f->c;
    if (!f->w || !f->h || f->x >= scr_w || f->y >= scr_h ||
        f->w > scr_w - f->x || f->h > scr_h - f->y)
        return DRV_ERR_CMD;
    if (macc & 3) {                     /* 16 Bit: Wort doppelt          */
        if ((macc & 3) == 1)
            c = (c & 0xFFFFUL) | (c << 16);
    } else {                            /* 8 Bit: Byte viermal           */
        c &= 0xFF;
        c |= c << 8;
        c |= c << 16;
    }
#ifdef MGA_TEST
    c = ~c;                             /* Pruefbau: Flaechen der Einheit sichtbar */
#endif
    state();
    W(DWGCTL, OP_TRAP | D_SOLID | D_ARZERO | D_SGNZERO | D_SHFTZERO | BOP_COPY);
    W(FCOL, c);
    W(FXBNDRY, ((unsigned long)(f->x + f->w) << 16) | f->x);
    W(YDSTLEN + EXEC, ((unsigned long)f->y << 16) | f->h);
    return idle() ? DRV_ERR_IO : DRV_OK;
}

static unsigned copy(void)
{
    struct mga_copy *k = (struct mga_copy *)iob;
    unsigned w = k->w, h = k->h, sy = k->sy, dy = k->dy, sg = 0;
    unsigned long start, end;
    if (!w || !h || k->sx >= scr_w || k->dx >= scr_w || sy >= scr_h || dy >= scr_h ||
        w > scr_w - k->sx || w > scr_w - k->dx || h > scr_h - sy || h > scr_h - dy)
        return DRV_ERR_CMD;
    if (sy < dy) {                      /* nach unten: von unten          */
        sg |= SGN_UP;
        sy += h - 1;
        dy += h - 1;
    } else if (sy == dy && k->sx < k->dx)
        sg |= SGN_LEFT;                 /* nach rechts in der Zeile       */
    w--;
    start = end = mul16(sy, pp) + k->sx;
    if (sg & SGN_LEFT)
        start += w;
    else
        end += w;
    state();
    W(DWGCTL, OP_BITBLT | D_SHFTZERO | BLT_BFCOL | BOP_COPY);
    W(SGN, sg);
    W(AR5, (sg & SGN_UP) ? 0UL - pp : (unsigned long)pp);
    W(AR0, end);
    W(AR3, start);
    W(FXBNDRY, ((unsigned long)(k->dx + w) << 16) | k->dx);
    W(YDSTLEN + EXEC, ((unsigned long)dy << 16) | h);
    return idle() ? DRV_ERR_IO : DRV_OK;
}

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len > sizeof(iob) ? sizeof(iob) : q->len, i;

    for (i = 0; i < n; i++)
        iob[i] = u[i];
    switch (q->fn) {
    case MGA_INFO:
        if (q->len < 4) {
            q->status = DRV_ERR_CMD;
            return;
        }
        ((unsigned short __far *)u)[0] = dev;
        ((unsigned short __far *)u)[1] = rev;
        q->len = 4;
        q->status = DRV_OK;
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
        if (front && owner && devhlp(DH_GFXFG, 0, 0, 0) == owner && mga_mode())
            cur_pos();
        q->status = DRV_OK;
        return;
    }
    case MGA_FILL:
    case MGA_COPY:
        if (n < (q->fn == MGA_FILL ? sizeof(struct mga_fill) : sizeof(struct mga_copy))) {
            q->status = DRV_ERR_CMD;
            return;
        }
        if (!ready || !devhlp(DH_GFXFG, 0, 0, 0) || !mga_mode() || idle()) {
            q->status = DRV_ERR_NOTREADY;   /* Sitzung hinten, Textmodus */
            return;
        }
        q->status = q->fn == MGA_FILL ? fill() : copy();
        return;
    }
    q->status = DRV_ERR_CMD;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const unsigned ids[4] = { 0x0519, 0x051A, 0x051B, 0x051F };
static const char *const names[4] = {
    "Millennium", "Mystique", "Millennium II", "Millennium II AGP"
};

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc = 0xFFFF, i, bar;
    unsigned long v, ph;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    for (i = 0; i < 4; i++)
        if ((loc = pci_find(0x102B, ids[i], 0)) != 0xFFFF)
            break;
    if (loc == 0xFFFF) {
        dputs("  MGA.SYS: keine Matrox Millennium/Mystique gefunden\n");
        return;
    }
    dev = ids[i];
    rev = (unsigned)pci_rd(loc, 0x08) & 0xFF;
    bar = dev == 0x0519 || (dev == 0x051A && rev < 3) ? 0x10 : 0x14;
    v = pci_rd(loc, bar);
    if (v & 1) {
        dputs("  MGA.SYS: Register nicht erreichbar (BAR ist kein Speicher)\n");
        return;
    }
    fb_ph = pci_rd(loc, bar == 0x10 ? 0x14 : 0x10);    /* Bildspeicher   */
    fb_ph = fb_ph & 1 ? 0 : fb_ph & ~0xFFFFFUL;
    ph = v & ~0x3FFFUL;                 /* 16 KB ausgerichtet             */
    if (!ph) {
        dputs("  MGA.SYS: Register nicht erreichbar (BAR leer)\n");
        return;
    }
    v = pci_rd(loc, 0x04);
    if (!(v & 2))
        pci_wr(loc, 0x04, (unsigned)v | 0x0002, 2);    /* Speicher an     */
    mm = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), 0x4000, (unsigned)ph);
    if (!mm) {
        dputs("  MGA.SYS: kein Platz zum Einblenden der Register\n");
        return;
    }
    if (mrd(MK_FP(mm, STATUS)) == 0xFFFFFFFFUL) {  /* lesen, bevor wir     */
        dputs("  MGA.SYS: Register antworten nicht\n");   /* schreiben     */
        return;
    }
    p = scat(line, "  Matrox ");
    p = scat(p, dev == 0x051A && rev >= 3 ? "Mystique 220" : names[i]);
    p = scat(p, " (PCI ");
    p = hex(p, loc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (loc >> 3) & 31, 2);
    p = scat(p, "), Register bei ");
    p = hex(p, ph, 8);
    scat(p, "h, 2D-Einheit fuer die Oberflaeche\n");
    dputs(line);
    devhlp(DH_GFXREG, 0, 1, 0);         /* DRV_GFX bei jedem Wechsel      */
    r->units = 0;                       /* kein Blockgeraet              */
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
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
            front = 0;
            if (c_ok && mga_mode())
                cur_off();
        }
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:
        if (c_ok)
            cur_off();
        devhlp(DH_GFXREG, 0, 0, 0);
        ready = 0;
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
