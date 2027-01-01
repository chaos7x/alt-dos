/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AHA154X.SYS - Adaptec AHA-1540/1542 (ISA, Busmaster), auch BusLogic im
 *               154x-Modus und AHA-174x im Standard-Modus
 *
 * Die Karte selbst kennt chip/aha154x.h (docs/TREIBERKERN.md), hier stehen
 * Suche, Warten, SCSI-Befehle und Meldungen. Auf die Karte wartet der Task
 * schlafend (DevHlp ProcBlock), andere laufen weiter; der Interrupt der
 * Karte weckt ihn. Bleibt der Interrupt aus, obwohl die Mailbox voll ist
 * (Frist 2 Takte), zaehlt das als Fehltreffer; nach dreien wird wieder
 * abgefragt. /NOIRQ schaltet den Interrupt ab. Laeuft ein Befehl in die
 * Frist, setzt der Treiber die Karte zurueck (seit 6.8) - sonst schriebe
 * sie spaeter in den Befehlsblock des naechsten.
 *
 * Erkennung: Die ueblichen Adressen werden der Reihe nach nur gelesen
 * (x5_look), erst wenn das passt, bekommt die Karte einen Reset.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "cdaudio.h"
#include "scsierr.h"
#ifndef CDA_MAX
#define CDA_MAX     2048                /* 5.x                          */
#endif

#define HW_ITEXT                        /* Auskunft nur beim Start       */
#include "chip/aha154x.h"

static const unsigned ports[] = { 0x330, 0x334, 0x230, 0x234, 0x130, 0x134 };

static struct aha card;
static struct ah_mem mem;               /* CCB und Mailboxen, im DS      */
static struct scsi_req req;
static unsigned char target[DRV_MAXUNITS];
static unsigned bsz[DRV_MAXUNITS];      /* 512 Platte, 2048 CD-ROM      */
static unsigned char rem[DRV_MAXUNITS]; /* Wechselplatte (INQUIRY RMB)  */
static unsigned char chg[DRV_MAXUNITS]; /* Unit Attention gesehen       */
static unsigned nunits;
static char line[128];                  /* 80 war bei IDE.SYS zu knapp  */
static unsigned char irq_on, miss;
static unsigned char dmach = 0xFF;      /* ISA-DMA (DRV_INFO)           */
#define IRQ_WAIT    2                   /* Takte bis zum Blick auf die Mailbox */
#define EV_MBOX     1
static unsigned char cdb[12];

static int reset(void)                  /* 0 = ok, setzt auch den Bus zurueck */
{
    unsigned start = ticks(), k;
    x5_reset(&card.p);
    while ((k = x5_ready(&card.p)) == 0)
        if ((unsigned)(ticks() - start) > 300)
            return -1;
    return k == 1 ? 0 : -1;
}

/* ---- Interrupt -------------------------------------------------------- */
/* Quittieren (IRST), sonst bleibt die ISA-Leitung oben und kein weiterer
   Interrupt kommt an; Abfragen und Interrupt duerfen sich ueberholen. */
static void aha_irq(unsigned n)
{
    (void)n;
    if (x5_irq(&card.p))
        proc_run(EV_MBOX);
}

/* bis die Karte die Eingangs-Mailbox beschrieben hat; 0 = ok */
static int wait_mbox(unsigned t)
{
    unsigned start = ticks(), r;

    while (mem.in.code == 0) {
        if ((unsigned)(ticks() - start) > t)
            return -1;
        if (!irq_on)
            continue;
        cli();
        if (mem.in.code) {
            sti();
            break;
        }
        r = proc_block(EV_MBOX, IRQ_WAIT);
        if (r == 0)
            miss = 0;
        else if (mem.in.code && ++miss >= 3) {     /* fertig ohne Interrupt */
            irq_on = 0;
            unset_irq(card.p.irq);
            dputs("AHA154X.SYS: Interrupt bleibt aus, Abfragebetrieb\n");
        }
    }
    return 0;
}

/* ---- Welche Karte? ---------------------------------------------------- */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static char *identify(char *p)
{
    unsigned i = card.p.board;
    if (!card.p.bl)
        return scat(p, i == 'A' ? "Adaptec AHA-1540/1542A/B" :
                       i == 'D' ? "Adaptec AHA-1542C" :
                       i == 'E' ? "Adaptec AHA-1542CF" :
                       i == 'F' ? "Adaptec AHA-1542CP" : "Adaptec 154x");
    p = scat(p, "BusLogic BT-");
    p = scat(p, card.p.model[0] ? card.p.model : "54x");   /* NVRAM leer */
    p = scat(p, ", Firmware ");
    *p++ = card.p.fw[0];
    *p++ = '.';
    return scat(p, card.p.fw + 1);
}
#pragma code_seg("_TEXT", "CODE")

/* ---- SCSI-Befehl ausfuehren -------------------------------------------- */
static unsigned scsi_tmo = 1000;        /* Frist des naechsten Befehls    */
static unsigned last_sense;             /* Sense Key << 8 | ASC (Check Condition) */

static int scsi_dir(unsigned id, unsigned len, unsigned long buf, unsigned cdblen,
                    unsigned char dir)
{
    unsigned i;

    req.id = (unsigned char)id;
    req.cdblen = (unsigned char)cdblen;
    req.dir = len ? dir : SCSI_NONE;
    req.ns = len ? 1 : 0;
    req.seg[0].phys = buf;
    req.seg[0].len = len;
    for (i = 0; i < 12; i++)
        req.cdb[i] = cdb[i];
    ah_go(&card, &req);
    if (wait_mbox(nunits ? scsi_tmo : 300)) {   /* Laufwerk laeuft vielleicht an */
        reset();
        ah_setup(&card);
        delay(50);
        return SCSI_FAIL;
    }
    ah_done(&card, &req);
    if (!irq_on)
        x5_irq(&card.p);
    if (req.rc == SCSI_CHECK)
        last_sense = (unsigned)req.key << 8 | req.asc;
    return req.rc;
}

static int scsi(unsigned id, unsigned len, unsigned long buf, unsigned cdblen)
{
    return scsi_dir(id, len, buf, cdblen, SCSI_IN);
}

static void cdb6(unsigned char op, unsigned char alloc)
{
    unsigned i;
    for (i = 0; i < 12; i++)
        cdb[i] = 0;
    cdb[0] = op;
    cdb[4] = alloc;
}

/* READ CAPACITY -> Sektoren (0 = keine Antwort / nicht 512 Byte) */
static unsigned long capacity(unsigned id, unsigned long phys,
                              unsigned char __far *buf)
{
    unsigned k;
    for (k = 0; k < 12; k++)
        cdb[k] = 0;
    cdb[0] = 0x25;
    if (scsi(id, 8, phys, 10) != SCSI_OK || buf[6] != 2 || buf[7] != 0)
        return 0;
    return (((unsigned long)buf[0] << 24) | ((unsigned long)buf[1] << 16) |
            ((unsigned)buf[2] << 8) | buf[3]) + 1;
}

/* ---- Initialisierung --------------------------------------------------- */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned char __far *buf = MK_FP(r->buf_sel, r->buf_off);
    unsigned i, id, host, n = 0;
    int k;
    unsigned char dma;
    char *p;

    card.mem = &mem;
    card.phys = r->base + (unsigned)&mem;
    r->units = 0;
    for (i = 0; i < sizeof(ports) / sizeof(ports[0]); i++) {
        card.p.io = ports[i];
        if (!x5_look(&card.p) || claim(RES_IO, card.p.io, 4) == 1)
            continue;                   /* gehoert schon BUSLOGIC.SYS   */
        if (reset() == 0)
            break;
    }
    if (i == sizeof(ports) / sizeof(ports[0])) {
        r->status = DRV_ERR_NODEV;
        return;
    }

    x5_info(&card.p);
    if (!card.p.bl && card.p.board == 0x43) {
        dputs("  AHA154X.SYS: AHA-1740 im Standardmodus arbeitet unzuverl\x84ssig:\n"
              "  im EISA-Setup den erweiterten Modus w\x84hlen, dann AHA1740.SYS\n");
        r->status = DRV_ERR_NODEV;
        return;
    }
    dma = card.p.dma;
    host = card.p.host & 7;
    for (k = 0; k < 8; k++)
        if (dma & (1 << k))
            dmach = (unsigned char)k;
    if (!ah_setup(&card)) {
        dputs("  AHA154X: Mailbox-Initialisierung fehlgeschlagen\n");
        r->status = DRV_ERR_NODEV;
        return;
    }

    p = identify(scat(line, "  "));
    p = scat(p, " an Port ");
    *p++ = (char)('0' + (card.p.io >> 8));
    *p++ = (char)("0123456789ABCDEF"[(card.p.io >> 4) & 15]);
    *p++ = (char)("0123456789ABCDEF"[card.p.io & 15]);
    p = scat(p, "h, ");
    if (card.p.irq) {
        p = scat(p, "IRQ ");
        p = udec(p, card.p.irq);
        p = scat(p, ", ");
    }
    p = scat(p, "DMA ");
    for (k = 0; k < 8; k++)
        if (dma & (1 << k)) {
            *p++ = (char)('0' + k);
            claim(RES_DMA, k, 1);
        }
    scat(p, "\n");
    dputs(line);
    claim(RES_IO, card.p.io, 4);

    for (id = 0; id < 8; id++) {
        if (id == host)
            continue;
        cdb6(0x12, 36);                     /* INQUIRY                  */
        if (scsi(id, 36, r->buf_phys, 6) != SCSI_OK)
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
            unsigned char rmb = buf[1] & 0x80;  /* ZIP, JAZ, MO, SyQuest */
            unsigned long cap;
            for (k = 0; k < 4; k++) {       /* Unit Attention abholen   */
                cdb6(0x00, 0);              /* TEST UNIT READY          */
                if (scsi(id, 0, 0, 6) == SCSI_OK)
                    break;
            }
            cap = capacity(id, r->buf_phys, buf);
            if (cap || rmb) {               /* Wechselplatte auch leer  */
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
            } else {
                p = scat(p, " (nicht bereit)");
            }
        } else if ((buf[0] & 0x1F) == 5 && n < DRV_MAXUNITS) {
            /* CD-ROM: Einheit mit 2048-Byte-Bloecken; ob eine CD drin
               ist, prueft erst das Dateisystem beim Zugriff */
            for (k = 0; k < 4; k++) {
                cdb6(0x00, 0);
                if (scsi(id, 0, 0, 6) == SCSI_OK)
                    break;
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
    /* Interrupt erst nach der Erkennung (die fragt ab) */
    irq_on = 0;
    miss = 0;
    if (n && card.p.irq && !has_opt(r->args, "/NOIRQ")) {
        if (set_irq(card.p.irq, aha_irq) == 0)
            irq_on = 1;
        else {
            p = scat(line, "  AHA154X: IRQ ");
            p = udec(p, card.p.irq);
            scat(p, " belegt, Abfragebetrieb\n");
            dputs(line);
        }
    }
    r->units = (unsigned char)n;
    r->count = 16 | DRV_CNT_WMULTI | DRV_CNT_CDRUN;         /* Blockzahl READ/WRITE(10) */
    r->lba = DRV_BIGCNT;                /* Platten: 32 KB je Auftrag      */
    r->status = n ? DRV_OK : DRV_ERR_NODEV;
}
#pragma code_seg("_TEXT", "CODE")

/* gescheiterten Versuch in Sitzung 1 melden (Host- und Zielstatus aus
   dem CCB, Rueckgabe von scsi_dir) */
static void report(int write, unsigned u, unsigned long l, int rc, int t)
{
    char *p = scat(line, write ? "AHA154X.SYS: Schreibfehler, SCSI-ID " :
                                 "AHA154X.SYS: Lesefehler, SCSI-ID ");
    p = udec(p, target[u]);
    p = scat(p, ", Sektor ");
    p = hex(p, l, 8);
    p = scat(p, "h, ");
    p = scat(p, rc == SCSI_NODEV ? "Ger\x84t antwortet nicht" :
                rc == SCSI_CHECK ? "Check Condition" :
                mem.ccb.hstat == 0 && mem.ccb.tstat == 0 ? "Zeit\x81" "berschreitung" : "Fehler");
    p = scat(p, ", Host ");
    p = hex(p, mem.ccb.hstat, 2);
    p = scat(p, "h, Ziel ");
    p = hex(p, mem.ccb.tstat, 2);
    p = scat(p, "h, Versuch ");
    p = udec(p, (unsigned)t + 1);
    scat(p, irq_on ? ", IRQ\n" : ", Abfrage\n");
    dputs(line);
}

/* READ(10) / WRITE(10) eines Blocks */
static void xfer(int write)
{
    struct drv_req __far *r = REQ;
    unsigned long l = r->lba;
    unsigned n = r->count == 0 ? 1 : r->count;     /* WRITE auch, WMULTI */
    int tries, rc = 0, spin = 0, busy = 0;

    if (r->unit >= DRV_MAXUNITS) {
        r->status = DRV_ERR_IO;
        return;
    }
    for (tries = 0; tries < 3; tries++) {
        cdb[0] = write ? 0x2A : 0x28;       /* WRITE(10) / READ(10)     */
        cdb[1] = 0;
        cdb[2] = (unsigned char)(l >> 24);
        cdb[3] = (unsigned char)(l >> 16);
        cdb[4] = (unsigned char)(l >> 8);
        cdb[5] = (unsigned char)l;
        cdb[6] = 0;
        cdb[7] = 0;
        cdb[9] = 0;
        if (write && bsz[r->unit] != 512) {
            r->status = DRV_ERR_WP;
            return;
        }
        cdb[8] = (unsigned char)n;
        scsi_tmo = SE_TMO(r->unit);
        rc = scsi_dir(target[r->unit], n * bsz[r->unit], r->buf_phys, 10, write ? SCSI_OUT : SCSI_IN);
        scsi_tmo = 1000;
        if (rc == SCSI_BUSY && se_busy(busy++)) {
            tries--;
            continue;
        }
        if (rc == SCSI_CHECK && (last_sense >> 8) == 1) {
            se_recov(r->unit, last_sense, l);
            rc = SCSI_OK;
        }
        if (rc == SCSI_OK) {
            se_slow[r->unit] = 0;
            r->status = DRV_OK;
            return;
        }
        if (rc == SCSI_CHECK && rem[r->unit]) {     /* Wechselplatte    */
            chg[r->unit] = 1;
            if ((last_sense >> 8) == 6) {           /* gewechselt       */
                r->status = DRV_ERR_CHANGED;
                return;
            }
            if (last_sense == 0x23A) {              /* kein Medium      */
                r->status = DRV_ERR_NOTREADY;
                return;
            }
        }
        /* CD: keine drin (2/3Ah, beim zweiten Mal - nach einem Wechsel
           meldet manches Laufwerk das einmal); laeuft an (2/04h): warten */
        if (rc == SCSI_CHECK && bsz[r->unit] != 512) {
            if ((last_sense >> 8) == 5)     /* Audiospur (5/64h): kein  */
                break;                      /* Fehler des Laufwerks     */
            if (last_sense == 0x23A && tries > 0) {
                r->status = DRV_ERR_NOTREADY;
                return;
            }
            if (last_sense == 0x204 && spin < 20) {
                spin++;
                tries--;
                cli();
                proc_block(0x7F, 50);
                continue;
            }
        }
        /* CD: Check Condition beim ersten Zugriff nach dem Wechsel (Unit
           Attention) ist normal, nicht melden */
        if (!(rc == SCSI_CHECK && bsz[r->unit] != 512 && (tries == 0 || last_sense == 0x23A)))
            report(write, r->unit, l, rc, tries);
    }
    if (rc == SCSI_FAIL)
        se_slow[r->unit] = 1;
    r->status = DRV_ERR_IO;
}

/* Wechselplatte: Medium da? gewechselt? (TEST UNIT READY; Wechsel =
   Unit Attention 6/28h, kein Medium 2/3Ah) */
/* Auswerfen (PREVENT ALLOW 1Eh mit 0, dann START STOP UNIT mit LoEj) */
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
        if (scsi(target[u], n, r->buf_phys, cl) == SCSI_OK) {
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
    scsi(target[u], 0, 0, 6);
    cdb6(0x1B, 0x02);
    r->status = scsi(target[u], 0, 0, 6) == SCSI_OK ? DRV_OK : DRV_ERR_IO;
    if (bsz[u] == 512) {                    /* Wechselplatte: dazu Stop  */
        cdb6(0x1B, 0x00);                   /* (Iomega-ZIP wirft so aus, */
        scsi(target[u], 0, 0, 6);           /* 86Box nur so; Ergebnis egal) */
    }
    chg[u] = 1;
}

static void media(void)
{
    struct drv_req __far *r = REQ;
    unsigned u = r->unit, k, spin = 0;
    unsigned char __far *buf = MK_FP(r->buf_sel, r->buf_off);
    unsigned long cap;
    int rc;

    r->count = 0;
    r->status = DRV_ERR_IO;
    if (u >= nunits || !rem[u])
        return;
    for (k = 0; k < 6; k++) {
        cdb6(0x00, 0);
        if ((rc = scsi(target[u], 0, 0, 6)) == SCSI_OK)
            break;
        if (rc != SCSI_CHECK)
            continue;
        if ((last_sense >> 8) == 6)
            chg[u] = 1;
        else if (last_sense == 0x23A) {
            chg[u] = 1;
            r->status = DRV_ERR_NOTREADY;
            return;
        } else if (last_sense == 0x204 && spin < 20) {   /* laeuft an */
            spin++;
            k--;
            cli();
            proc_block(0x7F, 50);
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

/* SYNCHRONIZE CACHE(10) an alle Platten; Platten ohne Cache lehnen den
   Befehl ab (Check Condition) - das ist kein Fehler */
#define SYNC_RUN(u)   (scsi_tmo = SE_FLUSH, scsi_dir(target[u], 0, 0, 10, SCSI_NONE))
#define SYNC_CHECK    SCSI_CHECK
#define SYNC_SENSE(u) last_sense
#include "scsisync.h"

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISK, DRVB_ISA, (irq_on ? DRVF_IRQ : 0) | DRVF_DMA |
                     DRVF_FLUSH | DRVF_MEDIA | DRVF_EJECT | DRVF_CDAUDIO | DRVF_DEINIT, "Adaptec AHA-154x (SCSI)", card.p.io,
                     irq_on ? card.p.irq : 0, dmach, 0xFFFF);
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
        scsi_tmo = 1000;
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
    case DRV_DEINIT:                    /* DEVLOAD /U: nichts laeuft mehr */
        x5_irq(&card.p);                /* (ein Auftrag zur Zeit), Leitung
                                           frei machen                    */
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
