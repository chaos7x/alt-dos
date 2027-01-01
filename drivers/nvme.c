/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * NVME.SYS - Platten am NVMe-Controller (PCI-Klasse 01/08/02: SSDs am
 * PCI-Express-Bus, VMware, QEMU) - AT-DOS 6.10
 *
 * CONFIG.SYS:  BASEDEV=NVME.SYS [/NOIRQ]
 *
 * Kern: chip/nvme.h, gemeinsam mit der 7.x. Hier: bis zu vier Controller
 * suchen, warten, Frist, Neustart, Interrupt. Jeder Namensraum mit Sektoren
 * zu 512 Byte ist eine Einheit; je Controller eine Sperrgruppe, zwei
 * Controller arbeiten also gleichzeitig. Kommt der Interrupt nicht an (die
 * Karte meldet sich lieber per MSI-X), geht es im Abfragebetrieb weiter.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#define SE_NOBUSY
#include "scsierr.h"
#define HW_ITEXT
#include "chip/nvme.h"

#define NVN     4                       /* Controller                     */
#define EV(h)   (0x10 + (h)->no)
#define BLOCKS  16                      /* Bloecke je Auftrag, vor 6.10   */

static struct ctl {
    struct nv c;
    struct nv_req q;
    unsigned ploc, irq;
    unsigned char no;
    unsigned char on;                   /* Interrupt belegt und brauchbar */
    unsigned char dead;                 /* antwortet nicht mehr           */
    unsigned char wc;                   /* hat einen Schreib-Cache        */
    unsigned char lost;                 /* so oft kam kein Interrupt      */
} ctl[NVN];
static unsigned nctl;

static struct ctl *uc[DRV_MAXUNITS];
static unsigned long uns[DRV_MAXUNITS]; /* Namensraum                     */
static unsigned char uro[DRV_MAXUNITS]; /* schreibgeschuetzt              */
static unsigned nunits;
static unsigned big = DRV_BIGCNT;       /* Hoechstzahl je Auftrag         */
static char line[128];

static void nv_isr(unsigned n)
{
    unsigned i;
    for (i = 0; i < nctl; i++)          /* mehrere an einer Leitung       */
        if (ctl[i].on && ctl[i].irq == n && nv_irq(&ctl[i].c)) {
            ctl[i].lost = 0;
            proc_run(EV(&ctl[i]));
        }
}

static void busmaster(unsigned loc, unsigned on)    /* INTx erlaubt       */
{
    unsigned v = (unsigned)pci_rd(loc, 0x04) & ~0x0400U;
    pci_wr(loc, 0x04, on ? v | 0x0006 : v & ~0x0004U, 2);
}

/* wartet auf fn(c) hoechstens ms, 1 = Frist um */
static int until(struct ctl *h, uint8_t (*fn)(struct nv *), unsigned long ms)
{
    if (h->c.pause) {
        delay(h->c.pause / 10);
        h->c.pause = 0;
    }
    for (; !fn(&h->c); ms -= 10) {
        if (ms < 10)
            return 1;
        delay(1);
    }
    return 0;
}

/* Bereitmachen, auch nach einem Auftrag ohne Antwort: 0 = ok. Sonst wird
   sie vom Speicher getrennt, damit sie nicht spaeter noch hineinschreibt */
static int up(struct ctl *h)
{
    unsigned long left;
    int k;
    busmaster(h->ploc, 1);
    nv_start(&h->c);
    /* bis dreimal die Frist: anlaufen, anhalten, anlaufen */
    for (left = h->c.to + h->c.to + h->c.to; ; left -= 10) {
        cli();
        nv_irq(&h->c);
        sti();
        k = nv_step(&h->c);
        if (k || left < 10)
            break;
        delay(h->c.pause ? h->c.pause / 10 : 1);
        h->c.pause = 0;
    }
    h->dead = k != 1;
    if (h->dead)
        busmaster(h->ploc, 0);
    return h->dead;
}

/* Auftrag h->q ausfuehren: rc, 0xFF = keine Antwort */
static unsigned run(struct ctl *h, unsigned tmo)
{
    unsigned t0, late = 0;

    if (h->dead && up(h))
        return 0xFF;
    cli();
    nv_go(&h->c, &h->q);
    sti();
    t0 = ticks();
    for (;;) {
        cli();
        if (nv_irq(&h->c) && late && h->on && ++h->lost == 3) {
            h->on = 0;                  /* fertig, aber keiner sagt es    */
            nv_int(&h->c, 0);
            dputs("NVME.SYS: Interrupt kommt nicht an, weiter im Abfragebetrieb\n");
        }
        if (nv_done(&h->c, &h->q))
            break;
        if ((unsigned)(ticks() - t0) > tmo || nv_dead(&h->c)) {
            sti();
            dputs("NVME.SYS: Controller antwortet nicht, wird neu gestartet\n");
            if (up(h))
                dputs("NVME.SYS: Controller abgemeldet\n");
            return 0xFF;
        }
        if (h->on)
            late = proc_block(EV(h), 2);    /* kehrt mit STI zurueck      */
        else
            sti();
    }
    sti();
    return h->q.rc;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* Auskunft (4 KB) nach h->c.mem + NV_INFO, 0 = ok. Nicht in den Puffer der
   Anforderung: der hat beim INIT nur 2 KB */
static unsigned ident(struct ctl *h, unsigned what, unsigned long ns)
{
    unsigned char __far *b = h->c.mem + NV_INFO;
    unsigned i;
    for (i = 0; i < 4096; i++)
        b[i] = 0;
    h->q.op = NV_IDENT;
    h->q.nsid = ns;
    h->q.lba = what;
    h->q.lbahi = 0;
    h->q.ns = 1;
    h->q.seg[0].phys = h->c.phys + NV_INFO;
    h->q.seg[0].len = 4096;
    return run(h, 1000);
}

static int pin_ok(struct ctl *h)        /* hat sie eine Leitung?          */
{
    return h->irq && h->irq < 16 && ((unsigned)pci_rd(h->ploc, 0x3C) >> 8);
}

/* Namensraum id als Einheit melden, wenn er belegt und brauchbar ist */
static void add(struct drv_req __far *r, struct ctl *h, unsigned long id, char *model)
{
    unsigned char __far *b = h->c.mem + NV_INFO;
    unsigned long __far *l = (unsigned long __far *)b;
    unsigned long cap, f;
    unsigned n = nunits;
    char *p;

    if (ident(h, NVI_NS, id) || !(l[0] | l[1]))
        return;
    f = l[32 + (b[26] & 15)];           /* Format: Extras, Zweierpotenz   */
    p = scat(line, "  Festplatte ");
    p = scat(p, model);
    if ((f & 0xFFFF) || ((unsigned)(f >> 16) & 0xFF) != 9) {
        scat(p, ": Sektoren nicht 512 Byte gro\xE1, geht nicht\n");
        dputs(line);
        return;
    }
    if (n >= DRV_MAXUNITS)
        return;
    cap = l[1] || l[0] > 0xFFFFFFFEUL ? 0xFFFFFFFEUL : l[0];    /* bis 2 TB */
    uc[n] = h;
    uns[n] = id;
    uro[n] = b[99] & 1;                 /* seit 1.4                       */
    r->blocks[n] = cap;
    r->bsize[n] = DRV_BS_GROUP(h->no);
    nunits++;
    p = scat(p, ", ");
    if (cap >> 27) {                    /* ab 64 GB                       */
        p = udec(p, (unsigned)(cap >> 21));
        p = scat(p, " GB");
    } else {
        p = udec(p, (unsigned)(cap >> 11));
        p = scat(p, " MB");
    }
    scat(p, uro[n] ? " (schreibgesch\x81tzt)\n" : "\n");
    dputs(line);
}

/* Register und Puffer, danach steht sie bereit: 0 = ok */
static int card(struct ctl *h)
{
    unsigned long v = pci_rd(h->ploc, 0x10);
    unsigned s;
    if ((v & 1) || !(v & ~0xFUL) || ((v & 6) == 4 && pci_rd(h->ploc, 0x14))) {
        dputs("  NVME.SYS: Register nicht erreichbar\n");
        return 1;                       /* keine oder ueber 4 GB          */
    }
    v &= ~0xFUL;
    busmaster(h->ploc, 1);
    s = devhlp(DH_PHYSMAP, (unsigned)(v >> 16), NV_REGS, (unsigned)v);
    if (!s) {
        dputs("  NVME.SYS: Register nicht erreichbar\n");
        return 1;
    }
    h->c.reg = MK_FP(s, 0);
    if (nv_init(&h->c)) {
        dputs("  NVME.SYS: Controller nicht nutzbar\n");
        return 1;
    }
    v = pci_rd(h->ploc, 0x00);
    h->c.slow = nv_quirk((unsigned)v, (unsigned)(v >> 16));
    s = devhlp(DH_DMABUF, 0, NV_BYTES, (unsigned)&h->c.phys);
    if (!s) {
        dputs("  NVME.SYS: kein Speicher f\x81r den Controller\n");
        return 1;
    }
    h->c.mem = MK_FP(s, 0);
    if (up(h)) {
        dputs("  NVME.SYS: Controller antwortet nicht\n");
        return 1;
    }
    return 0;
}

static void init(struct drv_req __far *r)
{
    unsigned char __far *b;
    unsigned long __far *l;
    static unsigned long id[DRV_MAXUNITS];
    static char model[41];
    unsigned long vs;
    unsigned n, i, k, loc, busy = 0;
    struct ctl *h;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    nunits = nctl = 0;
    for (n = 0; nctl < NVN && (loc = devhlp(DH_PCICLASS, n, 0x0108, 0)) != 0xFFFF; n++) {
        if (((unsigned)(pci_rd(loc, 0x08) >> 8) & 0xFF) != 0x02)
            continue;
        if (claim(RES_PCI, loc, 1) == 1) {
            busy = 1;
            continue;
        }
        h = &ctl[nctl];
        h->ploc = loc;
        h->no = (unsigned char)nctl;
        h->irq = (unsigned)pci_rd(loc, 0x3C) & 0xFF;
        if (card(h))
            continue;
        if (ident(h, NVI_CTRL, 0)) {
            dputs("  NVME.SYS: Controller antwortet nicht\n");
            busmaster(loc, 0);
            continue;
        }
        b = h->c.mem + NV_INFO;
        l = (unsigned long __far *)b;
        nctl++;                         /* ab jetzt sieht ihn nv_isr      */
        h->wc = b[525] & 1;
        if (b[77] && b[77] < 3)         /* MDTS: 2^n Seiten, 0 = egal     */
            big = BLOCKS;
        for (i = 0; i < 40; i++)
            model[i] = b[24 + i] >= 32 && b[24 + i] < 127 ? (char)b[24 + i] : ' ';
        while (i && model[i - 1] == ' ')
            i--;
        model[i] = 0;
        k = (unsigned)l[129];           /* so viele Nummern gibt es       */
        if (l[129] > DRV_MAXUNITS)
            k = DRV_MAXUNITS;
        for (i = 0; i < DRV_MAXUNITS; i++)
            id[i] = i < k ? i + 1 : 0;
        vs = hm_rd32(h->c.reg, NV_VS);
        /* welche es gibt, sagt ab 1.1 eine Liste */
        if (vs >= 0x10100UL && !ident(h, NVI_LIST, 0))
            for (i = 0; i < DRV_MAXUNITS; i++)
                id[i] = l[i];
        for (k = 0; k < nctl - 1 && !(ctl[k].on && ctl[k].irq == h->irq); k++)
            ;
        if (has_opt(r->args, "/NOIRQ"))
            k = 2;
        else if (!pin_ok(h))
            k = 3;
        else if (k < nctl - 1)
            k = 0;                      /* Leitung haben wir schon        */
        else
            k = set_irq(h->irq | IRQ_SHARE, nv_isr) ? 1 : 0;
        p = scat(line, "  NVMe ");
        p = udec(p, (unsigned)(vs >> 16));
        p = scat(p, ".");
        p = udec(p, (unsigned)vs >> 8);
        p = scat(p, " (PCI ");
        p = hex(p, loc >> 8, 2);
        p = scat(p, ":");
        p = hex(p, (loc >> 3) & 31, 2);
        p = scat(p, "), IRQ ");
        p = udec(p, h->irq);
        p = scat(p, k == 1 ? " belegt, Abfragebetrieb" : k == 2 ? " nicht benutzt (/NOIRQ)" :
                    k == 3 ? " ung\x81ltig, Abfragebetrieb" : "");
        scat(p, "\n");
        dputs(line);
        if (!k) {
            h->on = 1;
            nv_int(&h->c, 1);
        }
        for (i = 0; i < DRV_MAXUNITS && id[i]; i++)
            add(r, h, id[i], model);
    }
    if (!n || (!nctl && busy))
        dputs(busy ? "  NVME.SYS: Controller geh\x94rt schon einem anderen Treiber\n"
                   : "  NVME.SYS: kein passender Controller gefunden\n");
    if (nctl && !nunits)
        dputs("  NVME.SYS: keine Platte am Controller\n");
    r->units = (unsigned char)nunits;
    r->count = BLOCKS | DRV_CNT_WMULTI;
    r->lba = big;
    r->status = nunits ? DRV_OK : DRV_ERR_NODEV;
}
#pragma code_seg("_TEXT", "CODE")

static void xfer(struct drv_req __far *r, unsigned char op)
{
    unsigned u = r->unit, n = r->count ? r->count : 1, tries, busy = 0, rc = 0;
    unsigned long lba = r->lba, buf = r->buf_phys;
    struct ctl *h;

    r->status = DRV_ERR_IO;
    if (u >= nunits || n > DRV_BIGCNT)
        return;
    h = uc[u];
    for (tries = 0; tries < 3; tries++) {
        h->q.op = op;
        h->q.nsid = uns[u];
        h->q.lba = lba;
        h->q.lbahi = 0;
        h->q.cnt = n;
        h->q.ns = 1;
        h->q.seg[0].phys = buf;
        h->q.seg[0].len = (unsigned long)n << 9;
        rc = run(h, SE_TMO(u));
        if (rc == NV_OK) {
            se_slow[u] = 0;
            r->status = DRV_OK;
            return;
        }
        if (rc == NV_RO) {
            r->status = DRV_ERR_WP;
            return;
        }
        if (rc == NV_BUSY && busy++ < 300) {
            tries--;                    /* bis 30 s, wie se_busy          */
            cli();
            proc_block(0xFFFE, 10);
        }
    }
    if (rc == 0xFF)
        se_slow[u] = 1;
}

static void flush(struct drv_req __far *r)
{
    unsigned u, k, bad = 0;
    struct ctl *h;
    for (u = 0; u < nunits; u++) {
        h = uc[u];
        if (!h->wc)
            continue;                   /* nichts zu leeren               */
        for (k = 0; k < 3; k++) {
            h->q.op = NV_FLUSH;
            h->q.nsid = uns[u];
            h->q.lba = 0;
            h->q.ns = 0;
            if (k)
                delay(20);
            switch (run(h, SE_FLUSH)) {
            case NV_OK:
            case NV_NOCMD:
                goto gut;
            case 0xFF:                  /* neu gestartet: offen, was sie
                                           noch im Cache hatte            */
                k = 3;
            }
        }
        bad |= 1U << u;
    gut:;
    }
    r->lba = bad;                       /* welche Einheiten (drv.h)       */
    r->status = bad ? DRV_ERR_IO : DRV_OK;
}

/* Schlafen, Entladen: Cache leeren lassen, dann anhalten. Danach fasst sie
   den Speicher nicht mehr an */
static void off(struct ctl *h)
{
    if (h->dead)
        return;
    nv_int(&h->c, 0);
    nv_bye(&h->c);
    until(h, nv_gone, 5000);
    nv_stop(&h->c);
    until(h, nv_stopped, h->c.to);
    busmaster(h->ploc, 0);
}

void strategy(void)
{
    struct drv_req __far *r = REQ;      /* REQ gilt nur bis zum Schlafen  */
    unsigned i;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISK, DRVB_PCI, (ctl[0].on ? DRVF_IRQ : 0) | DRVF_DMA |
                     DRVF_FLUSH | DRVF_SUSPEND | DRVF_DEINIT, "NVMe-Controller", 0,
                     ctl[0].on ? ctl[0].irq : 0, 0xFF, nctl ? ctl[0].ploc : 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init(r);
        break;
    case DRV_READ:
        xfer(r, NV_READ);
        break;
    case DRV_WRITE:
        if (r->unit < nunits && uro[r->unit])
            r->status = DRV_ERR_WP;
        else
            xfer(r, NV_WRITE);
        break;
    case DRV_FLUSH:
        flush(r);
        break;
    case DRV_SUSPEND:
    case DRV_DEINIT:
        for (i = 0; i < nctl; i++)
            off(&ctl[i]);
        r->status = DRV_OK;
        break;
    case DRV_RESUME:
        r->status = DRV_OK;
        for (i = 0; i < nctl; i++) {
            ctl[i].c.on = ctl[i].on;
            if (up(&ctl[i]))
                r->status = DRV_ERR_IO;
        }
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
