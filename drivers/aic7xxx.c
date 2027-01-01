/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AIC7XXX.SYS - Adaptec-SCSI mit AIC-7870/7880 (PCI): AHA-2940, 2940W,
 * 2940 Ultra (UW), 2944UW und der Chip auf Hauptplatinen, seit 6.7 auch
 * Ultra2 mit AIC-7890/7896: AHA-2940U2W, 3950U2 - braucht einen 386
 *
 * und seit 6.8 AIC-7770 (EISA): AHA-2740, 2742, 2740W, 2744W.
 *
 * CONFIG.SYS:  DEVICE=AIC7XXX.SYS [/ID:7] [/NOIRQ] [/NOWIDE] [/I:11]
 *
 * Den Chip selbst kennt chip/aic7xxx.h (docs/TREIBERKERN.md), hier stehen
 * Suche, SCSI-Befehle und Meldungen. Gewartet wird erst kurz pausenlos,
 * danach schlafend bis zum Interrupt, mit /NOIRQ je Takt. /NOWIDE bleibt
 * schmal (IDs 0-7), /NODISC verbietet den Geraeten das Trennen.
 *
 * EISA (AIC-7770): IRQ und ID stehen in den Einstellungen der Karte
 * (5Ah-5Dh, vom EISA-BIOS geladen); ist dort kein
 * IRQ eingerichtet, legt /I:n ihn fest, sonst Abfragebetrieb. Den Pegel
 * waehlt IRQMS passend zum Interruptcontroller (ELCR). An der 274xT
 * bedient der Treiber nur Kanal A.
 *
 * Mehrere Karten oder zwei Kanaele (3940, 3950U2: zwei PCI-Geraete):
 * jede Zeile DEVICE=AIC7XXX.SYS nimmt den naechsten noch freien.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "cdaudio.h"
#include "scsierr.h"
#include "eisa.h"

#define EV_AIC 1
#define AIC_TICKS()     ticks()
#define AIC_LOCK()      cli()
#define AIC_UNLOCK()    sti()
#define AIC_SLEEP(a, n) proc_block(EV_AIC, n)   /* kehrt mit STI zurueck */
#define AIC_WAKE(a)     proc_run(EV_AIC)
#include "chip/aic7xxx.h"

static struct aic card;
static struct scsi_req req;             /* gilt nur bis zum ersten Warten */
static unsigned irq, eisa;              /* EISA: Steckplatz               */
static char line[128];
static unsigned long lin;               /* lineare = physische Basis      */
static const char *chip;
static unsigned char cdb[12];           /* wird gebaut, run() kopiert ihn  */

static unsigned long phys(const void *p)
{
    return lin + (unsigned)p;
}

static void card_irq(unsigned n)
{
    (void)n;
    aic_irq(&card);
}

/* Befehl: Ziel id, CDB (cdblen, aus cdb[]), Daten len Bytes ab der
   physischen Adresse buf (Richtung nach der Phase, die das Geraet waehlt).
   t = Frist in Takten */
static int run(unsigned id, unsigned cdblen, unsigned long buf, unsigned long len,
               unsigned t)
{
    unsigned k;
    req.id = (unsigned char)id;
    req.cdblen = (unsigned char)cdblen;
    req.ns = len ? 1 : 0;
    req.seg[0].phys = buf;
    req.seg[0].len = len;
    for (k = 0; k < 12; k++)
        req.cdb[k] = cdb[k];
    return aic_run(&card, &req, t);
}

static void cdb6(unsigned char o, unsigned char alloc)
{
    unsigned i;
    for (i = 0; i < 12; i++)
        cdb[i] = 0;
    cdb[0] = o;
    cdb[4] = alloc;
}

/* REQUEST SENSE: Sense Key << 8 | ASC, 0 = keine Antwort (Puffer je Ziel:
   ein anderer Task kann derweil dasselbe fuer sein Geraet tun) */
static unsigned char sense[16][18];

static unsigned req_sense(unsigned id)
{
    cdb6(0x03, 18);
    if (run(id, 6, phys(sense[id]), 18, 300) != SCSI_OK)
        return 0;
    return ((sense[id][2] & 0x0F) << 8) | sense[id][12];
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

static const struct { unsigned ven, id; const char *name; } chips[] = {
    { 0x9004, 0x7178, "AHA-2940 (AIC-7870)" }, { 0x9004, 0x7078, "AIC-7870" },
    { 0x9004, 0x7278, "AHA-3940 (AIC-7870)" },
    { 0x9004, 0x7478, "AHA-2944 (AIC-7870)" },
    { 0x9004, 0x8178, "AHA-2940 Ultra (AIC-7880)" },
    { 0x9004, 0x8078, "AIC-7880" },
    { 0x9004, 0x8278, "AHA-3940 Ultra (AIC-7880)" },
    { 0x9004, 0x8478, "AHA-2944 Ultra (AIC-7880)" },
    { 0x9005, 0x0010, "AHA-2940U2W (AIC-7890)" },
    { 0x9005, 0x0011, "AHA-2930U2 (AIC-7890)" },
    { 0x9005, 0x001F, "AIC-7890" },
    { 0x9005, 0x0050, "AHA-3950U2B (AIC-7896)" },
    { 0x9005, 0x0051, "AHA-3950U2D (AIC-7896)" },
    { 0x9005, 0x005F, "AIC-7896" }
};

static unsigned ploc;                   /* gefundene Karte (PCI-Ort)       */

/* Karte ueber den PCI-Dienst des Kernels suchen: die erste, deren Ports
   noch keinem Treiber gehoeren (zweite Zeile = zweite Karte bzw. zweiter
   Kanal). 0 = gefunden, 1 = keine, 2 = alle vergeben */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int find_card(void)
{
    unsigned k, i;
    unsigned long v;
    int rc = 1;
    for (k = 0; k < sizeof(chips) / sizeof(chips[0]); k++)
        for (i = 0; i < 4; i++) {
            if ((ploc = pci_find(chips[k].ven, chips[k].id, i)) == 0xFFFF)
                break;
            v = pci_rd(ploc, 0x10);     /* BAR 0: I/O                      */
            if (!(v & 1) || ((unsigned)v & 0xFFFC) == 0)
                continue;
            card.io = (unsigned)v & 0xFFFC;
            if (claim(RES_IO, card.io, 0x100)) {
                rc = 2;
                continue;
            }
            chip = chips[k].name;
            card.u2 = chips[k].ven == 0x9005;
            return 0;
        }
    if (rc == 1 && eisa_bus())
        for (i = 1; i < 16; i++) {
            v = eisa_id(i);
            if ((v & 0xFFFFFFF0UL) != 0x04907770UL)     /* ADP7770/7771   */
                continue;
            card.io = (i << 12) | 0xC00;
            if (claim(RES_IO, card.io, 0x100)) {
                rc = 2;
                continue;
            }
            chip = "AHA-274x (AIC-7770)";
            eisa = i;
            card.eisa = 1;
            ploc = 0xFFFF;
            return 0;
        }
    return rc;
}

/* EISA: ID, Abschluss und IRQ aus den Einstellungen der Karte */
static void eisa_setup(const char __far *a, int idopt)
{
    unsigned k;
    ax_wr(&card, AX_HCNTRL, AX_PAUSE);
    for (k = 0; k < 1000 && !(ax_rd(&card, AX_HCNTRL) & AX_PAUSE); k++)
        ;
    irq = ax_rd(&card, AX_INTDEF) & 0x0F;
    for (; *a; a++)                     /* /I:n                            */
        if (a[0] == '/' && (a[1] & 0xDF) == 'I' && a[2] == ':') {
            for (k = 0, a += 3; *a >= '0' && *a <= '9'; a++)
                k = k * 10 + *a - '0';
            if (k > 8 && k < 16 && k != 13) {
                irq = k;
                ax_wr(&card, AX_INTDEF, (unsigned char)((ax_rd(&card, AX_INTDEF) & 0xF0) | k));
            }
            break;
        }
    k = ax_rd(&card, AX_SCSICONF);
    if (!idopt)
        card.host = (ax_rd(&card, AX_SBLKCTL) & AX_SELWIDE) && (ax_rd(&card, AX_SCSICONF + 1) & 15) ?
               ax_rd(&card, AX_SCSICONF + 1) & 15 : k & 7;      /* 0 = nicht gesetzt  */
    if (!(k & 0x80))
        card.sx1 &= ~AX_STPWEN;                 /* Abschluss aus                   */
    if (!(k & 0x20))
        card.sx1 &= ~AX_ENSPCHK;                /* Paritaet im EISA-Setup aus      */
    if (irq && eisa_level(irq))
        card.hcb |= AX_IRQMS;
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
    aic_preset(&card);
    if (has_opt(r->args, "/NOPAR"))
        card.sx1 &= ~AX_ENSPCHK;
    card.host = 7;
    if ((a = has_opt(r->args, "/ID:") ? r->args : 0) != 0) {
        for (; *a && !(a[0] == ':' && a[-1] == 'D'); a++)
            ;
        if (*a == ':' && a[1] >= '0' && a[1] <= '9') {
            card.host = a[1] - '0';
            if (a[2] >= '0' && a[2] <= '9')
                card.host = card.host * 10 + a[2] - '0';
        }
    }
    card.wide = has_opt(r->args, "/NOWIDE") ? 0 : 1;     /* chip_reset prueft */
    if ((k = find_card()) != 0) {
        dputs(k == 1 ? "  AIC7XXX.SYS: kein Adaptec AIC-7770/7870/7880/789x gefunden\n"
                     : "  AIC7XXX.SYS: Ports geh\x94ren schon einem anderen Treiber\n");
        return;
    }
    bus = ploc >> 8;
    dev = (ploc >> 3) & 31;
    if (eisa)
        eisa_setup(r->args, a != 0);
    else {
        irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
        v = pci_rd(ploc, 0x04);
        pci_wr(ploc, 0x04, (unsigned)v | 0x0005, 2);    /* I/O + Busmaster */
    }
    aic_chip_reset(&card);
    if (card.host > (card.wide ? 15u : 7u))
        card.host = 7;
    aic_set_id(&card, card.host);

    p = scat(line, "  Adaptec ");
    p = scat(p, chip);
    if (eisa) {
        p = scat(p, ", EISA ");
        p = udec(p, eisa);
    } else {
        p = scat(p, ", PCI ");
        p = hex(p, bus, 2);
        p = scat(p, ":");
        p = hex(p, dev, 2);
    }
    p = scat(p, ", ");
    p = hex(p, card.io, 4);
    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 : set_irq(irq | IRQ_SHARE, card_irq) ? 1 : 0) : 3;
    card.irq_on = k == 0;
    p = scat(p, irq ? "h, IRQ " : "h, kein IRQ");
    if (irq)
        p = udec(p, irq);
    p = scat(p, k == 1 ? " belegt, Abfragebetrieb" : k == 2 ? " nicht benutzt (/NOIRQ)" :
                k == 3 ? (irq ? " ung\x81ltig, Abfragebetrieb" : ", Abfragebetrieb") : "");
    p = scat(p, card.wide ? ", Wide" : "");
    p = scat(p, k == 0 && !has_opt(r->args, "/NODISC") ? ", Trennen" : "");
    p = scat(p, ", ID ");
    p = udec(p, card.host);
    scat(p, "\n");
    dputs(line);

    for (id = 0; id < (card.wide ? 16u : 8u); id++) {
        if (id == card.host)
            continue;
        cdb6(0x12, 36);                 /* INQUIRY                         */
        if (run(id, 6, r->buf_phys, 36, 100) != SCSI_OK)
            continue;
        p = scat(line, "  SCSI-ID ");
        p = udec(p, id);
        p = scat(p, (buf[0] & 0x1F) == 0 ? ((buf[1] & 0x80) ? ": Wechselplatte " : ": Festplatte ") :
                    (buf[0] & 0x1F) == 7 ? ": MO-Laufwerk " :
                    (buf[0] & 0x1F) == 5 ? ": CD-ROM " : ": Ger\x84t ");
        for (k = 8; k < 32; k++)
            *p++ = buf[k] >= 32 ? (char)buf[k] : ' ';
        while (p[-1] == ' ')
            p--;
        *p = 0;
        if (card.wd[id] == 1)
            p = scat(p, " (Wide)");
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
                r->bsize[n] = (rmb ? 512 | DRV_BS_REMOVABLE : 0) | DRV_BS_GROUP(n);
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
            r->bsize[n] = 2048 | DRV_BS_GROUP(n);
            bsz[n] = 2048;
            target[n++] = (unsigned char)id;
        }
        scat(p, "\n");
        dputs(line);
    }
    nunits = n;
    /* ab jetzt trennen - nur mit IRQ: im Abfragebetrieb kostete jede
       Wiederauswahl einen Takt Schlaf */
    card.discon = card.irq_on && !has_opt(r->args, "/NODISC");
    r->units = (unsigned char)n;
    r->count = 16 | DRV_CNT_WMULTI | DRV_CNT_CDRUN;     /* Bloecke je READ/WRITE(10) */
    r->lba = DRV_BIGCNT;                /* Platten: 32 KB je Auftrag       */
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
    if (n > (bsz[r->unit] == 512 ? DRV_BIGCNT : 16)) {  /* je 32 KB      */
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
        cda_cdb(cdb, r);                /* derweil baute ein anderer Task
                                           seinen Befehl in cdb[]         */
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
        drv_info_put(r, DRVC_DISK, eisa ? DRVB_ISA : DRVB_PCI, (card.irq_on ? DRVF_IRQ : 0) | DRVF_DMA |
                     DRVF_FLUSH | DRVF_MEDIA | DRVF_EJECT | DRVF_CDAUDIO | DRVF_DEINIT, "Adaptec AIC-7xxx (SCSI)", card.io,
                     card.irq_on ? irq : 0, 0xFF, ploc);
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
    case DRV_DEINIT:                    /* DEVLOAD /U: Interrupts aus,    */
        aic_stop(&card);                /* keine Wiederauswahl mehr       */
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
