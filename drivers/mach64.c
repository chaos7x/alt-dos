/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MACH64.SYS - 2D-Einheit und Mauszeiger der ATI-Mach64-Familie fuer die
 * Oberflaeche - AT-DOS 6.7, braucht einen 386 und PCI oder AGP
 *
 * CONFIG.SYS:  DEVICE=MACH64.SYS
 *
 * Mach64 GX/CX, CT/ET, VT/VT-B/VT3/VT4, 3D Rage, Rage II/II+/IIC, Rage
 * LT/LT Pro, Rage Pro, Rage XL/XC, Rage Mobility. Die ISA- und VLB-Karten
 * des GX nicht: dort liegt kein PCI-Fenster fuer die Register.
 *
 * Wie S3VIRGE.SYS: den Bildmodus stellt das VESA-BIOS der Karte ein, die
 * Oberflaeche ruft den Treiber ueber die Grafik-DDI (docs/DDI.md). Jeder
 * Aufruf stellt die Einheit vollstaendig ein; mit DDI_SYNC laeuft sie
 * neben der CPU her.
 *
 * Seit 6.9 zweiteilig (docs/DDI.md "Zweiteilige Grafiktreiber"): zeichnen
 * kann statt seiner das Modul M64.GDR in Ring 3 (DDI_MAP). Beide zeichnen
 * ueber drivers/m642d.h und den Kartenkern chip/m64.h; Register und
 * Eigenheiten der Einheit stehen dort. Der Mauszeiger bleibt hier.
 *
 * Zeiger 64 x 64 zu 2 Bit je Punkt (0 = Farbe 0, 1 = Farbe 1, 2 =
 * durchsichtig, 3 = umgekehrt), Bild kurz vor dem Ende des Bildspeichers.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "../include/fapi_abi.h"
#define DDI_ROWS_OWN                    /* eigene Fassung in gfx2d.h     */
#include "gfxddi.h"
#include "drvinfo.h"
#include "m642d.h"

static unsigned mm;                     /* Selektor der Register          */
static unsigned dev, rev;
static unsigned g_loc = 0xFFFF;         /* PCI-Ort (DRV_INFO)              */
static unsigned long fb_ph;             /* Bildspeicher                   */
static struct g2d g;                    /* Karte und 2D-Einheit           */
static unsigned char ready;             /* DDI_SETUP angenommen           */
static unsigned char ring3;             /* das Modul zeichnet (DDI_MAP)   */
static char line[100];
static char dname[32] = "ATI";       /* DRV_INFO: Name der Karte */
static unsigned char iob[sizeof(struct ddi_cursor)];   /* Programm (Kopie) */

static unsigned char c_and[128], c_xor[128];
static short c_hx, c_hy, c_x = -32768, c_y;
static unsigned char c_have, c_ok, owner, front;
static unsigned cvr;                    /* Seite mit dem Zeigerbild       */
static unsigned long cvr_ph;            /* deren Adresse                  */
static unsigned c_kb;                   /* Stelle des Bildes in KB        */

#define W(r, v)  hm_wr32(g.k.m.regs, (r), (unsigned long)(v))
#define RD(r)    hm_rd32(g.k.m.regs, (r))

/* ---- Einheit ------------------------------------------------------------ */
static int g2_late(struct g2d *d, uint16_t n)   /* Frist 1 s wie MGA.SYS  */
{
    static unsigned t0;
    (void)d;
    if (!n)
        t0 = ticks();
    return (unsigned)(ticks() - t0) > 100;
}
/* frei? -> 0, 1 = haengt (dann aus) */
static int idle(void)
{
    if (!g2_idle(&g))
        return 0;
    ready = 0;
    return 1;
}
/* Modus der Oberflaeche an? -> 0 = bereit */
static int enter(void)
{
    if (!m64_mode(&g.k.m))
        return 1;
    return g.pend ? 0 : idle();
}

/* ---- Zeiger (Register ohne Warteschlange) ------------------------------- */
static void cur_en(unsigned char on)
{
    unsigned char __far *p = MK_FP(mm, M64_GEN_TEST);
    unsigned char v = *p;
    if ((v & M64_CUR_EN) != on)
        *p = v & ~M64_CUR_EN | on;
}
static void cur_off(void)
{
    if (mm)
        cur_en(0);
}

static void cur_pos(void)
{
    short x, y;
    unsigned xo = 0, yo = 0;
    if (c_x == -32768 || !c_have) {
        cur_off();
        return;
    }
    x = c_x - c_hx;
    y = c_y - c_hy;
    if (x < 0) {                        /* Rand: erste Spalten weglassen  */
        xo = x < -63 ? 63 : -x;
        x = 0;
    }
    if (y < 0) {
        yo = y < -63 ? 63 : -y;
        y = 0;
    }
    W(M64_CUR_OFFSET, ((unsigned long)c_kb << 7) + (yo << 1));
    W(M64_CUR_OFF, m64_xy(yo, xo));
    W(M64_CUR_POSN, m64_xy(y, x));
    cur_en(M64_CUR_EN);
}

/* Bild (oben links 32 x 32, der Rest durchsichtig) und Farben */
static void cur_load(void)
{
    unsigned char __far *v = MK_FP(cvr, 0);
    unsigned r, b, i, k, a, x, w;
    for (r = 0; r < 64; r++)
        for (b = 0; b < 8; b++) {
            w = 0xAAAA;                 /* durchsichtig                   */
            if (r < 32 && b < 4) {
                i = r * 4 + b;
                a = c_and[i];
                x = c_xor[i];
                for (k = 0, w = 0; k < 8; k++, a <<= 1, x <<= 1)
                    w = w >> 2 | (a & 0x80 ? 0x8000U : 0) | (x & 0x80 ? 0x4000U : 0);
            }
            v[r * 16 + b * 2] = (unsigned char)w;
            v[r * 16 + b * 2 + 1] = (unsigned char)(w >> 8);
        }
    W(M64_CUR_CLR0, 0);                     /* schwarz                        */
    W(M64_CUR_CLR1, 0xFFFFFFFFUL);          /* weiss                          */
}

/* Zeiger herstellen, wenn die Oberflaeche vorn steht */
static void cur_show(void)
{
    if (!c_ok || !front || !c_have || enter())
        return;
    cur_load();
    cur_pos();
}

/* ---- Auftraege ----------------------------------------------------------- */
static unsigned setup(void)
{
    struct ddi_setup *s = (struct ddi_setup *)iob;
    unsigned kb;
    unsigned long need;
    if (g.pend || ring3)
        idle();
    ring3 = 0;
    ready = 0;
    c_ok = 0;
    g.nowait = 0;
    g.bad = 0;
    if (!m64_adopt(&g.k.m, s->w, s->h, s->pitch, (uint8_t)s->bpp))
        return DRV_ERR_CMD;
    g.k.w = s->w;
    g.k.h = s->h;
    owner = (unsigned char)devhlp(DH_GFXFG, 0, 1, 0);  /* auch von hinten */
    front = devhlp(DH_GFXFG, 0, 0, 0) == owner && owner;
    /* die letzten 4 KB nie: unter den Registern ist der Bildspeicher im
       Fenster verdeckt */
    kb = s->mem_kb > 8192 ? 8192 : s->mem_kb;
    need = hw_mul16(s->pitch, s->h) + 8192;
    if (kb >= 256 && need <= (unsigned long)kb << 10) {
        c_kb = (kb & ~3U) - 8;
        need = fb_ph + ((unsigned long)c_kb << 10);
        if (!cvr) {                     /* einmal einblenden (Plaetze sind
                                           knapp)                         */
            cvr_ph = need;
            cvr = devhlp(DH_PHYSMAP, (unsigned)(cvr_ph >> 16), 0x1000,
                         (unsigned)cvr_ph);
        }
        c_ok = cvr && cvr_ph == need;
    }
    ready = 1;
    cur_show();
    return DRV_OK;
}

/* DDI_MAP: ab jetzt zeichnet M64.GDR in Ring 3 ueber dieselben Register. Ist
   die Sitzung hinten, stimmt die Antwort bis auf regs = 0; DRV_ERR_CMD: hier
   geht es nie */
static unsigned map(void)
{
    struct ddi_map *m = (struct ddi_map *)iob;
    unsigned i, r = DRV_ERR_NOTREADY;
    if (!ready || !owner)
        return DRV_ERR_CMD;
    for (i = 0; i < sizeof(struct ddi_map); i++)
        iob[i] = 0;
    m->size = sizeof(struct ddi_map);
    m->dev = dev;
    m->rev = rev;
    m->regs_max = 0xFFF;
    m->curs_ok = 2;                     /* Zeiger bleibt hier             */
    for (i = 0; i < 7; i++)
        m->module[i] = "M64.GDR"[i];
    if (devhlp(DH_GFXFG, 0, 0, 0) == owner && !enter() && !idle()) {
        m->regs = devhlp(DH_GFXMAP, 0, mm, 0);
        if (!m->regs)
            return DRV_ERR_CMD;
        r = DRV_OK;
    }
    ring3 = 1;
    return r;
}

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len > sizeof(iob) ? sizeof(iob) : q->len, i;
    static const unsigned char err[3] = { DRV_OK, DRV_ERR_CMD, DRV_ERR_IO };

    for (i = 0; i < n; i++)
        iob[i] = u[i];
    switch (q->fn) {
    case DDI_INFO:                      /* Zeiger: vor SETUP "vielleicht" */
        ddi_info_put(q, dev, rev, DDIC_FILL | DDIC_COPY | DDIC_ROWS | DDIC_SYNC |
                     DDIC_LIST | DDIC_LINE | DDIC_ROP | DDIC_MAP |
                     (!ready || c_ok ? DDIC_CURSOR : 0),
                     DDIB_8 | DDIB_15 | DDIB_16 | DDIB_32, 0x1002, "MACH64.SYS");
        return;
    case DDI_SETUP:
        q->status = n < sizeof(struct ddi_setup) ? DRV_ERR_CMD : setup();
        return;
    case DDI_MAP:
        if (n < sizeof(struct ddi_map)) {
            q->status = DRV_ERR_CMD;
            return;
        }
        q->status = map();
        if (q->status != DRV_ERR_CMD)
            for (i = 0; i < sizeof(struct ddi_map); i++)
                u[i] = iob[i];
        return;
    case DDI_SYNC:
        g.nowait = 1;
        q->status = g.pend && idle() ? DRV_ERR_IO : DRV_OK;
        return;
    case DDI_CURSOR: {
        struct ddi_cursor *c = (struct ddi_cursor *)iob;
        if (n < sizeof(struct ddi_cursor) || !ready || !c_ok) {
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
    case DDI_CURPOS: {
        struct ddi_curpos *c = (struct ddi_curpos *)iob;
        if (n < sizeof(struct ddi_curpos) || !c_ok) {
            q->status = DRV_ERR_CMD;
            return;
        }
        c_x = c->x;
        c_y = c->y;
        if (front && owner && devhlp(DH_GFXFG, 0, 0, 0) == owner)
            cur_pos();
        q->status = DRV_OK;
        return;
    }
    case DDI_FILL:
    case DDI_COPY:
    case DDI_ROWS:
    case DDI_LIST:
        if (q->fn < DDI_ROWS && n < (q->fn == DDI_FILL ? sizeof(struct ddi_fill) : sizeof(struct ddi_copy))) {
            q->status = DRV_ERR_CMD;
            return;
        }
        if (ring3 || !ready || !devhlp(DH_GFXFG, 0, 0, 0) || enter()) {
            q->status = DRV_ERR_NOTREADY;   /* nicht zwei Zeichner; Sitzung */
            return;                     /* hinten, Textmodus              */
        }
        g.st = 0;                       /* Zustand jedes Mal ganz         */
        g.slots = 0;
        i = q->fn == DDI_ROWS ? g2_rows(&g, (struct ddi_rows __far *)u, q->len) :
            q->fn == DDI_LIST ? g2_list(&g, u, q->len, g.k.m.bsh) :
            q->fn == DDI_FILL ? g2_fill(&g, (struct ddi_fill __far *)iob) :
                                g2_copy(&g, (struct ddi_copy __far *)iob);
        if (i == G2_IO)
            ready = 0;
        q->status = err[i];
        return;
    }
    q->status = DRV_ERR_CMD;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* PCI-Kennungen = zwei Buchstaben, wie in CHIP_ID (X.Org atimach64probe.c) */
static const char ids[] = "GXCXCTETVTGTVUGULGVVGVGWGYGZGBGDGIGPGQ"
                          "LBLDLILPLQGLGMGNGOGRGSLMLNLRLS";

/* Register bei fb_ph + top? Nur lesen: die Kennung des Chips muss passen */
static int regs(unsigned long top)
{
    unsigned long ph = fb_ph + top - 0x1000;
    unsigned v;
    mm = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), 0x1000, (unsigned)ph);
    if (!mm)
        return 0;
    g.k.m.regs = MK_FP(mm, 0);
    v = (unsigned)RD(M64_CHIP_ID);
    rev = (unsigned)(RD(M64_CHIP_ID) >> 24);
    return v == dev || (dev == 0x4758 && v == 0x00D7) ||
           (dev == 0x4358 && v == 0x0057) || (dev == 0x4754 && v == 0x5654);
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc = 0xFFFF, i;
    unsigned long v;
    char *p, a, b;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    for (i = 0; ids[i]; i += 2) {
        dev = (unsigned)(unsigned char)ids[i] << 8 | (unsigned char)ids[i + 1];
        if ((loc = pci_find(0x1002, dev, 0)) != 0xFFFF)
            break;
    }
    g_loc = loc;
    if (loc == 0xFFFF) {
        dputs("  MACH64.SYS: keine ATI Mach64 oder Rage (PCI/AGP) gefunden\n");
        return;
    }
    v = pci_rd(loc, 0x10);
    fb_ph = v & ~0xFFFFFFUL;            /* 16 MB ausgerichtet             */
    if ((v & 1) || !fb_ph) {
        dputs("  MACH64.SYS: Register nicht erreichbar (BAR)\n");
        return;
    }
    v = pci_rd(loc, 0x04);
    /* Speicher an, eigene Buszugriffe aus: die Register sind mit DDI_MAP auch
       in Ring 3, darueber darf keiner an fremden Speicher kommen */
    if ((v & 6) != 2)
        pci_wr(loc, 0x04, ((unsigned)v & ~4u) | 2, 2);
    if (!regs(0x800000UL) &&
        ((dev != 0x4758 && dev != 0x4358) || !regs(0x400000UL))) {
        dputs("  MACH64.SYS: Register nicht gefunden\n");
        return;
    }
    m64_id(&g.k.m, dev, (uint8_t)rev);
    a = (char)(dev >> 8);
    b = (char)dev;
    p = scat(scat(dname, "ATI "), a == 'C' || a == 'V' || b == 'X' ? "Mach64 " :
             a == 'L' ? "Rage LT " : b == 'T' ? "3D Rage " : b == 'U' ? "Rage II+ " :
             b >= 'V' ? "Rage IIC " : b == 'B' || b == 'D' || b == 'I' || b == 'P' ||
             b == 'Q' ? "Rage Pro " : "Rage XL ");
    *p++ = a;
    *p++ = b;
    *p = 0;
    p = scat(scat(line, "  "), dname);
    p = scat(p, " (PCI ");
    p = hex(p, loc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (loc >> 3) & 31, 2);
    scat(p, "), 2D-Einheit fuer die Oberflaeche\n");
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
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISPLAY, DRVB_PCI, DRVF_IOCTL | DRVF_SUSPEND | DRVF_DEINIT,
                     dname, 0, 0, 0xFF, g_loc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    case DRV_SUSPEND:                   /* Zustand stellt jede Operation  */
        if (g.pend || ring3)                       /* selbst ein                     */
            idle();
    case DRV_RESUME:
        r->status = DRV_OK;
        break;
    case DRV_GFX:                       /* Sitzungswechsel (Kernel)       */
        if (g.pend || ring3)            /* gleich kommt ein anderer Modus */
            idle();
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
        if (g.pend || ring3)
            idle();
        if (front && c_ok)
            cur_off();
        devhlp(DH_GFXMAP, 0, 0, 0);
        devhlp(DH_GFXREG, 0, 0, 0);
        ready = 0;
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
