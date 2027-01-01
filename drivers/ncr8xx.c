/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * NCR8XX.SYS - PCI-SCSI mit NCR/Symbios 53C8xx (810, 815, 820, 825, 860,
 * 875, 895; in QEMU der LSI 53C895A) - AT-DOS 6.0, braucht einen 386
 *
 * CONFIG.SYS:  DEVICE=NCR8XX.SYS [/ID:7] [/NOIRQ] [/NOPAR]
 *
 * Die Karte findet der PCI-Dienst des Kernels (DevHlp DH_PCIFIND),
 * I/O-Basis aus BAR 0, I/O und Busmaster werden eingeschaltet. Den Chip
 * selbst kennt chip/ncr8xx.h (docs/TREIBERKERN.md), hier stehen Suche,
 * Warten, SCSI-Befehle und Meldungen. Die Daten gehen per Busmaster direkt
 * in den Puffer des Kernels (physische Adresse aus der Anforderung -
 * Paging bildet 1:1 ab). Mit dem PCI-Interrupt
 * schlaeft der Task, bis der Chip fertig ist; /NOIRQ oder ein belegter
 * IRQ: Abfragebetrieb (ISTAT).
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "cdaudio.h"
#include "scsierr.h"

#include "chip/ncr8xx.h"

static struct ncr card;
static struct nc_mem mem;               /* Programm, im DS                 */
static struct scsi_req req;
static unsigned irq;
static char line[128];
static unsigned long lin;               /* lineare = physische Basis      */
static const char *chip;
static unsigned char cdb[12];
static volatile unsigned char irq_on;
#define EV_DONE 1

static unsigned long phys(const void *p)
{
    return lin + (unsigned)p;
}

static void ncr_irq(unsigned n)
{
    (void)n;
    if (nc_irq(&card))
        proc_run(EV_DONE);
}

/* nach einem Bus-Reset den Geraeten eine Sekunde lassen */
static void settle(void)
{
    if (!card.brst)
        return;
    card.brst = 0;
    delay(100);
}

/* Befehl ausfuehren: mit IRQ schlafen (je 2 Takte, danach selbst
   nachsehen - ein verlorener oder geteilter Interrupt haelt nichts auf),
   sonst abfragen. Zum Geraet gehen Daten nur bei WRITE(10) */
static int run(unsigned id, unsigned cdblen, unsigned long buf, unsigned long len,
               unsigned tmo)
{
    unsigned t = ticks(), i;

    req.id = (unsigned char)id;
    req.cdblen = (unsigned char)cdblen;
    req.dir = !len ? SCSI_NONE : cdb[0] == 0x2A ? SCSI_OUT : SCSI_IN;
    req.ns = len ? 1 : 0;
    req.seg[0].phys = buf;
    req.seg[0].len = len;
    for (i = 0; i < 12; i++)
        req.cdb[i] = cdb[i];
    nc_go(&card, &req);
    for (;;) {
        cli();
        if (nc_done(&card, &req)) {
            sti();
            settle();
            return req.rc;
        }
        if (irq_on)
            proc_block(EV_DONE, 2);     /* kehrt mit STI zurueck         */
        else
            sti();
        if ((unsigned)(ticks() - t) > tmo) {
            nc_busreset(&card);         /* haengt: Karte und Bus           */
            settle();
            return SCSI_FAIL;
        }
    }
}

static void cdb6(unsigned char o, unsigned char alloc)
{
    unsigned i;
    for (i = 0; i < 12; i++)
        cdb[i] = 0;
    cdb[0] = o;
    cdb[4] = alloc;
}

/* REQUEST SENSE: Sense Key << 8 | ASC, 0 = keine Antwort */
static unsigned char sense[18];

static unsigned req_sense(unsigned id)
{
    cdb6(0x03, sizeof(sense));
    if (run(id, 6, phys(sense), sizeof(sense), 300) != SCSI_OK)
        return 0;
    return ((sense[2] & 0x0F) << 8) | sense[12];
}

/* ---- Geraete ------------------------------------------------------------ */
static unsigned char target[DRV_MAXUNITS];
static unsigned bsz[DRV_MAXUNITS];
static unsigned char rem[DRV_MAXUNITS]; /* Wechselplatte (INQUIRY RMB)     */
static unsigned char chg[DRV_MAXUNITS]; /* Unit Attention gesehen          */
static unsigned nunits;

/* READ CAPACITY -> Sektoren (0 = keine Antwort / nicht 512 Byte) */
static unsigned long capacity(unsigned id, unsigned long phys,
                              unsigned char __far *buf)
{
    unsigned k;
    for (k = 0; k < 12; k++)
        cdb[k] = 0;
    cdb[0] = 0x25;
    if (run(id, 10, phys, 8, 300) != SCSI_OK || buf[6] != 2 || buf[7] != 0)
        return 0;
    return (((unsigned long)buf[0] << 24) | ((unsigned long)buf[1] << 16) |
            ((unsigned)buf[2] << 8) | buf[3]) + 1;
}

static const struct { unsigned id; const char *name; } chips[] = {
    { 0x0001, "53C810" }, { 0x0004, "53C815" }, { 0x0002, "53C820" },
    { 0x0003, "53C825" }, { 0x0006, "53C860" }, { 0x000F, "53C875" },
    { 0x008F, "53C875J" }, { 0x000C, "53C895" }, { 0x0012, "53C895A" },
    { 0x000B, "53C896" }
};

static unsigned ploc;                   /* gefundene Karte (PCI-Ort)       */

/* Karte ueber den PCI-Dienst des Kernels suchen */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int find_card(void)
{
    unsigned k;
    for (k = 0; k < sizeof(chips) / sizeof(chips[0]); k++)
        if ((ploc = pci_find(0x1000, chips[k].id, 0)) != 0xFFFF) {
            chip = chips[k].name;
            return 0;
        }
    return -1;
}
#pragma code_seg("_TEXT", "CODE")

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned char __far *buf = MK_FP(r->buf_sel, r->buf_off);
    const char __far *a;
    unsigned bus, dev, id, k, n = 0;
    unsigned long v;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    lin = r->base;
    card.mem = &mem;
    card.phys = phys(&mem);
    card.host = 7;
    if ((a = has_opt(r->args, "/ID:") ? r->args : 0) != 0) {
        for (; *a && !(a[0] == ':' && a[-1] == 'D'); a++)
            ;
        if (*a == ':' && a[1] >= '0' && a[1] <= '7')
            card.host = a[1] - '0';
    }
    card.nopar = has_opt(r->args, "/NOPAR") ? 1 : 0;
    if (find_card()) {
        dputs("  NCR8XX.SYS: kein NCR 53C8xx gefunden\n");
        return;
    }
    bus = ploc >> 8;
    dev = (ploc >> 3) & 31;
    v = pci_rd(ploc, 0x10);             /* BAR 0: I/O                      */
    if (!(v & 1)) {
        dputs("  NCR8XX.SYS: BAR 0 ist kein I/O-Bereich\n");
        return;
    }
    card.io = (unsigned)v & 0xFFFC;
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    if (claim(RES_IO, card.io, 0x80)) {
        dputs("  NCR8XX.SYS: Ports geh\x94ren schon einem anderen Treiber\n");
        return;
    }
    v = pci_rd(ploc, 0x04);
    pci_wr(ploc, 0x04, (unsigned)v | 0x0005, 2);        /* I/O + Busmaster */
    nc_reset(&card);

    p = scat(line, "  NCR ");
    p = scat(p, chip);
    p = scat(p, " (PCI ");
    p = hex(p, bus, 2);
    p = scat(p, ":");
    p = hex(p, dev, 2);
    p = scat(p, ") an ");
    p = hex(p, card.io, 4);
    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 : set_irq(irq | IRQ_SHARE, ncr_irq) ? 1 : 0) : 3;
    irq_on = k == 0;
    p = scat(p, "h, IRQ ");
    p = udec(p, irq);
    p = scat(p, k == 1 ? " belegt, Abfragebetrieb" : k == 2 ? " nicht benutzt (/NOIRQ)" :
                k == 3 ? " ung\x81ltig, Abfragebetrieb" : "");
    p = scat(p, ", SCSI-ID ");
    p = udec(p, card.host);
    scat(p, "\n");
    dputs(line);

    for (id = 0; id < 8; id++) {
        if (id == card.host)
            continue;
        cdb6(0x12, 36);                 /* INQUIRY                         */
        if (run(id, 6, r->buf_phys, 36, 100) != SCSI_OK)
            continue;
        p = scat(line, "  SCSI-ID ");
        *p++ = (char)('0' + id);
        p = scat(p, (buf[0] & 0x1F) == 0 ? ((buf[1] & 0x80) ? ": Wechselplatte " : ": Festplatte ") :
                    (buf[0] & 0x1F) == 7 ? ": MO-Laufwerk " :
                    (buf[0] & 0x1F) == 5 ? ": CD-ROM " : ": Ger\x84t ");
        for (k = 8; k < 32; k++)
            *p++ = buf[k] >= 32 ? (char)buf[k] : ' ';
        while (p[-1] == ' ')
            p--;
        *p = 0;
        if (((buf[0] & 0x1F) == 0 || (buf[0] & 0x1F) == 7) && n < DRV_MAXUNITS) {
            unsigned char rmb = buf[1] & 0x80;  /* ZIP, JAZ, MO, SyQuest  */
            unsigned long cap;
            for (k = 0; k < 4; k++) {   /* Unit Attention abholen          */
                cdb6(0x00, 0);
                if (run(id, 6, 0, 0, 300) == SCSI_OK)
                    break;
                req_sense(id);
            }
            cap = capacity(id, r->buf_phys, buf);
            if (cap || rmb) {
                r->blocks[n] = cap;
                r->bsize[n] = rmb ? 512 | DRV_BS_REMOVABLE : 0;
                bsz[n] = 512;
                rem[n] = rmb ? 1 : 0;
                chg[n] = 0;
                target[n++] = (unsigned char)id;
                if (cap) {
                    p = scat(p, ", ");
                    p = udec(p, (unsigned)(cap >> 11));
                    p = scat(p, " MB");
                } else
                    p = scat(p, " (kein Medium)");
            } else
                p = scat(p, " (nicht bereit)");
        } else if ((buf[0] & 0x1F) == 5 && n < DRV_MAXUNITS) {
            for (k = 0; k < 4; k++) {
                cdb6(0x00, 0);
                if (run(id, 6, 0, 0, 300) == SCSI_OK)
                    break;
                req_sense(id);
            }
            r->blocks[n] = 0xFFFFFFFFUL;
            r->bsize[n] = 2048;
            bsz[n] = 2048;
            target[n++] = (unsigned char)id;
        }
        scat(p, "\n");
        dputs(line);
    }
    nunits = n;
    r->units = (unsigned char)n;
    r->count = 16 | DRV_CNT_WMULTI;     /* Bloecke je READ/WRITE(10)       */
    r->lba = DRV_BIGCNT;                /* ab 6.10 32 KB                   */
    r->status = n ? DRV_OK : DRV_ERR_NODEV;
}
#pragma code_seg("_TEXT", "CODE")

static void xfer(int write)
{
    struct drv_req __far *r = REQ;
    unsigned long l = r->lba;
    unsigned n = r->count == 0 ? 1 : r->count;
    int tries, rc = 0, spin = 0, busy = 0;
    unsigned sk;

    if (r->unit >= nunits) {
        r->status = DRV_ERR_IO;
        return;
    }
    if (write && bsz[r->unit] != 512) {
        r->status = DRV_ERR_WP;
        return;
    }
    if (bsz[r->unit] != 512)
        n = 1;
    else if (n > DRV_BIGCNT) {          /* nie still kuerzen               */
        r->status = DRV_ERR_IO;
        return;
    }
    for (tries = 0; tries < 3; tries++) {
        unsigned i;
        for (i = 0; i < 12; i++)
            cdb[i] = 0;
        cdb[0] = write ? 0x2A : 0x28;   /* WRITE(10) / READ(10)            */
        cdb[2] = (unsigned char)(l >> 24);
        cdb[3] = (unsigned char)(l >> 16);
        cdb[4] = (unsigned char)(l >> 8);
        cdb[5] = (unsigned char)l;
        cdb[8] = (unsigned char)n;
        rc = run(target[r->unit], 10, r->buf_phys,
                 (unsigned long)n << (bsz[r->unit] == 512 ? 9 : 11), SE_TMO(r->unit));
        if (rc == SCSI_BUSY && se_busy(busy++)) {
            tries--;
            continue;
        }
        if (rc == SCSI_OK) {
            se_slow[r->unit] = 0;
            r->status = DRV_OK;
            return;
        }
        if (rc == SCSI_CHECK) {
            sk = req_sense(target[r->unit]);
            if ((sk >> 8) == 1) {
                se_recov(r->unit, sk, l);
                r->status = DRV_OK;
                return;
            }
            if (rem[r->unit] && (sk >> 8) == 6) {   /* gewechselt: der Kernel  */
                chg[r->unit] = 1;                   /* soll neu einhaengen     */
                r->status = DRV_ERR_CHANGED;
                return;
            }
            if (sk == 0x23A && (rem[r->unit] || (bsz[r->unit] != 512 && tries > 0))) {
                chg[r->unit] = 1;
                r->status = DRV_ERR_NOTREADY;   /* keine CD/kein Medium    */
                return;
            }
            if (sk == 0x204 && spin < 20) {     /* wird gerade bereit      */
                spin++;
                tries--;
                cli();
                proc_block(0xFFFF, 50);
            }
        }
    }
    if (rc == SCSI_FAIL)
        se_slow[r->unit] = 1;
    r->status = DRV_ERR_IO;
}

/* Wechselplatte: Medium da? gewechselt? (TEST UNIT READY; ein
   Wechsel kommt als Unit Attention 6/28h, kein Medium als 2/3Ah) */
static void media(void)
{
    struct drv_req __far *r = REQ;
    unsigned u = r->unit, k, sk, spin = 0;
    unsigned char __far *buf = MK_FP(r->buf_sel, r->buf_off);
    unsigned long cap;

    r->count = 0;
    r->status = DRV_ERR_IO;
    if (u >= nunits || !rem[u])
        return;
    for (k = 0; k < 6; k++) {
        cdb6(0x00, 0);
        if (run(target[u], 6, 0, 0, 300) == SCSI_OK)
            break;
        sk = req_sense(target[u]);
        if ((sk >> 8) == 6)
            chg[u] = 1;
        else if (sk == 0x23A) {
            chg[u] = 1;
            r->status = DRV_ERR_NOTREADY;
            return;
        } else if (sk == 0x204 && spin < 20) {  /* laeuft gerade an       */
            spin++;
            k--;
            cli();
            proc_block(0xFFFF, 50);
        }
    }
    if (k == 6)
        return;
    if (chg[u]) {
        if ((cap = capacity(target[u], r->buf_phys, buf)) == 0)
            return;
        r->lba = cap;
        r->count = 1;
        chg[u] = 0;
    }
    r->status = DRV_OK;
}

/* Auswerfen: erst Entnahme erlauben (PREVENT ALLOW 1Eh mit 0), dann
   START STOP UNIT (1Bh) mit LoEj = 1, Start = 0 */
/* CD-Audio (DRV_CDAUDIO, 6.6): Befehl aus cdaudio.h, nach einem Fehler
   (Unit Attention nach Wechsel) einmal wiederholt */
static void cd_audio(void)
{
    struct drv_req __far *r = REQ;
    unsigned u = r->unit, n, cl, k;
    r->status = DRV_ERR_CMD;
    if (u >= nunits || bsz[u] != 2048 || !(cl = cda_cdb(cdb, r)) || (n = cda_n) > CDA_MAX)
        return;
    r->status = DRV_ERR_IO;
    for (k = 0; k < 2; k++) {
        if (run(target[u], cl, r->buf_phys, n, 1000) == SCSI_OK) {
            r->status = DRV_OK;
            return;
        }
    }
}

static void eject(void)
{
    struct drv_req __far *r = REQ;
    unsigned u = r->unit;
    r->status = DRV_ERR_CMD;
    if (u >= nunits || (!rem[u] && bsz[u] == 512))
        return;
    cdb6(0x1E, 0);
    run(target[u], 6, 0, 0, 300);
    cdb6(0x1B, 0x02);
    r->status = run(target[u], 6, 0, 0, 1000) == SCSI_OK ? DRV_OK : DRV_ERR_IO;
    if (bsz[u] == 512) {                    /* Wechselplatte: dazu Stop  */
        cdb6(0x1B, 0x00);                   /* (Iomega-ZIP wirft so aus, */
        run(target[u], 6, 0, 0, 1000);      /* 86Box nur so; Ergebnis egal) */
    }
    chg[u] = 1;
}

#define SYNC_RUN(u)   run(target[u], 10, 0, 0, SE_FLUSH)
#define SYNC_CHECK    SCSI_CHECK
#define SYNC_SENSE(u) req_sense(target[u])
#include "scsisync.h"

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISK, DRVB_PCI, (irq_on ? DRVF_IRQ : 0) | DRVF_DMA |
                     DRVF_FLUSH | DRVF_MEDIA | DRVF_EJECT | DRVF_CDAUDIO | DRVF_DEINIT, "NCR/Symbios 53C8xx (SCSI)", card.io,
                     irq_on ? irq : 0, 0xFF, ploc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_READ:
        xfer(0);
        break;
    case DRV_WRITE:
        xfer(1);
        break;
    case DRV_FLUSH:
        sync_units(r);
        break;
    case DRV_MEDIA:
        media();
        break;
    case DRV_CDAUDIO:
        cd_audio();
        break;
    case DRV_EJECT:
        eject();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Interrupts aus     */
        nc_stop(&card);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
