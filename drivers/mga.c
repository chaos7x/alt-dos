/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MGA.SYS - 2D-Einheit der Matrox Millennium, Mystique und Millennium II
 * fuer die Oberflaeche - AT-DOS 6.6, braucht einen 386
 *
 * CONFIG.SYS:  DEVICE=MGA.SYS [/R:nn]
 *   /R:nn  Bildwiederholrate in Hz (50-160) fuer die VESA-Modi im
 *          MGA-Modus; ohne Schalter bleibt die Rate des BIOS
 *
 * Eigener Modus 1152x864 (8, 15, 16, 32 Bit; das BIOS kennt ihn nicht):
 * beim Kernel als Zusatzmodus angemeldet (DH_GFXMODE). Der Kernel
 * schaltet 1024x768 in derselben Farbtiefe ein, der Treiber stellt in
 * DRV_GFX Zeitgebung (VESA 75 Hz, 108 MHz, beide Sync positiv),
 * Zeilenlaenge und Pixeltakt um.
 *
 * Den Bildmodus stellt weiter das VESA-BIOS der Karte ein (GUI.EXE wie
 * bisher); der Treiber nimmt der Oberflaeche nur das Fuellen von
 * Rechtecken und das Kopieren von Bereichen auf dem Bildschirm ab
 * (Fenster verschieben, Rollen). Die Oberflaeche ruft ihn ueber
 * DosDevIOCtl (MGA_* in include/fapi_abi.h); jede Operation stellt den
 * Zustand der Einheit vollstaendig ein (nach einem Sitzungswechsel hat
 * das BIOS oder Windows in der DOS-Box alles umgestellt). Gewartet wird
 * am Ende nur, solange der Aufrufer nicht DDI_SYNC benutzt (ab Grafik-
 * DDI 1.2): dann laeuft die Einheit neben der CPU her, und die
 * Oberflaeche wartet erst, bevor sie selbst in den Bildspeicher schreibt.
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
 * Bildwiederholrate: Formeln und Grenzen der PLLs nach dem XFree86-
 * Treiber mga (MIT; mga_dac3026.c MGATi3026CalcClock/SetPCLK, mga_dacG.c
 * MGAGCalcClock), eigene Umsetzung in Ganzzahlen.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "../include/fapi_abi.h"
#define DDI_ROWS_OWN                    /* eigene Fassung, s. rows()     */
#include "gfxddi.h"
#include "drvinfo.h"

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
#define BCOL        0x1C20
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
#define FIFOSTATUS 0x1E10                /* Bit 0-6: freie Plaetze       */
#define STATUS      0x1E14
#define OPMODE      0x1E54               /* Bit 2-3 = 1: Fenster 0-1BFFh
                                           nimmt ILOAD-Daten             */
#define CRTCEXT_I   0x1FDE
#define CRTCEXT_D   0x1FDF

/* DWGCTL */
#define OP_TRAP     0x00000004UL
#define OP_BITBLT   0x00000008UL
#define OP_ILOAD    0x00000009UL
#define AT_RSTR     0x00000010UL        /* mit Rasteroperation            */
#define BOP_XOR     0x00060000UL
#define BLT_BFCOL   0x04000000UL        /* volle Farbe                   */
#define BLT_BMONOWF 0x08000000UL        /* 1 Bit je Punkt, Byte zuerst links */
#define D_TRANSC    0x40000000UL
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
static unsigned g_loc = 0xFFFF;         /* PCI-Ort (DRV_INFO)              */
static unsigned scr_w, scr_h, pp;       /* Bild, Punkte je Zeile          */
static unsigned long macc;              /* MACCESS fuer den Modus         */
static unsigned char ready;             /* MGA_SETUP angenommen           */
static unsigned char nowait;            /* Aufrufer wartet mit DDI_SYNC   */
static unsigned char pend;              /* Auftraege laufen vielleicht noch */
static unsigned char ilw;               /* OPMODE nimmt ILOAD-Daten      */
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
    pend = 0;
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

/* n Plaetze in der Warteschlange (Millennium 32) frei? Haengt die
   Einheit, merkt es idle() */
static unsigned slots;                  /* sicher freie Plaetze: Zustand
                                           nur lesen, wenn sie weg sind  */
static void room(unsigned n)
{
    unsigned t = 0;
    while (slots < n && t++ < 4000)
        slots = (unsigned)mrd(MK_FP(mm, FIFOSTATUS)) & 0x7F;
    slots = slots < n ? 0 : slots - n;
}

/* Auftrag abgeschickt: warten, wenn der Aufrufer DDI_SYNC nicht kennt */
static unsigned done(void)
{
    if (nowait) {
        pend = 1;
        return DRV_OK;
    }
    return idle() ? DRV_ERR_IO : DRV_OK;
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
    room(16);                           /* reicht fuer den ganzen Auftrag */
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
    if (pend)                           /* Mystique: Bild im Bildspeicher */
        idle();
    cur_load();
    cur_pos();
}

static unsigned setup(void)
{
    struct mga_setup *s = (struct mga_setup *)iob;
    unsigned b = s->bpp == 8 ? 1 : s->bpp == 32 ? 4 : 2;
    ready = 0;
    nowait = 0;
    ilw = 0;
    slots = 0;
    if (pend)
        idle();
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

/* Punktwert ueber das ganze Doppelwort */
static unsigned long col(unsigned long c)
{
    if ((macc & 3) == 1)
        return (c & 0xFFFFUL) | (c << 16);
    if (!(macc & 3)) {
        c &= 0xFF;
        c |= c << 8;
        c |= c << 16;
    }
    return c;
}
/* n Doppelworte in das Datenfenster (ILOAD) */
void dout(const void __far *s, void __far *d, unsigned n);
#pragma aux dout = "push ds" "mov ds,dx" 0xF3 0x66 0xA5 "pop ds" \
    __parm [__dx __si] [__es __di] [__cx] __modify __exact [__si __di __cx];

/* DDI_LIST: Flaechen und einfarbige Bitmaps am Stueck, der Zustand der
   Einheit nur einmal. Die Bitmaps gehen als Bits ueber den Bus, Farben
   setzt die Karte ein (ILOAD mit BMONOWF, Doppelwort je Zeile). */
static void list(struct drv_ioc __far *q)
{
    const unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len, o = 0, clip = 0, r;
    unsigned long ctl = 0, k;

    q->status = DRV_ERR_CMD;
    state();
    while (o < n) {
        if (u[o] == DDIL_FILL && n - o >= sizeof(struct ddi_lfill)) {
            const struct ddi_lfill __far *f = (const struct ddi_lfill __far *)(u + o);
            if (!f->w || !f->h || f->x >= scr_w || f->y >= scr_h ||
                f->w > scr_w - f->x || f->h > scr_h - f->y)
                break;
            room(8);
            if (clip) {
                W(CXBNDRY, (unsigned long)(scr_w - 1) << 16);
                W(YTOP, 0);
                W(YBOT, mul16(scr_h - 1, pp));
                clip = 0;
            }
            k = f->fl ? OP_TRAP | D_SOLID | D_ARZERO | D_SGNZERO | D_SHFTZERO | AT_RSTR | BOP_XOR :
                        OP_TRAP | D_SOLID | D_ARZERO | D_SGNZERO | D_SHFTZERO | BOP_COPY;
            if (k != ctl) {
                ctl = k;
                W(DWGCTL, k);
            }
            W(FCOL, col(f->c));
            W(FXBNDRY, ((unsigned long)(f->x + f->w) << 16) | f->x);
            W(YDSTLEN + EXEC, ((unsigned long)f->y << 16) | f->h);
            o += sizeof(struct ddi_lfill);
        } else if (u[o] == DDIL_MONO && n - o >= sizeof(struct ddi_lmono)) {
            const struct ddi_lmono __far *m = (const struct ddi_lmono __far *)(u + o);
            unsigned dw = (m->w + 31) >> 5, l;
            o += sizeof(struct ddi_lmono);
            if (!m->w || !m->h || m->w > 2048 || m->h > 1024 ||
                m->x >= scr_w || m->y >= scr_h || m->w > scr_w - m->x || m->h > scr_h - m->y ||
                m->cx0 >= m->cx1 || m->cy0 >= m->cy1 || m->cx1 > scr_w || m->cy1 > scr_h ||
                mul16(dw, m->h) > 1792 || (n - o) >> 2 < (l = dw * m->h))
                break;
            if (!ilw) {                 /* einmal je Modus, Einheit frei */
                idle();
                *(unsigned __far *)MK_FP(mm, OPMODE) = 4;
                ilw = 1;
            }
            room(14);
            k = OP_ILOAD | D_SGNZERO | D_SHFTZERO | BOP_COPY | BLT_BMONOWF;
            if (m->fl & 1)
                k |= D_TRANSC;
            if (k != ctl) {
                ctl = k;
                W(DWGCTL, k);
            }
            W(FCOL, col(m->fg));
            W(BCOL, col(m->bg));
            W(CXBNDRY, ((unsigned long)(m->cx1 - 1) << 16) | m->cx0);
            W(YTOP, mul16(m->cy0, pp));
            W(YBOT, mul16(m->cy1 - 1, pp));
            clip = 1;
            W(AR5, 0);
            W(AR0, m->w - 1);
            W(AR3, 0);
            W(FXBNDRY, ((unsigned long)(m->x + m->w - 1) << 16) | m->x);
            W(YDSTLEN + EXEC, ((unsigned long)m->y << 16) | m->h);
            dout(u + o, MK_FP(mm, 0), l);
            slots = 0;
            o += l << 2;
        } else if (u[o] == DDIL_COLOR && n - o >= sizeof(struct ddi_lcolor)) {
            const struct ddi_lcolor __far *m = (const struct ddi_lcolor __far *)(u + o);
            unsigned dw, l;
            o += sizeof(struct ddi_lcolor);
            if (!m->w || !m->h || m->x >= scr_w || m->y >= scr_h ||
                m->w > scr_w - m->x || m->h > scr_h - m->y)
                break;
            dw = ((m->w << (unsigned)(macc & 3)) + 3) >> 2;
            if (mul16(dw, m->h) > 1792 || (n - o) >> 2 < (l = dw * m->h))
                break;
            if (!ilw) {
                idle();
                *(unsigned __far *)MK_FP(mm, OPMODE) = 4;
                ilw = 1;
            }
            room(9);
            if (clip) {
                W(CXBNDRY, (unsigned long)(scr_w - 1) << 16);
                W(YTOP, 0);
                W(YBOT, mul16(scr_h - 1, pp));
                clip = 0;
            }
            k = OP_ILOAD | D_SGNZERO | D_SHFTZERO | BOP_COPY | BLT_BFCOL;
            if (k != ctl) {
                ctl = k;
                W(DWGCTL, k);
            }
            W(AR5, 0);
            W(AR0, m->w - 1);
            W(AR3, 0);
            W(FXBNDRY, ((unsigned long)(m->x + m->w - 1) << 16) | m->x);
            W(YDSTLEN + EXEC, ((unsigned long)m->y << 16) | m->h);
            dout(u + o, MK_FP(mm, 0), l);
            slots = 0;
            o += l << 2;
        } else
            break;
    }
    r = done();                         /* auch nach einer falschen An-   */
    if (o >= n)                         /* gabe mitten in der Liste: was  */
        q->status = r;                  /* davor steht, laeuft noch       */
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
    return done();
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
    return done();
}

/* DDI_ROWS: je Zeile ein Auftrag, aber ohne zwischendurch auf die Einheit
   zu warten (sie arbeitet der Reihe nach) - nur Platz in der Warteschlange
   muss sein. Mit copy() je Zeile wartete die CPU laenger, als sie zum
   Kopieren ueber den Bus gebraucht haette (86Box, P3B-F) */
static void rows(struct drv_ioc __far *q)
{
    const struct ddi_rows __far *r = MK_FP(q->sel, q->off);
    unsigned x, y, w, h, i, n = q->len;
    unsigned long a;

    q->status = DRV_ERR_CMD;
    if (n < 9)
        return;
    x = r->x; y = r->y; w = r->w; h = r->h;
    if (!w || x >= scr_w || w > scr_w - x || y >= scr_h || h > scr_h - y || h > ((n - 8) << 3))
        return;
    state();
    W(DWGCTL, OP_BITBLT | D_SHFTZERO | BLT_BFCOL | BOP_COPY);
    W(SGN, 0);
    W(AR5, pp);
    W(FXBNDRY, ((unsigned long)(x + w - 1) << 16) | x);
    a = mul16(y, pp) + x;
    for (i = 1; i < h; i++, a += pp) {
        if (!(r->bits[i >> 3] & (1 << (i & 7))))
            continue;
        room(3);
        W(AR0, a + w - 1);
        W(AR3, a);
        W(YDSTLEN + EXEC, ((unsigned long)(y + i) << 16) | 1);
    }
    q->status = done();
}

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len > sizeof(iob) ? sizeof(iob) : q->len, i;

    for (i = 0; i < n; i++)
        iob[i] = u[i];
    switch (q->fn) {
    case DDI_INFO:                      /* Zeiger: vor SETUP "vielleicht" */
        ddi_info_put(q, dev, rev, DDIC_FILL | DDIC_COPY | DDIC_ROWS | DDIC_XMODE |
                     DDIC_SYNC | DDIC_LIST |
                     (!ready || c_ok ? DDIC_CURSOR : 0),
                     DDIB_8 | DDIB_15 | DDIB_16 | DDIB_32, 0x102B, "MGA.SYS");
        return;
    case MGA_SETUP:
        q->status = n < sizeof(struct mga_setup) ? DRV_ERR_CMD : setup();
        return;
    case DDI_SYNC:
        nowait = 1;
        q->status = pend && idle() ? DRV_ERR_IO : DRV_OK;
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
    case DDI_ROWS:
    case DDI_LIST:
        if (q->fn < DDI_ROWS && n < (q->fn == MGA_FILL ? sizeof(struct mga_fill) : sizeof(struct mga_copy))) {
            q->status = DRV_ERR_CMD;
            return;
        }
        if (!ready || !devhlp(DH_GFXFG, 0, 0, 0) || !mga_mode() || (!pend && idle())) {
            q->status = DRV_ERR_NOTREADY;   /* Sitzung hinten, Textmodus */
            return;
        }
        if (q->fn == DDI_ROWS)
            rows(q);
        else if (q->fn == DDI_LIST)
            list(q);
        else
            q->status = q->fn == MGA_FILL ? fill() : copy();
        return;
    }
    q->status = DRV_ERR_CMD;
}

/* ---- Bildwiederholrate (/R:nn, Stufe 2) ------------------------------
   Das BIOS stellt jeden VESA-Modus mit seiner Rate ein (meist 60 Hz).
   Nach jedem Einschalten eines Modus (DRV_GFX vom Kernel) liest der
   Treiber die Bildlaenge aus den CRTC-Registern (Gesamtzeile in Zeichen
   zu 8 Punkten + 5, Gesamtbild in Zeilen + 2, Erweiterungen in CRTCEXT1/
   2) und setzt die Pixel-PLL auf Rate * Punkte je Bild. TVP3026
   (Millennium, Millennium II): Pixel-PLL ueber 2Ch/2Dh, dazu P/Q der
   Loop-PLL (2Fh, 39h) - ihr N:M laesst der Treiber, wie es das BIOS fuer
   die Farbtiefe gesetzt hat. Mystique: Satz C der Pixel-PLL (4Ch-4Fh).
   Nur wenn der Takt aus der PLL kommt (MISC Bit 2-3 = 3). Beim ersten
   Mal je Modus misst der Treiber die Rate an der Bildaustastung (INSTS1
   Bit 3, eine Sekunde = 100 Systemtakte, nur mit Interrupts) und schreibt sie ins
   Protokoll (DMESG). */
static unsigned want_hz;                /* 0 = Rate des BIOS              */
static unsigned hz_w, hz_h, hz_b;       /* zuletzt gemeldeter Modus       */
#define REFK 14318UL                    /* Bezugstakt in kHz              */

unsigned long lmul(unsigned long a, unsigned long b);
#pragma aux lmul = "shl edx,16" "mov dx,ax" "shl ecx,16" "mov cx,bx" \
    "mov eax,edx" "mul ecx" "mov edx,eax" "shr edx,16" \
    __parm [__dx __ax] [__cx __bx] __value [__dx __ax] __modify [__ax __bx __cx __dx];
unsigned long ldv(unsigned long a, unsigned long b);
#pragma aux ldv = "shl edx,16" "mov dx,ax" "shl ecx,16" "mov cx,bx" \
    "mov eax,edx" "xor edx,edx" "div ecx" "mov edx,eax" "shr edx,16" \
    __parm [__dx __ax] [__cx __bx] __value [__dx __ax] __modify [__ax __bx __cx __dx];
unsigned if_on(void);
#pragma aux if_on = "pushf" "pop ax" "and ax,200h" __value [__ax];

#define VGA(r) (*(unsigned char __far *)MK_FP(mm, 0x1F00 + (r)))
static unsigned char xr(unsigned i)
{
    DAC(0) = (unsigned char)i;
    return DAC(0x0A);
}
static unsigned char crtc(unsigned i)
{
    VGA(0xD4) = (unsigned char)i;
    return VGA(0xD5);
}
static unsigned char cext(unsigned i)
{
    VGA(0xDE) = (unsigned char)i;
    return VGA(0xDF);
}

/* Punkte je Bild (mit Austastung) */
static unsigned long frame_px(void)
{
    unsigned ht, vt;
    unsigned char c7 = crtc(7);
    ht = crtc(0) + ((cext(1) & 1) << 8) + 5;
    vt = crtc(6) | ((c7 & 1) << 8) | ((c7 & 0x20) << 4) | ((cext(2) & 3) << 10);
    return lmul((unsigned long)ht << 3, vt + 2);
}

/* Pixeltakt der PLL in kHz */
static unsigned long pix_khz(void)
{
    unsigned n, m, p;
    if (TVP) {
        xw(0x2C, 0xFC); n = xr(0x2D) & 0x3F;
        xw(0x2C, 0xFD); m = xr(0x2D) & 0x3F;
        xw(0x2C, 0xFE); p = xr(0x2D) & 3;
        return ldv(lmul(8 * REFK, 65 - m), 65 - n) >> p;
    }
    m = xr(0x4C) & 0x1F;
    n = xr(0x4D) & 0x7F;
    p = xr(0x4E) & 7;
    return ldv(lmul(REFK, n + 1), (unsigned long)((m + 1) * (p + 1)));
}

static unsigned long dif(unsigned long a, unsigned long b)
{
    return a > b ? a - b : b - a;
}

/* TVP3026: Fvco = 8 * Fref * (65 - M) / (65 - N), 110-220 MHz,
   Fpix = Fvco / 2^P -> eingestellter Takt (kHz), 0 = nicht moeglich */
static unsigned long tvp_set(unsigned long f)
{
    unsigned p = 0, n, bm = 0, bn = 0, ln, lm, lp, lq, i;
    unsigned long vco = f, c, e, err = 0xFFFFFFFFUL, got, z;
    while (p < 3 && vco < 110000UL) {
        vco <<= 1;
        p++;
    }
    for (n = 3; n <= 25; n++) {         /* n = 65 - N, c = 65 - M         */
        c = ldv(lmul(vco, n) + 4 * REFK, 8 * REFK);
        if (c < 3 || c > 64)
            continue;
        e = dif(ldv(lmul(8 * REFK, c), n), vco);
        if (e < err) {
            err = e;
            bm = (unsigned)c;
            bn = n;
        }
    }
    xw(0x2C, 0xCF); ln = xr(0x2F);      /* Loop-PLL N und M des BIOS      */
    xw(0x2C, 0xDF); lm = xr(0x2F);
    if (!bn || (ln & 0xC0) != 0xC0)     /* gepackte 24 Bit u. a.: lassen  */
        return 0;
    got = ldv(lmul(8 * REFK, bm), bn) >> p;
    z = ldv(lmul(2750000UL, 65 - (ln & 0x3F)), got);   /* 100 * z        */
    lq = 0;
    lp = z <= 200 ? 0 : z <= 400 ? 1 : z <= 800 ? 2 : 3;
    if (z > 1600)
        lq = (unsigned)ldv(z, 1600) & 7;
    xw(0x2C, 0x2A);                     /* PLLEN beider PLLs aus          */
    xw(0x2F, 0);
    xw(0x2D, 0);
    xw(0x2C, 0x00);
    xw(0x2D, (unsigned char)((65 - bn) | 0xC0));
    xw(0x2D, (unsigned char)(65 - bm));
    xw(0x2D, (unsigned char)(p | 0xB0));
    xw(0x2C, 0x3F);
    for (i = 0; i < 20000 && !(xr(0x2D) & 0x40); i++)
        ;
    xw(0x39, (unsigned char)((xr(0x39) & 0xF8) | lq));
    xw(0x2C, 0x00);
    xw(0x2F, (unsigned char)ln);
    xw(0x2F, (unsigned char)(lm & 0x3F));
    xw(0x2F, (unsigned char)(lp | 0xF0));
    xw(0x2C, 0x3F);
    for (i = 0; i < 20000 && !(xr(0x2F) & 0x40); i++)
        ;
    return got;
}

/* Mystique, Satz C: Fvco = Fref * (N + 1) / (M + 1), N 100-127, M 1-31,
   ab 50 MHz; Fpix = Fvco / (P + 1), P 0/1/3/7; S nach Fvco */
static unsigned long mys_set(unsigned long f)
{
    unsigned p = 0, m, bm = 0, bn = 0, s, i;
    unsigned char c;
    unsigned long vco = f, n, e, err = 0xFFFFFFFFUL;
    while (p < 7 && vco < 50000UL) {
        vco <<= 1;
        p = p * 2 + 1;
    }
    for (m = 1; m <= 31; m++) {
        n = ldv(lmul(vco, m + 1) + REFK / 2, REFK);    /* N + 1          */
        if (n < 101 || n > 128)
            continue;
        e = dif(ldv(lmul(REFK, n), m + 1), vco);
        if (e < err) {
            err = e;
            bm = m;
            bn = (unsigned)n - 1;
        }
    }
    if (!bm)
        return 0;
    vco = ldv(lmul(REFK, bn + 1), bm + 1);
    s = vco < 100000UL ? 0 : vco < 140000UL ? 1 : vco < 180000UL ? 2 : 3;
    c = xr(0x1A);                       /* XPIXCLKCTRL: Takt aus          */
    xw(0x1A, c | 4);
    xw(0x4C, (unsigned char)bm);
    xw(0x4D, (unsigned char)bn);
    xw(0x4E, (unsigned char)(p | (s << 3)));
    for (i = 0; i < 20000 && !(xr(0x4F) & 0x40); i++)
        ;
    xw(0x1A, c & ~4);
    return ldv(vco, p + 1);
}

/* Rate an der Bildaustastung messen (eine Sekunde, 100 Takte) -> Hz */
static unsigned vs_hz(void)
{
    unsigned t0, t, n = 0, i;
    unsigned char o, v;
    t0 = ticks();
    while ((t = ticks()) == t0)
        ;
    o = VGA(0xDA) & 8;
    do {                                /* Uhr nur alle 256 Abfragen:     */
        for (i = 0; i < 256; i++) {     /* der Impuls dauert nur wenige   */
            v = VGA(0xDA) & 8;          /* Zeilen                         */
            if (v && !o)
                n++;
            o = v;
        }
    } while ((unsigned)(ticks() - t) < 100);
    return n;
}

static char *mhz(char *p, unsigned long k)
{
    unsigned d = (unsigned)ldv(k + 50, 100);    /* 0,1 MHz            */
    p = udec(p, d / 10);
    *p++ = ',';
    return udec(p, d % 10);
}

static void set_rate(unsigned w, unsigned h, unsigned bpp)
{
    unsigned long px, f, nf, got, mx;
    unsigned char di, ci, ei;
    char *p;
    if (!want_hz || !mm || bpp == 24 || !mga_mode())
        return;
    di = DAC(0);
    ci = VGA(0xD4);
    ei = VGA(0xDE);
    got = 0;
    px = frame_px();
    f = pix_khz();
    if ((VGA(0xCC) & 0x0C) == 0x0C && px && f) {
        mx = TVP ? (dev == 0x0519 ? 175000UL : 220000UL) :
             rev >= 3 ? 220000UL : 170000UL;
        nf = ldv(lmul(px, want_hz) + 500, 1000);
        if (nf > mx)
            nf = mx;
        got = lmul(dif(nf, f), 200) < f ? f : TVP ? tvp_set(nf) : mys_set(nf);
    }
    VGA(0xD4) = ci;
    VGA(0xDE) = ei;
    DAC(0) = di;
    if (w == hz_w && h == hz_h && bpp == hz_b)
        return;                         /* Meldung einmal je Modus        */
    hz_w = w; hz_h = h; hz_b = bpp;
    p = scat(line, "MGA.SYS: ");
    p = udec(p, w);
    *p++ = 'x';
    p = udec(p, h);
    *p++ = 'x';
    p = udec(p, bpp);
    if (!got) {
        p = scat(p, ", Takt nicht aus der PLL - Rate bleibt\n");
    } else {
        p = scat(p, ", Pixeltakt ");
        p = mhz(p, f);
        p = scat(p, " -> ");
        p = mhz(p, got);
        p = scat(p, " MHz, ");
        p = udec(p, (unsigned)ldv(lmul(f, 1000) + px / 2, px));
        p = scat(p, " -> ");
        p = udec(p, (unsigned)ldv(lmul(got, 1000) + px / 2, px));
        p = scat(p, " Hz");
        if (if_on()) {
            p = scat(p, ", gemessen ");
            p = udec(p, vs_hz());
            p = scat(p, " Hz");
        }
        p = scat(p, "\n");
    }
    devhlp(DH_KLOG, 0, (unsigned)line, (unsigned)(p - line));
}

/* ---- Eigener Modus 1152x864 ------------------------------------------
   Grundmodus 1024x768 des BIOS (MGA-Modus, Farbtiefe, Speicher- und
   DAC-Einstellung bleiben), dann wie im XFree86-Treiber mga (MIT,
   MGA3026Init/MGAGInit, eigene Umsetzung) die CRTC-Register mit den
   Erweiterungen CRTCEXT0-2: Zeiten in Zeichen zu 8 Punkten, Zeilen-
   laenge in 16 Byte. Zeitgebung VESA DMT 1152x864 75 Hz: 1600 x 900
   Punkte je Bild, Sync ab 1216 bis 1344 bzw. 865 bis 868, beide
   positiv (TVP3026 Register 1Dh Bit 0/1, Mystique MISC Bit 6/7). */
static struct gfx_xmode xmt[4] = {
    { 0x105, 1152, 864, 1152, 8, 0 },
    { 0x116, 1152, 864, 2304, 15, 0 },
    { 0x117, 1152, 864, 2304, 16, 0 },
    { 0x118, 1152, 864, 4608, 32, 0 }
};

static void cw(unsigned i, unsigned v)
{
    VGA(0xD4) = (unsigned char)i;
    VGA(0xD5) = (unsigned char)v;
}
static void ew(unsigned i, unsigned v)
{
    VGA(0xDE) = (unsigned char)i;
    VGA(0xDF) = (unsigned char)v;
}

/* -> 1 = umgestellt */
static int xm_set(unsigned pitch)
{
    unsigned hd = 143, hs = 151, he = 167, ht = 199;    /* Zeichen - 1   */
    unsigned vd = 863, vs = 864, ve = 867, vt = 898;    /* Zeilen - 1/-2 */
    unsigned wd = pitch >> 4;
    unsigned char di, ci, ei, e1;
    unsigned long got = 0;
    if (!mm || !mga_mode())
        return 0;
    di = DAC(0);
    ci = VGA(0xD4);
    ei = VGA(0xDE);
    if ((crtc(1) | ((cext(1) & 2) << 7)) != 127) {      /* nicht 1024 breit */
        VGA(0xD4) = ci;
        return 0;
    }
    e1 = cext(1) & 0xB8;
    cw(0x11, (ve & 0x0F) | 0x20);       /* Schreibschutz CR0-7 aus        */
    cw(0x00, ht - 4);
    cw(0x01, hd);
    cw(0x02, hd);
    cw(0x03, (ht & 0x1F) | 0x80);
    cw(0x04, hs);
    cw(0x05, ((ht & 0x20) << 2) | (he & 0x1F));
    cw(0x06, vt & 0xFF);
    cw(0x07, ((vt & 0x100) >> 8) | ((vd & 0x100) >> 7) | ((vs & 0x100) >> 6) |
             ((vd & 0x100) >> 5) | 0x10 | ((vt & 0x200) >> 4) |
             ((vd & 0x200) >> 3) | ((vs & 0x200) >> 2));
    cw(0x08, 0);
    cw(0x09, ((vd & 0x200) >> 4) | 0x40);
    cw(0x10, vs & 0xFF);
    cw(0x12, vd & 0xFF);
    cw(0x13, wd & 0xFF);
    cw(0x15, vd & 0xFF);
    cw(0x16, (vt + 1) & 0xFF);
    cw(0x18, 0xFF);
    ew(0, (cext(0) & 0x0F) | ((wd & 0x300) >> 4));
    ew(1, e1 | (((ht - 4) & 0x100) >> 8) | ((hd & 0x100) >> 7) |
          ((hs & 0x100) >> 6) | (ht & 0x40));
    ew(2, 0x80);                        /* alle Werte unter 1024          */
    cw(0x11, (ve & 0x0F) | 0x20);
    if (TVP)                            /* Sync positiv                   */
        xw(0x1D, (unsigned char)(xr(0x1D) | 3));
    else
        VGA(0xC2) = (unsigned char)(VGA(0xCC) & 0x3F);
    if ((VGA(0xCC) & 0x0C) == 0x0C)     /* Takt aus der PLL               */
        got = TVP ? tvp_set(108000UL) : mys_set(108000UL);
    VGA(0xD4) = ci;
    VGA(0xDE) = ei;
    DAC(0) = di;
    if (!got)
        devhlp(DH_KLOG, 0, (unsigned)"MGA.SYS: 1152x864 ohne PLL-Takt\n", 32);
    return 1;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const unsigned ids[4] = { 0x0519, 0x051A, 0x051B, 0x051F };
static const char *const names[4] = {
    "Millennium", "Mystique", "Millennium II", "Millennium II AGP"
};

/* "/R:" in den Argumenten -> dahinter, 0 = fehlt */
static const char __far *ropt(const char __far *a)
{
    for (; *a; a++)
        if (a[0] == '/' && (a[1] & 0xDF) == 'R' && a[2] == ':')
            return a + 3;
    return 0;
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc = 0xFFFF, i, bar;
    unsigned long v, ph;
    const char __far *a;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if ((a = ropt(r->args)) != 0) {
        for (; *a >= '0' && *a <= '9'; a++)
            want_hz = want_hz * 10 + (*a - '0');
        if (want_hz < 50 || want_hz > 160) {
            dputs("  MGA.SYS: /R:nn erwartet 50 bis 160 Hz - Rate bleibt\n");
            want_hz = 0;
        }
    }
    for (i = 0; i < 4; i++)
        if ((loc = pci_find(0x102B, ids[i], 0)) != 0xFFFF)
            break;
    g_loc = loc;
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
    p = scat(p, "h, 2D-Einheit fuer die Oberflaeche");
    if (want_hz) {
        p = scat(p, ", ");
        p = udec(p, want_hz);
        p = scat(p, " Hz");
    }
    scat(p, "\n");
    dputs(line);
    devhlp(DH_GFXREG, 0, 1, 0);         /* DRV_GFX bei jedem Wechsel      */
    devhlp(DH_GFXMODE, 0, (unsigned)xmt, 4);    /* 1152x864               */
    r->units = 0;                       /* kein Blockgeraet              */
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISPLAY, DRVB_PCI, DRVF_IOCTL | DRVF_SUSPEND | DRVF_DEINIT,
                     "Matrox Millennium/Mystique", 0, 0, 0xFF, g_loc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    case DRV_SUSPEND:                   /* Zustand stellt jede Operation  */
        if (pend)                       /* selbst ein                     */
            idle();
    case DRV_RESUME:
        r->status = DRV_OK;
        break;
    case DRV_GFX:                       /* Sitzungswechsel (Kernel)       */
        ilw = 0;
        slots = 0;
        if (pend)
            idle();
        if (r->unit && ((unsigned)r->lba & 0x3FFC) == GFX_XMODE)
            xm_set((unsigned)r->blocks[1]);     /* eigener Modus           */
        if (r->unit)                    /* VESA-Modus vorn: Rate          */
            set_rate((unsigned)r->blocks[0], (unsigned)(r->blocks[0] >> 16),
                     (unsigned)(r->blocks[1] >> 16));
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
        if (pend)
            idle();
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
