/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WD33C93.SYS - Maynard 16-Bit-SCSI-Karte mit WD33C93(A/B) am ISA-Bus -
 * AT-DOS 6.8
 *
 * CONFIG.SYS:  DEVICE=WD33C93.SYS [/P:370] [/ID:7]
 *
 * Der Chip macht Auswahl, IDENTIFY, Befehl, Status und Abschlussmeldung mit
 * einem einzigen Befehl ("Select and Transfer") selbst; die Daten holt der
 * Treiber Byte fuer Byte aus dem Datenregister (Port-E/A). Kein Interrupt
 * und kein DMA: der Chip meldet das erste Datenbyte ohnehin nur im
 * Statusregister. Dauert es laenger, schlaeft der Task tickweise. Ein
 * Auftrag zur Zeit, ohne Trennen vom Bus, asynchron.
 *
 * Ports: +0 lesen Hilfsstatus, schreiben Registernummer; +1 Register;
 * +2 (nur schreiben) Kartensteuerung: Bit 0 SCSI-Reset, 3-5 IRQ, 6-7 DMA.
 *
 * Nachgelesen: WD33C93A/B Data Sheet und Linux drivers/scsi/wd33c93.c
 * (Ablauf); die Kartensteuerung in 86Box scsi_maynard.c. Kein Code
 * uebernommen. Nur 286-Befehle.
 */
#define SL_CDBOUT
#define SL_NOIRQ
#include "scsilib.h"

/* Hilfsstatus */
#define A_INT     0x80
#define A_LCI     0x40                  /* letzter Befehl ignoriert       */
#define A_BSY     0x20
#define A_CIP     0x10
#define A_DBR     0x01                  /* Datenregister bereit           */
/* Register */
#define R_OWNID   0x00
#define R_CTRL    0x01
#define   C_EDI     0x08                /* fertig erst, wenn der Bus frei */
#define R_TIMEOUT 0x02
#define R_CDB     0x03
#define R_LUN     0x0F                  /* danach: Status des Ziels       */
#define R_PHASE   0x10
#define   PH_DATA   0x46                /* Daten erledigt, weiter danach  */
#define R_SYNC    0x11
#define R_COUNT   0x12
#define R_DEST    0x15
#define   D_IN      0x40                /* Daten vom Geraet               */
#define R_SRC     0x16
#define R_CSR     0x17
#define R_CMD     0x18
#define   W_RESET   0x00
#define   W_SELXFER 0x08
#define   W_XFER    0x20
#define R_DATA    0x19
/* Ergebnisse (R_CSR) */
#define S_DONE    0x16
#define S_SELTO   0x42

static unsigned io;

static void wr(unsigned char r, unsigned char v)
{
    outp(io, r);
    outp(io + 1, v);
}

static unsigned char rd(unsigned char r)
{
    outp(io, r);
    return inp(io + 1);
}

/* auf den Interrupt des Chips warten -> R_CSR, 0xFF = keiner */
static unsigned char csr_wait(unsigned tmo)
{
    unsigned t = ticks();
    while (!(inp(io) & A_INT))
        if ((unsigned)(ticks() - t) > tmo)
            return 0xFF;
    return rd(R_CSR);
}

/* SCSI-Bus und Chip zuruecksetzen; 0 = ok */
static int chip_reset(void)
{
    unsigned char s;
    outp(io + 2, 1);
    delay(2);
    outp(io + 2, 0);
    delay(2);
    if (inp(io) & A_INT)
        rd(R_CSR);
    wr(R_OWNID, (unsigned char)host);   /* 8-10 MHz, ohne Zusaetze        */
    wr(R_CMD, W_RESET);
    s = csr_wait(20);
    wr(R_CTRL, C_EDI);
    wr(R_TIMEOUT, 32);                  /* rund 250 ms                    */
    wr(R_SYNC, 0);
    wr(R_SRC, 0);                       /* kein Trennen                   */
    return s > 1 ? -1 : 0;
}

static void set_count(unsigned n)
{
    outp(io, R_COUNT);                  /* zaehlt danach selbst weiter    */
    outp(io + 1, 0);
    outp(io + 1, (unsigned char)(n >> 8));
    outp(io + 1, (unsigned char)n);
}

static int run(unsigned id, unsigned cdblen, unsigned len, unsigned tmo)
{
    unsigned char __far *b = MK_FP(b_sel, b_off);
    unsigned char s, out = (unsigned char)cdb_out();
    unsigned i, t = ticks(), idle = 0;
    int rc;

    if (inp(io) & A_INT)                /* liegen gebliebene Meldung      */
        rd(R_CSR);
    if (inp(io) & (A_BSY | A_CIP))
        goto hang;
    outp(io, R_CDB);
    for (i = 0; i < 12; i++)
        outp(io + 1, i < cdblen ? cdb[i] : 0);
    outp(io + 1, 0);                    /* R_LUN                          */
    outp(io + 1, 0);                    /* R_PHASE: von vorn              */
    set_count(len);
    wr(R_DEST, (unsigned char)(id | (out ? 0 : D_IN)));
    wr(R_CMD, W_SELXFER);
    outp(io, R_DATA);

    for (i = 0;;) {
        s = inp(io);
        if (s & A_INT) {
            s = rd(R_CSR);
            if (s == S_DONE)
                break;
            if (s == S_SELTO)
                return SCSI_NODEV;
            if ((s & 0xF8) != 0x18 && (s & 0xF8) != 0x48)
                goto hang;              /* 18h/48h | Phase: Rueckfrage    */
            if ((s & 7) == (out ? 0 : 1) && i < len) {
                set_count(len - i);     /* Datenphase: von Hand weiter    */
                wr(R_CMD, W_XFER);
            } else if ((s & 7) == 3) {
                set_count(0);           /* weniger Daten: Status holen    */
                wr(R_PHASE, PH_DATA);
                wr(R_CMD, W_SELXFER);
            } else
                goto hang;
            outp(io, R_DATA);
            idle = 0;
        } else if (s & A_DBR) {
            if (i >= len)
                goto hang;
            if (out)
                outp(io + 1, b[i]);
            else
                b[i] = inp(io + 1);
            i++;
            idle = 0;
        } else if (++idle > 1000) {     /* rund 1-2 ms nichts: schlafen   */
            if ((unsigned)(ticks() - t) > tmo)
                goto hang;
            cli();
            proc_block(0xFFFF, 1);
        }
    }
    rc = rd(R_LUN);
    if (rc == 0 && i < len && SCSI_FULL(cdb[0]))
        return SCSI_FAIL;               /* es fehlen Daten                */
    return SCSI_RC(rc);
hang:
    chip_reset();
    delay(50);
    return SCSI_FAIL;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* erst nur lesen: in Ruhe steht im Hilfsstatus hoechstens INT. Dann zwei
   Befehlsbytes schreiben und zuruecklesen */
static int probe(unsigned p)
{
    if ((inp(p) & 0x7F) || (inp(p) & 0x7F) || claim(RES_IO, p, 7))
        return 0;
    io = p;
    wr(R_CDB, 0x55);
    outp(io + 1, 0xAA);
    return rd(R_CDB) == 0x55 && inp(io + 1) == 0xAA;
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned p7 = has_opt(r->args, "/P:370");
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    lin = r->base;
    if ((p7 || !probe(0x360)) && !probe(0x370)) {
        dputs("  WD33C93.SYS: keine Karte gefunden\n");
        return;
    }
    sl_hostid(r->args);
    if (chip_reset()) {
        dputs("  WD33C93.SYS: Karte antwortet nicht auf den Reset\n");
        return;
    }
    delay(50);
    p = scat(line, "  Maynard SCSI (WD33C93), Port ");
    p = hex(p, io, 3);
    p = scat(p, "h, Abfragebetrieb, SCSI-ID ");
    p = udec(p, host);
    scat(p, "\n");
    dputs(line);
    sl_scan(r);
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISK, DRVB_ISA, SL_CAPS,
                     "Maynard SCSI (WD33C93)", io, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_DEINIT:
    case DRV_SUSPEND:
        r->status = DRV_OK;
        break;
    case DRV_RESUME:
        r->status = chip_reset() ? DRV_ERR_IO : DRV_OK;
        break;
    default:
        sl_strategy(r);
    }
}
