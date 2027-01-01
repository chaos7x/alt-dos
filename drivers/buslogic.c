/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * BUSLOGIC.SYS - BusLogic MultiMaster im 32-Bit-Betrieb: BT-948, BT-958,
 * BT-958D, BT-946C, BT-956C (PCI), mit /P: auch BT-445 (VLB) und BT-74x
 * (EISA) - AT-DOS 6.8
 *
 * CONFIG.SYS:  DEVICE=BUSLOGIC.SYS [/P:330] [/NOIRQ]
 *
 * Die Karten koennen beides: die Schnittstelle des AHA-1542 mit 24-Bit-
 * Adressen (dafuer reicht AHA154X.SYS, ISA-Karten BT-54x bleiben dort) und
 * eine eigene mit 32-Bit-Adressen, Wide und 16 IDs - die nimmt dieser
 * Treiber. Die Karte selbst kennt chip/buslogic.h (docs/TREIBERKERN.md),
 * hier stehen Suche, Warten und Meldungen. Ein Auftrag zur Zeit, bis er
 * fertig ist, schlaeft der Task.
 *
 * PCI-Karten zeigen sich je nach Einstellung zusaetzlich an einem
 * ISA-Port (330h ...); der wird abgeschaltet, sonst nimmt AHA154X.SYS die
 * Karte ein zweites Mal. BUSLOGIC.SYS steht deshalb davor.
 */
#define SL_CDBOUT
#define SL_CARDID
#include "scsilib.h"
#define HW_ITEXT                        /* Auskunft nur beim Start       */
#include "chip/buslogic.h"

static struct bl card;
static struct bl_mem mem;               /* CCB und Mailboxen, im DS       */
static struct scsi_req req;
static unsigned irq, ploc = 0xFFFF;
static volatile unsigned char irq_on;
#define EV_MBOX 1

static void card_irq(unsigned n)
{
    (void)n;
    if (x5_irq(&card.p))
        proc_run(EV_MBOX);
}

static int card_reset(void)             /* 0 = ok                         */
{
    unsigned t = ticks(), k;
    x5_reset(&card.p);
    while ((k = x5_ready(&card.p)) == 0)
        if ((unsigned)(ticks() - t) > 500)
            return -1;
    return k == 1 ? 0 : -1;
}

static int run(unsigned id, unsigned cdblen, unsigned len, unsigned tmo)
{
    unsigned i, t = ticks();

    req.id = (unsigned char)id;
    req.cdblen = (unsigned char)cdblen;
    req.dir = !len ? SCSI_NONE : cdb_out() ? SCSI_OUT : SCSI_IN;
    req.ns = len ? 1 : 0;
    req.seg[0].phys = b_phys;
    req.seg[0].len = len;
    for (i = 0; i < 12; i++)
        req.cdb[i] = cdb[i];
    bl_go(&card, &req);
    for (i = 0; i < 200; i++)           /* CD-Audio, Sense: Mikrosekunden */
        if (bl_done(&card, &req))
            goto out;
    while (!bl_done(&card, &req)) {
        cli();
        if (irq_on && !mem.in.code)
            proc_block(EV_MBOX, 2);     /* kehrt mit STI zurueck          */
        else
            sti();
        if ((unsigned)(ticks() - t) > tmo && !mem.in.code) {
            card_reset();               /* setzt auch den Bus zurueck     */
            bl_setup(&card);
            delay(50);
            return SCSI_FAIL;
        }
    }
out:
    if (!irq_on)
        x5_irq(&card.p);
    return req.rc;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const unsigned ids[] = { 0x1040, 0x0140 };

/* erste PCI-Karte, deren Ports noch frei sind: 0 = ok, 1 keine, 2 belegt */
static int find_pci(void)
{
    unsigned k, i, rc = 1;
    unsigned long v;
    for (k = 0; k < 2; k++)
        for (i = 0; i < 4; i++) {
            if ((ploc = pci_find(0x104B, ids[k], i)) == 0xFFFF)
                break;
            v = pci_rd(ploc, 0x10);     /* BAR 0: I/O                     */
            if (!(v & 1) || !(v & 0xFFFC))
                continue;
            card.p.io = (unsigned)v & 0xFFFC;
            if (claim(RES_IO, card.p.io, 4)) {
                rc = 2;
                continue;
            }
            pci_wr(ploc, 0x04, (unsigned)pci_rd(ploc, 0x04) | 0x0005, 2);
            irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
            return 0;
        }
    ploc = 0xFFFF;
    return rc;
}

/* /P:330 -> Port, 0 = nicht angegeben */
static unsigned arg_port(const char __far *a)
{
    unsigned v = 0, c;
    if (!has_opt(a, "/P:"))
        return 0;
    for (; *a && !(*a == ':' && (a[-1] & 0xDF) == 'P'); a++)
        ;
    for (a++; (c = *a) != 0; a++) {
        if (c >= '0' && c <= '9')
            c -= '0';
        else if ((c & 0xDF) >= 'A' && (c & 0xDF) <= 'F')
            c = (c & 0xDF) - 'A' + 10;
        else
            break;
        v = (v << 4) | c;
    }
    return v;
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned k;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    lin = r->base;
    card.mem = &mem;
    card.phys = lin + (unsigned)&mem;
    if ((card.p.io = arg_port(r->args)) != 0) {
        if (!x5_look(&card.p)) {          /* erst nur lesen (AHA154X.SYS)   */
            dputs("  BUSLOGIC.SYS: an diesem Port antwortet keine Karte\n");
            return;
        }
        k = claim(RES_IO, card.p.io, 4) ? 2 : 0;
    } else
        k = find_pci();
    if (k) {
        dputs(k == 1 ? "  BUSLOGIC.SYS: kein BusLogic MultiMaster gefunden\n"
                     : "  BUSLOGIC.SYS: Ports geh\x94ren schon einem anderen Treiber\n");
        return;
    }
    if (card_reset()) {
        dputs("  BUSLOGIC.SYS: Karte antwortet nicht auf den Reset\n");
        return;
    }
    if (!bl_info(&card)) {
        dputs("  BUSLOGIC.SYS: keine BusLogic-Karte\n");
        return;
    }
    if (bl_bad445(&card)) {
        dputs("  BUSLOGIC.SYS: BT-445S mit Firmware vor 3.37 verf\x84lscht Daten \x81" "ber 16 MB:\n"
              "  Karten-BIOS abschalten oder AHA154X.SYS nehmen\n");
        return;
    }
    if (card.p.model[0])                  /* sonst Modell im NVRAM leer     */
        p = scat(scat(line, "  BusLogic BT-"), card.p.model);
    else
        p = scat(line, "  BusLogic MultiMaster");
    p = scat(p, ", Firmware ");
    *p++ = card.p.fw[0];
    *p++ = '.';
    p = scat(p, card.p.fw + 1);
    host = card.p.host;
    card.pci = ploc != 0xFFFF;
    if (!card.pci)
        irq = card.p.irq;
    if (card.wide)
        sl_ids = 16;
    if (!bl_setup(&card)) {
        dputs("  BUSLOGIC.SYS: Karte kennt keine 32-Bit-Mailboxen (AHA154X.SYS nehmen)\n");
        return;
    }
    p = scat(p, " an ");
    p = hex(p, card.p.io, ploc == 0xFFFF ? 3 : 4);
    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 :
                           set_irq(ploc == 0xFFFF ? irq : irq | IRQ_SHARE, card_irq) ? 1 : 0) : 3;
    irq_on = k == 0;
    sl_banner(p, irq, k);
    sl_scan(r);
    r->lba = DRV_BIGCNT;                  /* 32 KB je Auftrag (6.10)        */
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISK, ploc == 0xFFFF ? DRVB_ISA : DRVB_PCI,
                     (irq_on ? DRVF_IRQ : 0) | DRVF_DMA | SL_CAPS,
                     "BusLogic MultiMaster (SCSI)", card.p.io, irq_on ? irq : 0, 0xFF, ploc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: vergisst Mailboxen */
    case DRV_SUSPEND:
        card_reset();
        r->status = DRV_OK;
        break;
    case DRV_RESUME:
        if (ploc != 0xFFFF)
            pci_wr(ploc, 0x04, (unsigned)pci_rd(ploc, 0x04) | 0x0005, 2);
        r->status = card_reset() || !bl_setup(&card) ? DRV_ERR_IO : DRV_OK;
        break;
    default:
        sl_strategy(r);
    }
}
