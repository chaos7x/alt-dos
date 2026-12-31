/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * VMSVGA.SYS - Grafik von VMware (SVGA II, PCI 15AD:0405) fuer die Ober-
 * flaeche - AT-DOS 6.9, braucht einen 386 und PCI
 *
 * CONFIG.SYS:  DEVICE=VMSVGA.SYS
 *
 * Die Karte jeder VM von VMware (Fusion, Workstation, ESXi); QEMU bildet sie
 * mit -vga vmware nach. Den Bildmodus stellt das VESA-BIOS ein, der Treiber
 * gibt dazu: den Mauszeiger des Gastgebers, Kopien im Bild durch die Karte
 * (Flaechen nur, wenn sie es meldet - VMware tut das nicht mehr) und die
 * Aufloesungen in xmt, die das BIOS nicht kennt.
 *
 * Nur Ring 0, kein Modul *.GDR: ob die Karte fertig ist, sagt nur ein Port,
 * und die CPU schreibt hier so schnell in den Bildspeicher wie in den eigenen.
 * Aus demselben Grund kein DDI_LIST: Text und Bilder kann die Karte nicht.
 *
 * Kartenkern chip/vmsvga.h. Gebaut mit -zu: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "../include/fapi_abi.h"
#include "netlib.h"                     /* fent                           */
#define DDI_ROWS_OWN                    /* gestreckte Zeilen: CPU         */
#include "gfxddi.h"
#include "drvinfo.h"
#include "../include/vmtools.h"          /* VMSVGA_FIT                     */
#include "chip/vmsvga.h"

static struct vmsvga k;
static unsigned g_loc = 0xFFFF;         /* PCI-Ort (DRV_INFO)             */
static unsigned rev;
static unsigned mw, mh, mp, mb;         /* Modus vorn (DRV_GFX)           */
static unsigned sw, sh, sp, sb;         /* Modus der Oberflaeche (SETUP)  */
static unsigned char ready;             /* DDI_SETUP angenommen           */
static unsigned char pend;              /* Auftraege laufen vielleicht    */
static unsigned char nowait;            /* Aufrufer wartet mit DDI_SYNC   */
static unsigned char polls;             /* DH_POLL angemeldet             */
static unsigned char owner, front;
static char line[100];
static char dname[32] = "VMware SVGA II";
static unsigned char iob[sizeof(struct ddi_cursor)];   /* Programm (Kopie) */

static unsigned char c_and[128], c_xor[128];
static short c_hx, c_hy, c_x = -32768, c_y;
static unsigned char c_have, c_shown;
#define C_OK    (k.caps & VMS_CAP_CURSOR)

/* warten, bis die Karte fertig ist -> 0, 1 = haengt (dann aus) */
static int idle(void)
{
    unsigned t0 = ticks();
    pend = 0;
    if (!k.on)
        return 0;
    while (vms_busy(&k))
        if ((unsigned)(ticks() - t0) > 100) {
            ready = 0;
            return 1;
        }
    return 0;
}
/* Platz fuer einen Auftrag -> 0, 1 = haengt */
static int room(void)
{
    if (vms_room(&k, VMS_ROOM))
        return 0;
    vms_kick(&k);
    return idle() || !vms_room(&k, VMS_ROOM);
}

/* Karte ohne VMS_CAP_TRACES: was die CPU gezeichnet hat, meldet der Nachlauf
   (er unterbricht den Treiber nie). Ohne vms_kick: die Karte holt es, wenn
   sie das naechste Bild ausgibt */
static unsigned poll(void __far *p)
{
    (void)p;
    if (k.on && !k.traces && vms_empty(&k)) {
        vms_live(&k);
        vms_upd(&k, 0, 0, k.w, k.h);
    }
    return 0;
}

static void cur_pos(void)
{
    unsigned char on = c_x != -32768 && c_have;
    if (!on && !c_shown)
        return;
    vms_curpos(&k, on ? (unsigned)c_x : 0, on ? (unsigned)c_y : 0, on);
    c_shown = on;
}
static void cur_off(void)
{
    if (c_shown)
        vms_curpos(&k, 0, 0, 0);
    c_shown = 0;
}
static void cur_show(void)
{
    if (!C_OK || !front || !c_have || !k.on || room())
        return;
    vms_cursor(&k, c_and, c_xor, c_hx, c_hy);
    vms_kick(&k);                       /* Form vor der Stelle            */
    pend = 1;
    cur_pos();
}

/* Ring aus, der naechste Modus kommt */
static void leave(void)
{
    if (!k.on)
        return;
    if (pend)
        idle();
    cur_off();
    vms_leave(&k);
}
/* Ring an im Modus vorn -> 1 */
static int enter(void)
{
    if (k.on && k.w == mw && k.h == mh && k.pitch == mp && k.bpp == mb)
        return 1;
    leave();
    if (!vms_enter(&k, mw, mh, mp, (uint8_t)mb))
        return 0;
    if (!k.traces && !polls) {
        if (devhlp(DH_POLL, 0, fent(0, poll), 4)) {     /* bliebe stehen  */
            vms_leave(&k);
            return 0;
        }
        polls = 1;
    }
    return 1;
}

/* ---- Auftraege ----------------------------------------------------------- */
static unsigned setup(void)
{
    struct ddi_setup *s = (struct ddi_setup *)iob;
    if (pend)
        idle();
    ready = 0;
    nowait = 0;
    owner = (unsigned char)devhlp(DH_GFXFG, 0, 1, 0);  /* auch von hinten */
    front = devhlp(DH_GFXFG, 0, 0, 0) == owner && owner;
    /* hoeheres Bild als der Modus (Platz dahinter): kann die Karte nicht */
    if (front && (s->w != mw || s->h != mh || s->pitch != mp || s->bpp != mb || !enter()))
        return DRV_ERR_CMD;
    sw = s->w; sh = s->h; sp = s->pitch; sb = s->bpp;
    ready = 1;
    cur_show();
    return DRV_OK;
}

static int in(unsigned x, unsigned y, unsigned w, unsigned h)
{
    return w && h && x < k.w && y < k.h && w <= k.w - x && h <= k.h - y;
}

/* Aufloesungen, die im BIOS fehlen koennen. Grundmodus 0: den sucht der
   Kernel (gleiche Farbtiefe). Hinten zwei Plaetze fuer die Groesse des Fensters
   (VMSVGA_FIT): abwechselnd, denn geht der neue nicht, muss der alte noch
   einzustellen sein */
#define NFIX 8                          /* feste, dahinter zwei nach Mass  */
#define NXMT (NFIX + 2)
static struct gfx_xmode xmt[NXMT] = {
    { 0, 1280, 800, 2560, 16, 0 },  { 0, 1280, 800, 5120, 32, 0 },
    { 0, 1440, 900, 2880, 16, 0 },  { 0, 1440, 900, 5760, 32, 0 },
    { 0, 1680, 1050, 3360, 16, 0 }, { 0, 1680, 1050, 6720, 32, 0 },
    { 0, 1920, 1080, 3840, 16, 0 }, { 0, 1920, 1080, 7680, 32, 0 }
};

static unsigned char fitn;              /* zuletzt belegter Platz (1, 2)  */
static unsigned maxw, maxh;             /* Karte und Oberflaeche (SCR_WMAX,
                                           SCR_HMAX in gui/gui.h)         */

/* Groesse f einrichten: Breite durch 8, Grenzen der Oberflaeche und der Karte
   -> 0 = gibt es jetzt */
static int fit(struct vmt_fit *f)
{
    struct gfx_xmode *x;
    unsigned i, w = f->w & ~7u, h = f->h, b = ready ? sb : 32;
    if (!w && !h)
        return 0;                       /* nur gefragt, ob es geht        */
    if (w < 640)
        w = 640;
    if (h < 480)
        h = 480;
    if (w > maxw)
        w = maxw;
    if (h > maxh)
        h = maxh;
    f->w = w;
    f->h = h;
    for (i = 0; i < NXMT; i++)
        if (xmt[i].width == w && xmt[i].height == h && xmt[i].bpp == b)
            return 0;
    fitn = fitn == 1 ? 2 : 1;
    x = &xmt[NFIX - 1 + fitn];
    x->base = 0;
    x->width = w;
    x->height = h;
    x->bpp = b;
    x->pitch = w * (b == 8 ? 1 : b == 32 ? 4 : 2);
    return devhlp(DH_GFXMODE, 0, (unsigned)xmt, NXMT) != 0;
}

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len > sizeof(iob) ? sizeof(iob) : q->len, i;

    for (i = 0; i < n; i++)
        iob[i] = u[i];
    q->status = DRV_ERR_CMD;
    switch (q->fn) {
    case DDI_INFO:
        ddi_info_put(q, 0x0405, rev, DDIC_SYNC | DDIC_XMODE |
                     (k.caps & VMS_CAP_COPY ? DDIC_COPY : 0) |
                     (k.caps & VMS_CAP_FILL ? DDIC_FILL : 0) |
                     (C_OK ? DDIC_CURSOR : 0),
                     DDIB_8 | DDIB_15 | DDIB_16 | DDIB_32, 0x15AD, "VMSVGA.SYS");
        return;
    case DDI_SETUP:
        if (n >= sizeof(struct ddi_setup))
            q->status = setup();
        return;
    case DDI_SYNC:
        nowait = 1;
        q->status = pend && idle() ? DRV_ERR_IO : DRV_OK;
        return;
    case DDI_CURSOR: {
        struct ddi_cursor *c = (struct ddi_cursor *)iob;
        if (n < sizeof(struct ddi_cursor) || !ready || !C_OK)
            return;
        c_hx = c->hx;
        c_hy = c->hy;
        for (i = 0; i < 128; i++) {
            c_and[i] = c->andm[i];
            c_xor[i] = c->xorm[i];
        }
        c_have = 1;
        cur_show();
        q->status = DRV_OK;
        return;
    }
    case DDI_CURPOS: {
        struct ddi_curpos *c = (struct ddi_curpos *)iob;
        if (n < sizeof(struct ddi_curpos) || !C_OK)
            return;
        c_x = c->x;
        c_y = c->y;
        if (front && k.on)
            cur_pos();
        q->status = DRV_OK;
        return;
    }
    case VMSVGA_FIT:                    /* Groesse des Fensters (VMTOOLS) */
        if (n < sizeof(struct vmt_fit))
            return;
        if (!fit((struct vmt_fit *)iob)) {
            for (i = 0; i < sizeof(struct vmt_fit); i++)
                u[i] = iob[i];
            q->status = DRV_OK;
        }
        return;
    case DDI_FILL:
    case DDI_COPY:
        if (n < (q->fn == DDI_FILL ? sizeof(struct ddi_fill) : sizeof(struct ddi_copy)) ||
            !(k.caps & (q->fn == DDI_FILL ? VMS_CAP_FILL : VMS_CAP_COPY)))
            return;
        if (!ready || !front || !k.on || !vms_live(&k) || !devhlp(DH_GFXFG, 0, 0, 0)) {
            q->status = DRV_ERR_NOTREADY;       /* Sitzung hinten, Modus neu */
            return;
        }
        if (q->fn == DDI_FILL) {
            struct ddi_fill *f = (struct ddi_fill *)iob;
            if (!in(f->x, f->y, f->w, f->h))
                return;
            if (!room())
                vms_rect(&k, f->x, f->y, f->w, f->h, f->c);
        } else {
            struct ddi_copy *c = (struct ddi_copy *)iob;
            if (!in(c->sx, c->sy, c->w, c->h) || !in(c->dx, c->dy, c->w, c->h))
                return;
            if (!room())
                vms_blit(&k, c->sx, c->sy, c->dx, c->dy, c->w, c->h);
        }
        if (ready) {
            vms_kick(&k);
            pend = 1;
        }
        q->status = !ready || (!nowait && idle()) ? DRV_ERR_IO : DRV_OK;
        return;
    }
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc, i, mm;
    unsigned long v, ph;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    g_loc = loc = pci_find(0x15AD, 0x0405, 0);
    if (loc == 0xFFFF) {
        dputs("  VMSVGA.SYS: keine Grafikkarte von VMware gefunden\n");
        return;
    }
    rev = (unsigned)pci_rd(loc, 0x08) & 0xFF;
    v = pci_rd(loc, 0x10);
    ph = pci_rd(loc, 0x18);
    if (!(v & 1) || !(v & 0xFFFC) || (ph & 1) || !(ph & ~0xFUL)) {
        dputs("  VMSVGA.SYS: Register nicht erreichbar (BAR)\n");
        return;
    }
    k.io = (unsigned)v & 0xFFFC;
    ph &= ~0xFUL;
    v = pci_rd(loc, 0x04);
    if ((v & 3) != 3)                   /* Ports und Speicher an          */
        pci_wr(loc, 0x04, (unsigned)v | 3, 2);
    if (!vms_id(&k)) {
        dputs("  VMSVGA.SYS: Karte antwortet nicht\n");
        return;
    }
    mm = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), VMS_RING, (unsigned)ph);
    if (!mm) {
        dputs("  VMSVGA.SYS: kein Platz zum Einblenden\n");
        return;
    }
    k.f = MK_FP(mm, 0);
    p = scat(scat(line, "  "), dname);
    p = scat(p, " (PCI ");
    p = hex(p, loc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (loc >> 3) & 31, 2);
    p = scat(p, "), Faehigkeiten ");
    p = hex(p, k.caps, 8);
    scat(p, "h\n");
    dputs(line);
    devhlp(DH_GFXREG, 0, 1, 0);         /* DRV_GFX bei jedem Wechsel      */
    v = vms_rd(&k, VMS_MAX_WIDTH);
    maxw = v > 1920 ? 1920 : (unsigned)v;
    v = vms_rd(&k, VMS_MAX_HEIGHT);
    maxh = v > 1200 ? 1200 : (unsigned)v;
    for (i = 0; i < NFIX; i++)
        if (xmt[i].width > maxw || xmt[i].height > maxh)
            xmt[i].bpp = 0;             /* Platz bleibt leer              */
    devhlp(DH_GFXMODE, 0, (unsigned)xmt, NXMT);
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
    case DRV_SUSPEND:
        if (pend)
            idle();
    case DRV_RESUME:
        r->status = DRV_OK;
        break;
    case DRV_GFX:                       /* Sitzungswechsel (Kernel)       */
        front = 0;
        if (!r->unit) {                 /* Bild geht weg: das BIOS stellt */
            leave();                    /* gleich etwas anderes ein       */
        } else {
            mw = (unsigned)r->blocks[0];
            mh = (unsigned)(r->blocks[0] >> 16);
            mp = (unsigned)r->blocks[1];
            mb = (unsigned)(r->blocks[1] >> 16);
            if (r->count == owner && ready && mw == sw && mh == sh && mp == sp && mb == sb) {
                front = 1;
                if (enter())
                    cur_show();
            } else {
                leave();
                if (((unsigned)r->lba & 0x3FF0) == GFX_XMODE)
                    enter();            /* eigene Aufloesung              */
            }
        }
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:
        leave();
        if (polls)
            devhlp(DH_POLL, 0, 0, 0);
        polls = 0;
        devhlp(DH_GFXREG, 0, 0, 0);
        ready = 0;
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
