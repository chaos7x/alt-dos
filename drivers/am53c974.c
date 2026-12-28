/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AM53C974.SYS - PCI-SCSI mit AMD Am53C974/Am53C974A (PCscsi): Tekram
 * DC-390, viele Karten ohne Namen, SCSI-Teil des Am79C974 - AT-DOS 6.7,
 * braucht einen 386 (32-Bit-Portzugriffe)
 *
 * CONFIG.SYS:  DEVICE=AM53C974.SYS [/ID:7] [/NOIRQ]
 *
 * Der Chip ist ein NCR 53C94 mit eigener PCI-Busmaster-Einheit: Auswahl
 * mit ATN, IDENTIFY und Befehl uebertraegt er selbst aus dem FIFO, die
 * Daten gehen per Busmaster direkt in den Puffer des Kernels, Status und
 * Abschlussmeldung holt "Initiator Command Complete". Zwischen den
 * Schritten ein Interrupt; bis dahin schlaeft der Task (/NOIRQ oder ein
 * belegter IRQ: Abfragebetrieb). Asynchron, ohne Trennen vom Bus, ein
 * Auftrag zur Zeit.
 *
 * Nachgelesen: AMD Am53C974 PCscsi Technical Manual (Register) und Linux
 * drivers/scsi/am53c974.c, esp_scsi.c (Reihenfolge der Busmaster-Befehle).
 */
#include "scsilib.h"

/* ---- 32-Bit-Ports (386) ---------------------------------------------- */
unsigned long inl(unsigned port);
#pragma aux inl = "in eax,dx" "mov edx,eax" "shr edx,16" \
    __parm [__dx] __value [__dx __ax] __modify __exact [__ax __dx];
void outl(unsigned port, unsigned lo, unsigned hi);
#pragma aux outl = "push ebx" "shl ebx,16" "mov bx,ax" "xchg eax,ebx" \
    "out dx,eax" "xchg eax,ebx" "pop ebx" \
    __parm [__dx] [__ax] [__bx] __modify __exact [];

/* ---- Register (I/O, SCSI-Teil je Byte im Abstand 4) --------------------- */
#define TCLO    0x00                    /* Zaehler, Bits 0-7              */
#define TCMID   0x04
#define FIFO    0x08
#define CMD     0x0C
#define RSTAT   0x10                    /* lesen: Status mit Phase        */
#define WBUSID  0x10                    /* schreiben: Ziel                */
#define RINTR   0x14                    /* lesen: Ereignisse (loescht)    */
#define WSEL    0x14                    /* schreiben: Auswahlfrist        */
#define WSYNTP  0x18
#define RFLAGS  0x1C                    /* lesen: Bytes im FIFO           */
#define WSYNO   0x1C                    /* schreiben: Offset, 0 = asynchron */
#define CFG1    0x20
#define WCCF    0x24                    /* Taktteiler                     */
#define CFG2    0x2C
#define CFG3    0x30
#define DMACMD  0x40                    /* Busmaster-Teil, 32 Bit         */
#define DMASTC  0x44                    /* Laenge                         */
#define DMASPA  0x48                    /* physische Adresse              */
#define DMASTAT 0x54

#define C_NOP     0x00
#define C_FLUSH   0x01
#define C_RESET   0x02
#define C_BUSRST  0x03
#define C_TI      0x10                  /* Transfer Information           */
#define C_ICCS    0x11                  /* Status und Meldung holen       */
#define C_MSGACC  0x12
#define C_SELATN  0x42
#define C_DMA     0x80

#define ST_INT    0x80
#define ST_TC     0x10                  /* Zaehler ist auf 0              */
#define IN_DC     0x20                  /* Bus frei / Auswahl ohne Antwort */
#define IN_IL     0x40                  /* ungueltiger Befehl             */
#define IN_RST    0x80

#define PH_DO     0
#define PH_DI     1
#define PH_CMD    2
#define PH_ST     3
#define PH_MO     6
#define PH_MI     7

#define D_IDLE    0x00
#define D_BLAST   0x01                  /* Rest des Busmaster-FIFO schreiben */
#define D_START   0x03
#define D_TOMEM   0x80
#define DS_BCMPLT 0x20                  /* BLAST fertig                   */

static unsigned io, irq, ploc;
static volatile unsigned char done, irq_on;
static unsigned char g_st, g_in;        /* Status/Ereignis des Interrupts */
#define EV_DONE 1

static unsigned char rd8(unsigned r) { return inp(io + r); }
static void wr8(unsigned r, unsigned char v) { outp(io + r, v); }
static void wr32(unsigned r, unsigned long v)
{
    outl(io + r, (unsigned)v, (unsigned)(v >> 16));
}

static void chip_init(void)
{
    unsigned k;
    wr8(CMD, C_RESET);
    wr8(CMD, C_NOP);                    /* erst danach nimmt er Befehle   */
    for (k = 0; k < 20; k++)
        inp(0x80);
    wr8(CFG1, (unsigned char)(host | 0x10));    /* Paritaet               */
    wr8(CFG2, 0);
    wr8(CFG3, 0);
    wr8(WCCF, 0);                       /* 40 MHz                         */
    wr8(WSEL, 0x99);                    /* Auswahlfrist 250 ms            */
    wr8(WSYNTP, 0);
    wr8(WSYNO, 0);                      /* asynchron                      */
    wr32(DMACMD, D_IDLE);
    rd8(RINTR);                         /* alte Meldungen abholen         */
    inl(io + DMASTAT);
}

/* Bus zuruecksetzen: danach gilt ueberall wieder asynchron und schmal
   (das BIOS der Karte kann anderes ausgehandelt haben) */
static void bus_reset(void)
{
    unsigned k;
    wr8(CFG1, (unsigned char)(host | 0x50));    /* ohne eigenen Interrupt */
    wr8(CMD, C_BUSRST);
    for (k = 0; k < 100; k++)           /* > 25 us                        */
        inp(0x80);
    chip_init();
    delay(50);                          /* Geraete erholen sich           */
}

/* Interrupt des Chips abholen -> 1 = es war einer. Reihenfolge: Status
   vor RINTR, dessen Lesen loescht beides und nimmt die Leitung weg */
static int collect(void)
{
    unsigned char s = rd8(RSTAT);
    if (!(s & ST_INT))
        return 0;
    g_st = s;
    g_in = rd8(RINTR);
    done = 1;
    return 1;
}

static void am_irq(unsigned n)
{
    (void)n;
    if (collect())
        proc_run(EV_DONE);
}

static unsigned t0, t_max;              /* Beginn und Frist des Befehls   */

/* auf den naechsten Interrupt warten; -1 = Frist um */
static int wait_chip(void)
{
    unsigned k;
    for (k = 0; k < 200; k++) {         /* Busphasen dauern Mikrosekunden */
        cli();
        if (done || collect()) {
            sti();
            return 0;
        }
        sti();
    }
    for (;;) {
        cli();
        if (done || collect()) {
            sti();
            return 0;
        }
        if (irq_on)
            proc_block(EV_DONE, 2);     /* kehrt mit STI zurueck          */
        else
            sti();
        if ((unsigned)(ticks() - t0) > t_max)
            return -1;
    }
}

static int step(unsigned char c)        /* Befehl an den Chip, warten     */
{
    done = 0;
    wr8(CMD, c);
    return wait_chip();
}

/* len Bytes ab a uebertragen; -> Rest (nicht uebertragen), FFFFh = Frist */
static unsigned dma(int in, unsigned long a, unsigned len)
{
    unsigned char dir = in ? D_TOMEM : 0;
    unsigned left, k;

    wr32(DMACMD, dir | D_IDLE);
    wr8(TCLO, (unsigned char)len);
    wr8(TCMID, (unsigned char)(len >> 8));
    wr32(DMASTC, len);
    wr32(DMASPA, a);
    done = 0;
    wr8(CMD, C_TI | C_DMA);
    wr32(DMACMD, dir | D_START);
    if (wait_chip())
        return 0xFFFF;
    left = (g_st & ST_TC) ? 0 : rd8(TCLO) | ((unsigned)rd8(TCMID) << 8);
    if (in) {
        for (k = 0; k < 1000 && (rd8(RFLAGS) & 0x1F) > 1; k++)
            ;
        wr32(DMACMD, dir | D_BLAST);
        for (k = 0; k < 10000 && !(inl(io + DMASTAT) & DS_BCMPLT); k++)
            ;
        if (((len - left) & 1) && (rd8(RFLAGS) & 0x1F) == 1)
            *(unsigned char __far *)MK_FP(b_sel, b_off + (unsigned)(a - b_phys) + len - left - 1) =
                rd8(FIFO);              /* ungerades letztes Byte bleibt  */
    } else {
        left += rd8(RFLAGS) & 0x1F;     /* geholt, aber nicht gesendet    */
        if (left)
            wr8(CMD, C_FLUSH);
    }
    wr32(DMACMD, dir | D_IDLE);
    return left;
}

static int run(unsigned id, unsigned cdblen, unsigned len, unsigned tmo)
{
    unsigned i, left = len, n;
    unsigned char st = 0xFF, m;

    t0 = ticks();
    t_max = tmo;
    if (rd8(RSTAT) & ST_INT)            /* Rest eines alten Befehls       */
        rd8(RINTR);
    wr8(CMD, C_FLUSH);
    wr8(WBUSID, (unsigned char)id);
    wr8(FIFO, 0x80);                    /* IDENTIFY, LUN 0, ohne Trennen  */
    for (i = 0; i < cdblen; i++)
        wr8(FIFO, cdb[i]);
    if (step(C_SELATN))
        goto hang;
    if (g_in & IN_DC)
        return SCSI_NODEV;
    for (i = 0; i < 64; i++) {
        if (g_in & (IN_RST | IN_IL))
            goto hang;
        if (g_in & IN_DC)               /* Bus frei ohne Abschluss        */
            return SCSI_FAIL;
        switch (g_st & 7) {
        case PH_DO:
        case PH_DI:
            if (!left)                  /* Ziel will mehr als vereinbart  */
                goto hang;
            n = dma((g_st & 7) == PH_DI, b_phys + (len - left), left);
            if (n == 0xFFFF)
                goto hang;
            left = n;
            break;
        case PH_CMD:                    /* FIFO war nach dem Wechsel der  */
            if (!(rd8(RFLAGS) & 0x1F))  /* Phase noch nicht leer          */
                goto hang;
            if (step(C_TI))
                goto hang;
            break;
        case PH_ST:
            wr8(CMD, C_FLUSH);
            if (step(C_ICCS))
                goto hang;
            st = rd8(FIFO);
            m = rd8(FIFO);
            if (step(C_MSGACC))
                goto hang;
            if (m == 0 && (g_in & IN_DC))
                return st == 0 && left && SCSI_FULL(cdb[0]) ? SCSI_FAIL : SCSI_RC(st);
            break;
        case PH_MI:                     /* andere Meldung: uebergehen     */
            wr8(CMD, C_FLUSH);
            if (step(C_TI))
                goto hang;
            m = rd8(FIFO);
            if (step(C_MSGACC))
                goto hang;
            if (m == 0 && st != 0xFF && (g_in & IN_DC))
                return st == 0 && left && SCSI_FULL(cdb[0]) ? SCSI_FAIL : SCSI_RC(st);
            break;
        case PH_MO:
            wr8(CMD, C_FLUSH);
            wr8(FIFO, 0x08);            /* NO OPERATION                   */
            if (step(C_TI))
                goto hang;
            break;
        default:
            goto hang;
        }
    }
hang:
    bus_reset();
    return SCSI_FAIL;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned k;
    unsigned long v;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    lin = r->base;
    sl_hostid(r->args);
    ploc = pci_find(0x1022, 0x2020, 0);
    if (ploc == 0xFFFF) {
        dputs("  AM53C974.SYS: kein AMD 53C974 gefunden\n");
        return;
    }
    v = pci_rd(ploc, 0x10);             /* BAR 0: I/O                     */
    if (!(v & 1) || !(v & 0xFFFC)) {
        dputs("  AM53C974.SYS: BAR 0 ist kein I/O-Bereich\n");
        return;
    }
    io = (unsigned)v & 0xFFFC;
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    if (claim(RES_IO, io, 0x60)) {
        dputs("  AM53C974.SYS: Ports geh\x94ren schon einem anderen Treiber\n");
        return;
    }
    v = pci_rd(ploc, 0x04);
    pci_wr(ploc, 0x04, (unsigned)v | 0x0005, 2);        /* I/O + Busmaster */
    bus_reset();

    p = scat(line, "  AMD 53C974 (PCI ");
    p = hex(p, ploc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (ploc >> 3) & 31, 2);
    p = scat(p, ") an ");
    p = hex(p, io, 4);
    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 :
                           set_irq(irq | IRQ_SHARE, am_irq) ? 1 : 0) : 3;
    irq_on = k == 0;
    sl_banner(p, irq, k);
    sl_scan(r);
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISK, DRVB_PCI, (irq_on ? DRVF_IRQ : 0) | DRVF_DMA | SL_CAPS,
                     "AMD 53C974 (SCSI)", io, irq_on ? irq : 0, 0xFF, ploc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U                     */
    case DRV_SUSPEND:
        wr8(CMD, C_RESET);              /* haelt den Chip an, bis zum NOP */
        wr32(DMACMD, D_IDLE);
        r->status = DRV_OK;
        break;
    case DRV_RESUME:
        pci_wr(ploc, 0x04, (unsigned)pci_rd(ploc, 0x04) | 0x0005, 2);
        bus_reset();
        r->status = DRV_OK;
        break;
    default:
        sl_strategy(r);
    }
}
