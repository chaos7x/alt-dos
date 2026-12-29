/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * TDFX.SYS - 2D-Einheit und Mauszeiger der 3dfx Voodoo Banshee, Voodoo3
 * (1000 bis 3500) und Velocity (100, 200), PCI und AGP, fuer die Oberflaeche -
 * AT-DOS 6.9, braucht einen 386. Kein 3D, kein Glide.
 *
 * CONFIG.SYS:  DEVICE=TDFX.SYS
 *
 * Aufbau wie S3VIRGE.SYS: den Bildmodus stellt das VESA-BIOS der Karte ein,
 * die Oberflaeche ruft den Treiber ueber die Grafik-DDI (docs/DDI.md).
 * Zeichnen kann statt seiner das Modul TDFX.GDR in Ring 3 (DDI_MAP); beide
 * zeichnen ueber drivers/tdfx2d.h und den Kartenkern chip/tdfx.h, dort stehen
 * auch Quellen und Eigenheiten der Einheit.
 *
 * Eingeblendet sind zwei Seiten von PCI-BAR 0: die erste mit Bildausgabe und
 * Zeiger (nur hier) und die der 2D-Register (auch fuer das Modul).
 *
 * Zeiger 64 x 64, Bild im letzten KB des Bildspeichers: je Zeile 8 Byte UND,
 * 8 Byte XOR, Art "Windows" (UND 1 und XOR 1 kehrt um).
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "../include/fapi_abi.h"
#define DDI_ROWS_OWN                    /* eigene Fassung in gfx2d.h     */
#include "gfxddi.h"
#include "drvinfo.h"
#include "tdfx2d.h"

static unsigned mm;                     /* Selektor der Seite BAR 0       */
static unsigned dm;                     /* ... der 2D-Register            */
static struct g2d g;                    /* Karte und 2D-Einheit           */
static unsigned dev, rev;
static unsigned g_loc = 0xFFFF;         /* PCI-Ort (DRV_INFO)              */
static unsigned long fb_ph;             /* Bildspeicher                   */
static unsigned char ready;             /* DDI_SETUP angenommen           */
static unsigned char ring3;             /* das Modul zeichnet (DDI_MAP)   */
static char line[100];
static char dname[32] = "3dfx";      /* DRV_INFO: Name der Karte */
static unsigned char iob[sizeof(struct ddi_cursor)];   /* Programm (Kopie) */

static unsigned char c_and[128], c_xor[128];
static short c_hx, c_hy, c_x = -32768, c_y;
static unsigned char c_have, c_ok, owner, front;
static unsigned cvr;                    /* Seite mit dem Zeigerbild       */
static unsigned long cvr_ph;            /* deren Adresse                  */
static unsigned long c_at;              /* seine Stelle im Bildspeicher   */

#define T_RD(r)     hm_rd32((HWREGS)MK_FP(mm, 0), r)
#define T_WR(r, v)  hm_wr32((HWREGS)MK_FP(mm, 0), r, v)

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

/* Steht vorn ein erweiterter Modus, linear und mit unserer Zeilenlaenge?
   -> 0 = bereit */
static int enter(void)
{
    unsigned long v = T_RD(TI_PROCCFG);
    if (v == 0xFFFFFFFFUL || !(v & TV_ON) || v & TV_TILED ||
        ((unsigned)T_RD(TI_STRIDE) & 0x3FFF) != g.k.v.pitch || T_RD(TI_START) & 0xFFFFFF)
        return 1;
    return g.pend ? 0 : idle();
}

/* ---- Zeiger ------------------------------------------------------------- */
static void cur_off(void)
{
    T_WR(TI_PROCCFG, T_RD(TI_PROCCFG) & ~TV_CURSOR);
}

static void cur_pos(void)
{
    short x, y;
    if (c_x == -32768 || !c_have) {
        cur_off();
        return;
    }
    x = c_x - c_hx + 64;                /* Ecke unten rechts: ein Zeiger, */
    y = c_y - c_hy + 64;                /* der links oder oben heraus-    */
    if (x < 0) x = 0;                   /* ragt, geht von selbst          */
    if (y < 0) y = 0;
    T_WR(TI_CURLOC, (unsigned long)(unsigned)(y & 0x7FF) << 16 | (unsigned)(x & 0x7FF));
    T_WR(TI_PROCCFG, (T_RD(TI_PROCCFG) & ~TV_X11) | TV_CURSOR);
}

/* Bild (oben links 32 x 32, der Rest durchsichtig), Farben, Stelle */
static void cur_load(void)
{
    unsigned char __far *v = MK_FP(cvr, (unsigned)c_at & 0xFFF);
    unsigned r, b;
    for (r = 0; r < 64; r++)
        for (b = 0; b < 8; b++) {
            v[r * 16 + b] = r < 32 && b < 4 ? c_and[r * 4 + b] : 0xFF;
            v[r * 16 + b + 8] = r < 32 && b < 4 ? c_xor[r * 4 + b] : 0;
        }
    T_WR(TI_CURADDR, c_at);
    T_WR(TI_CURC0, 0UL);                /* schwarz                        */
    T_WR(TI_CURC1, 0xFFFFFFUL);         /* weiss                          */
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
    unsigned long need;
    if (g.pend || ring3)
        idle();
    ring3 = 0;
    ready = 0;
    c_ok = 0;
    g.nowait = 0;
    g.bad = 0;
    if (!tdfx_adopt(&g.k.v, s->w, s->h, s->pitch, (uint8_t)s->bpp))
        return DRV_ERR_CMD;
    g.k.w = s->w;
    g.k.h = s->h;
    owner = (unsigned char)devhlp(DH_GFXFG, 0, 1, 0);  /* auch von hinten */
    front = devhlp(DH_GFXFG, 0, 0, 0) == owner && owner;
    if (front && enter())               /* gekachelt, Seitenwechsel       */
        return DRV_ERR_CMD;
    need = hw_mul16(s->pitch, s->h) + 1024;
    c_at = ((unsigned long)(s->mem_kb > 16384 ? 16384 : s->mem_kb) << 10) - 1024;
    if (s->mem_kb >= 64 && need <= c_at) {
        need = (fb_ph + c_at) & ~0xFFFUL;
        if (!cvr) {                     /* einmal einblenden (Plaetze sind
                                           knapp)                         */
            cvr_ph = need;
            cvr = devhlp(DH_PHYSMAP, (unsigned)(cvr_ph >> 16), 0x1000,
                         (unsigned)cvr_ph);
        }
        /* dahinter gekachelt? Dann laege das Bild woanders */
        need = (T_RD(TI_LFBCFG) & 0x1FFFUL) << 12;
        c_ok = cvr && cvr_ph == ((fb_ph + c_at) & ~0xFFFUL) && (!need || need > c_at);
    }
    ready = 1;
    cur_show();
    return DRV_OK;
}

/* DDI_MAP: ab jetzt zeichnet TDFX.GDR in Ring 3 ueber dieselben Register, die
   Einheit ist dann frei. Ist die Sitzung hinten, stimmt die Antwort bis auf
   regs = 0; DRV_ERR_CMD: hier geht es nie */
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
    m->regs_max = 0x0FFF;
    m->curs_ok = 2;                     /* Zeiger bleibt hier             */
    for (i = 0; i < 8; i++)
        m->module[i] = "TDFX.GDR"[i];
    if (devhlp(DH_GFXFG, 0, 0, 0) == owner && !enter() && !idle()) {
        m->regs = devhlp(DH_GFXMAP, 0, dm, 0);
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
                     DDIB_8 | DDIB_15 | DDIB_16 | DDIB_32, TD_VENDOR, "TDFX.SYS");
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
        if (ring3) {                    /* nicht zwei Zeichner            */
            q->status = DRV_ERR_NOTREADY;
            return;
        }
        if (q->fn < DDI_ROWS && n < (q->fn == DDI_FILL ? sizeof(struct ddi_fill) : sizeof(struct ddi_copy))) {
            q->status = DRV_ERR_CMD;
            return;
        }
        if (!ready || !devhlp(DH_GFXFG, 0, 0, 0) || enter()) {
            q->status = DRV_ERR_NOTREADY;   /* Sitzung hinten, Textmodus */
            return;
        }
        g.st = 0;                       /* Zustand jedes Mal ganz         */
        g.slots = 0;
        i = q->fn == DDI_ROWS ? g2_rows(&g, (struct ddi_rows __far *)u, q->len) :
            q->fn == DDI_LIST ? g2_list(&g, u, q->len, g.k.v.sh) :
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
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc;
    unsigned long v, ph;
    char *p;

    r->units = 0;                       /* kein Blockgeraet              */
    r->status = DRV_ERR_NODEV;
    dev = TD_VOODOO3;
    loc = pci_find(TD_VENDOR, TD_VOODOO3, 0);
    if (loc == 0xFFFF) {
        dev = TD_BANSHEE;
        loc = pci_find(TD_VENDOR, TD_BANSHEE, 0);
    }
    g_loc = loc;
    if (loc == 0xFFFF) {
        dputs("  TDFX.SYS: keine 3dfx Banshee, Voodoo3 oder Velocity gefunden\n");
        return;
    }
    rev = (unsigned)pci_rd(loc, 0x08) & 0xFF;
    ph = pci_rd(loc, 0x10);
    v = pci_rd(loc, 0x14);
    if ((ph | v) & 1 || !(ph & ~0xFUL) || !(v & ~0xFUL)) {
        dputs("  TDFX.SYS: Register nicht erreichbar (BAR)\n");
        return;
    }
    ph &= ~0xFUL;
    fb_ph = v & ~0xFUL;
    v = pci_rd(loc, 0x04);
    /* Speicher an, eigene Buszugriffe aus: die Register sind mit DDI_MAP auch
       in Ring 3, darueber darf keiner an fremden Speicher kommen */
    if ((v & 6) != 2)
        pci_wr(loc, 0x04, ((unsigned)v & ~4u) | 2, 2);
    mm = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), 0x1000, (unsigned)ph);
    ph += TD_2D;
    if (mm)
        dm = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), 0x1000, (unsigned)ph);
    if (!dm) {
        dputs("  TDFX.SYS: kein Platz zum Einblenden der Register\n");
        return;
    }
    g.k.v.r = MK_FP(dm, 0);
    scat(scat(dname, "3dfx "), dev == TD_BANSHEE ? "Voodoo Banshee" :
         (unsigned)(pci_rd(loc, 0x2C) >> 16) == 0x4B ? "Velocity 100" : "Voodoo3");
    p = scat(scat(line, "  "), dname);
    p = scat(p, " (PCI ");
    p = hex(p, loc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (loc >> 3) & 31, 2);
    p = scat(p, "), Register bei ");
    p = hex(p, ph - TD_2D, 8);
    scat(p, "h, 2D-Einheit\n");
    dputs(line);
    devhlp(DH_GFXREG, 0, 1, 0);         /* DRV_GFX bei jedem Wechsel      */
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
        if (g.pend || ring3)            /* selbst ein                     */
            idle();
    case DRV_RESUME:
        r->status = DRV_OK;
        break;
    case DRV_GFX:                       /* Sitzungswechsel (Kernel)       */
        if (g.pend || ring3)            /* gleich kommt ein anderer Modus; */
            g2_idle(&g);                /* Ring 3: wer weiss, was laeuft  */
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
