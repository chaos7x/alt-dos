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
static unsigned char iob[16];           /* Puffer des Programms (Kopie)   */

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
    ready = 1;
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
    case DRV_DEINIT:
        ready = 0;
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
