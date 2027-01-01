/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.10 - gemeinsame Huelle fuer SCSI-Controller virtueller Maschinen
 * (PVSCSI.SYS, MPTSCSI.SYS, MEGASAS.SYS): Suche, Puffer, Interrupt, Warten,
 * Neustart. Darueber liegt scsilib.h, darunter ein Kern aus chip/.
 *
 * Ein Treiber bedient bis zu vier Controller seiner Art, mit bis zu 64
 * Zielen und LUN 0-63. run() bekommt sie als Karte << 14 | Ziel << 6 | LUN.
 * Alle Einheiten liegen in einer Sperrgruppe: ein Auftrag zur Zeit.
 *
 * Der Treiber legt fest: HBA (Name, auch der Datei), HBA_NAME (Klartext),
 * HB_CARD (Struktur des Kerns), X(f) (Name der Funktion im Kern), HB_BYTES
 * (DMA-Puffer), HB_START (Frist zum Bereitmachen, 1/100 s), hb_ids[] mit
 * HB_VENDOR und hb_card() (Register finden, belegen). Vom Kern braucht es
 *   start, step (0 laeuft, 1 bereit, 2 Fehler), stop, int(an), irq,
 *   go, done und target(n) = Ziel Nummer n oder HB_SKIP; HB_IDS(c) = Zahl
 */
#ifndef SCSIHULL_H
#define SCSIHULL_H

#define HB_MAX  4
#define HB_SKIP 0xFFFF
#define EV_HBA  1

static struct hb {
    HB_CARD c;
    unsigned irq, ploc, io;
    unsigned char on;                   /* Interrupt belegt               */
    unsigned char dead;                 /* antwortet nicht mehr           */
} hb[HB_MAX];
static unsigned nhb;
static struct scsi_req req;

static void hb_irq(unsigned n)
{
    unsigned i;
    unsigned char k = 0;
    for (i = 0; i < nhb; i++)           /* mehrere an einer Leitung       */
        if (hb[i].on && hb[i].irq == n)
            k |= X(irq)(&hb[i].c);
    if (k)
        proc_run(EV_HBA);
}

static int hb_up(struct hb *h)          /* bereitmachen: 0 = ok           */
{
    unsigned t = ticks(), k;
    X(start)(&h->c);
    while ((k = X(step)(&h->c)) == 0) {
        if ((unsigned)(ticks() - t) > HB_START)
            break;
        if ((unsigned)(ticks() - t) > 2)
            delay(1);
    }
    h->dead = k != 1;
    if (h->on && k == 1)
        X(int)(&h->c, 1);
    return h->dead;
}

static int run(unsigned id, unsigned cdblen, unsigned len, unsigned tmo)
{
    struct hb *h = &hb[id >> 14];
    unsigned i, t;

    if (h->dead && hb_up(h))
        return SCSI_FAIL;
    req.id = (unsigned char)(id >> 6);
    req.lun = (unsigned char)(id & 63);
    req.cdblen = (unsigned char)cdblen;
    req.dir = !len ? SCSI_NONE : cdb_out() ? SCSI_OUT : SCSI_IN;
    req.ns = len ? 1 : 0;
    req.seg[0].phys = b_phys;
    req.seg[0].len = len;
    for (i = 0; i < 12; i++)
        req.cdb[i] = cdb[i];
    t = ticks();
    X(go)(&h->c, &req);
#if HB_SPIN
    for (i = 0; i < HB_SPIN; i++)       /* oft sofort fertig              */
        if (X(done)(&h->c, &req))
            return req.rc;
#endif
    for (;;) {
        cli();
        X(irq)(&h->c);                  /* auch wenn einer verloren ging  */
        if (X(done)(&h->c, &req))
            break;
        if ((unsigned)(ticks() - t) > tmo) {
            sti();
            hb_up(h);                   /* bricht den Auftrag ab          */
            return SCSI_FAIL;
        }
        if (h->on)
            proc_block(EV_HBA, 2);      /* kehrt mit STI zurueck          */
        else
            sti();
    }
    sti();
    return req.rc;
}

static unsigned sl_sense(void)
{
    return req.sensed ? (unsigned)req.key << 8 | req.asc : 0;
}

/* Speicher, Ports, Busmaster an; INTx erlaubt (Bit 10 sperrt ihn) */
static void hb_pci(unsigned loc)
{
    pci_wr(loc, 0x04, ((unsigned)pci_rd(loc, 0x04) & ~0x0400U) | 0x0007, 2);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static char *sl_where(char *p, unsigned id)
{
    p = udec(p, id >> 6 & 0xFF);
    if (id & 63)
        p = udec(scat(p, ", LUN "), id & 63);
    return p;
}

static int hb_card(struct hb *h, unsigned dev);

/* Ziel fragen: REPORT LUNS nennt, was es dort gibt; kennt das Geraet den
   Befehl nicht, bleibt es bei LUN 0 */
static void hb_target(struct drv_req __far *r, unsigned id)
{
    unsigned char __far *b = MK_FP(r->buf_sel, r->buf_off);
    static unsigned char seen[8];       /* der Puffer wird wieder benutzt */
    unsigned i, n;

    if (!sl_probe(r, id))
        return;
    cdb_op(0xA0);
    cdb[8] = 2;                         /* 512 Byte: 63 LUNs              */
    for (i = 0; i < 512; i++)
        b[i] = 0;
    if (run(id, 12, 512, 300) != SCSI_OK || b[0] || b[1])
        return;
    n = ((unsigned)b[2] << 8 | b[3]) >> 3;
    if (n > 63)
        n = 63;
    for (i = 0; i < 8; i++)
        seen[i] = 0;
    for (i = 1; i <= n; i++)
        if (!b[i * 8] && b[i * 8 + 1] < 64)
            seen[b[i * 8 + 1] >> 3] |= 1 << (b[i * 8 + 1] & 7);
    for (i = 1; i < 64; i++)
        if (seen[i >> 3] & 1 << (i & 7))
            sl_probe(r, id | i);
}

static void init(struct drv_req __far *r)
{
    unsigned i, k, n, loc, sel, noirq = has_opt(r->args, "/NOIRQ");
    unsigned busy = 0;
    struct hb *h;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    lin = r->base;
    sl_buf(r);
    nunits = nhb = 0;
    for (i = 0; hb_ids[i] && nhb < HB_MAX; i++)
        for (n = 0; nhb < HB_MAX && (loc = pci_find(HB_VENDOR, hb_ids[i], n)) != 0xFFFF; n++) {
            h = &hb[nhb];
            h->ploc = loc;
            if (claim(RES_PCI, loc, 1) == 1) {
                busy = 1;
                continue;
            }
            hb_pci(loc);
            h->irq = (unsigned)pci_rd(loc, 0x3C) & 0xFF;
            if (hb_card(h, hb_ids[i])) {
                dputs("  " HBA ".SYS: Register nicht erreichbar\n");
                continue;
            }
            sel = devhlp(DH_DMABUF, 0, HB_BYTES, (unsigned)&h->c.phys);
            if (!sel) {
                dputs("  " HBA ".SYS: kein Speicher f\x81r den Controller\n");
                break;
            }
            h->c.mem = MK_FP(sel, 0);
            if (hb_up(h)) {
                dputs("  " HBA ".SYS: Controller antwortet nicht\n");
                continue;
            }
            for (k = 0; k < nhb && !(hb[k].on && hb[k].irq == h->irq); k++)
                ;
            nhb++;                      /* ab jetzt sieht ihn hb_irq      */
            if (k < nhb - 1)
                k = 0;                  /* Leitung haben wir schon        */
            else
                k = !h->irq || h->irq > 15 ? 3 : noirq ? 2 :
                    set_irq(h->irq | IRQ_SHARE, hb_irq) ? 1 : 0;
            p = scat(line, "  " HBA_NAME ", IRQ ");
            p = udec(p, h->irq);
            p = scat(p, k == 1 ? " belegt, Abfragebetrieb" : k == 2 ? " nicht benutzt (/NOIRQ)" :
                        k == 3 ? " ung\x81ltig, Abfragebetrieb" : "");
            scat(p, "\n");
            dputs(line);
            if (!k) {
                h->on = 1;
                X(int)(&h->c, 1);
            }
            sel = (nhb - 1) << 14;
            for (k = 0; k < HB_IDS(&h->c); k++) {
                loc = X(target)(&h->c, k);
                if (loc != HB_SKIP)
                    hb_target(r, sel | loc << 6);
            }
        }
    if (!nhb) {
        dputs(busy ? "  " HBA ".SYS: Controller geh\x94rt schon einem anderen Treiber\n"
                   : "  " HBA ".SYS: kein passender Controller gefunden\n");
        return;
    }
    sl_found(r);
    r->lba = DRV_BIGCNT;                /* 32 KB je Auftrag (6.10)        */
    if (!nunits)
        dputs("  " HBA ".SYS: keine Platte und kein CD-ROM am Controller\n");
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;
    unsigned i;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISK, DRVB_PCI, (hb[0].on ? DRVF_IRQ : 0) | DRVF_DMA | SL_CAPS,
                     HBA_NAME, hb[0].io, hb[0].on ? hb[0].irq : 0, 0xFF,
                     nhb ? hb[0].ploc : 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init(r);
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Puffer vergessen   */
    case DRV_SUSPEND:
        for (i = 0; i < nhb; i++) {
            X(int)(&hb[i].c, 0);
            X(stop)(&hb[i].c);
        }
        r->status = DRV_OK;
        break;
    case DRV_RESUME:
        r->status = DRV_OK;
        for (i = 0; i < nhb; i++) {
            hb_pci(hb[i].ploc);
            if (hb_up(&hb[i]))
                r->status = DRV_ERR_IO;
        }
        break;
    default:
        sl_strategy(r);
    }
}
#endif
