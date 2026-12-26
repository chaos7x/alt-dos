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
 * Treiber. Der Rechner legt Befehlsblock (CCB) und Mailboxen in den
 * Speicher, die Firmware der Karte macht den Rest samt Aushandeln von Wide
 * und Ultra; fertig ist ein Befehl, wenn sie die Eingangs-Mailbox
 * beschrieben hat. Ein Auftrag zur Zeit, bis dahin schlaeft der Task.
 *
 * PCI-Karten zeigen sich je nach Einstellung zusaetzlich an einem
 * ISA-Port (330h ...); der wird abgeschaltet, sonst nimmt AHA154X.SYS die
 * Karte ein zweites Mal. BUSLOGIC.SYS steht deshalb davor.
 *
 * Nachgelesen: Linux drivers/scsi/BusLogic.c, BusLogic.h (Befehle, Aufbau
 * von CCB und Mailbox). Nur 286-Befehle, die Karten sitzen aber in
 * Rechnern ab dem 386.
 */
#define SL_CDBOUT
#define SL_CARDID
#include "scsilib.h"

/* ---- Register ---------------------------------------------------------- */
#define CTRL    0x00                    /* schreiben                      */
#define STAT    0x00                    /* lesen                          */
#define DATA    0x01
#define INTR    0x02

#define C_SRST  0x40                    /* Soft-Reset                     */
#define C_IRST  0x20                    /* Interrupt quittieren           */
#define S_DACT  0x80                    /* Selbsttest laeuft              */
#define S_DFAIL 0x40
#define S_INIT  0x20                    /* Mailbox noch nicht eingerichtet */
#define S_IDLE  0x10
#define S_CDF   0x08                    /* Befehlsregister noch voll      */
#define S_DF    0x04                    /* Antwortbyte bereit             */
#define S_INVD  0x01                    /* Befehl abgelehnt               */
#define I_CMDC  0x04                    /* Befehl abgeschlossen           */
#define I_INTV  0x80

#define B_START   0x02                  /* Ausgangs-Mailbox ansehen       */
#define B_BOARD   0x04                  /* Board-ID, Firmware x.y         */
#define B_CONFIG  0x0B                  /* DMA, IRQ, eigene ID            */
#define B_XMBOX   0x81                  /* Mailboxen mit 32-Bit-Adresse   */
#define B_FW3     0x84                  /* dritte Stelle der Firmware     */
#define B_MODEL   0x8B
#define B_XSETUP  0x8D                  /* erweiterte Auskunft            */
#define B_ISAPORT 0x95                  /* ISA-Port waehlen, 6 = aus      */

/* ---- Befehlsblock und Mailboxen (32-Bit-Betrieb) ------------------------- */
struct ccb {
    unsigned char op, dir, cdblen, senselen;
    unsigned long len, data;
    unsigned char rsv1[2], hstat, tstat;
    unsigned char id, lun;
    unsigned char cdb[12];
    unsigned char rsv2[6];
    unsigned long sense;
};
struct mbox {
    unsigned long ccb;
    unsigned char b[3];
    unsigned char code;                 /* aus: 1 = starten; ein: fertig  */
};
#define DIR_IN    0x08
#define DIR_OUT   0x10
#define DIR_NONE  0x18
#define H_UNDER   0x0C                  /* Ziel lieferte weniger          */
#define H_SELTO   0x11                  /* keine Antwort auf die Auswahl  */

static struct ccb ccb;
static volatile struct mbox mb[2];      /* [0] aus, [1] ein               */

static unsigned io, irq, ploc = 0xFFFF;
static volatile unsigned char irq_on;
static volatile unsigned char cmdc;     /* I_CMDC, vom Interrupt abgeholt */
#define EV_MBOX 1

static void bl_irq(unsigned n)
{
    unsigned char i = inp(io + INTR);
    (void)n;
    if (i & I_INTV) {
        if (i & I_CMDC)
            cmdc = 1;
        outp(io + CTRL, C_IRST);
        proc_run(EV_MBOX);
    }
}

/* ---- Befehle an die Karte ------------------------------------------------ */
static int cmd_out(unsigned char b)
{
    unsigned t = ticks();
    while (inp(io + STAT) & S_CDF)
        if ((unsigned)(ticks() - t) > 100)
            return -1;
    outp(io + DATA, b);
    return 0;
}

static int data_in(void)
{
    unsigned t = ticks();
    while (!(inp(io + STAT) & S_DF)) {
        if (cmdc || (inp(io + INTR) & I_CMDC))      /* abgelehnt          */
            return -1;
        if ((unsigned)(ticks() - t) > 100)
            return -1;
    }
    return inp(io + DATA);
}

static int cmd_done(void)
{
    unsigned t = ticks();
    while (!cmdc && !(inp(io + INTR) & I_CMDC))
        if ((unsigned)(ticks() - t) > 50)
            return -1;
    outp(io + CTRL, C_IRST);
    cmdc = 0;
    return (inp(io + STAT) & S_INVD) ? -1 : 0;
}

static int card_reset(void)
{
    unsigned t = ticks();
    unsigned char s;
    outp(io + CTRL, C_SRST);
    cmdc = 0;
    for (;;) {
        s = inp(io + STAT);
        if (!(s & S_DACT) && (s & (S_IDLE | S_INIT)) == (S_IDLE | S_INIT))
            return (s & S_DFAIL) ? -1 : 0;
        if ((unsigned)(ticks() - t) > 500)
            return -1;
    }
}

/* Mailboxen anmelden, bei PCI den ISA-Port abschalten; 0 = ok */
static int card_setup(void)
{
    static unsigned char a[4];
    unsigned i;

    if (ploc != 0xFFFF && cmd_out(B_ISAPORT) == 0) {
        cmd_out(6);
        cmd_done();
    }
    mb[0].code = mb[1].code = 0;
    *(unsigned long *)a = lin + (unsigned)mb;
    if (cmd_out(B_XMBOX) || cmd_out(1))
        return -1;
    for (i = 0; i < 4; i++)
        if (cmd_out(a[i]))
            return -1;
    return cmd_done();
}

static int run(unsigned id, unsigned cdblen, unsigned len, unsigned tmo)
{
    unsigned i, t;
    unsigned char code;

    ccb.op = 0;                         /* Initiator                      */
    ccb.dir = !len ? DIR_NONE : cdb_out() ? DIR_OUT : DIR_IN;
    ccb.cdblen = (unsigned char)cdblen;
    ccb.senselen = 1;                   /* 1 = nicht selbst holen, das    */
    ccb.len = len;                      /* macht req_sense()              */
    ccb.data = len ? b_phys : 0;
    ccb.hstat = ccb.tstat = 0;
    ccb.id = (unsigned char)id;
    ccb.lun = 0;
    ccb.sense = 0;
    for (i = 0; i < 12; i++)
        ccb.cdb[i] = i < cdblen ? cdb[i] : 0;

    mb[1].code = 0;
    mb[0].ccb = lin + (unsigned)&ccb;
    mb[0].code = 1;
    t = ticks();
    if (cmd_out(B_START))
        goto hang;
    for (i = 0; i < 200 && !mb[1].code; i++)
        ;                               /* CD-Audio, Sense: Mikrosekunden */
    while (!mb[1].code) {
        cli();
        if (irq_on && !mb[1].code)
            proc_block(EV_MBOX, 2);     /* kehrt mit STI zurueck          */
        else
            sti();
        if ((unsigned)(ticks() - t) > tmo && !mb[1].code)
            goto hang;
    }
    code = mb[1].code;
    mb[1].code = 0;
    if (!irq_on)
        outp(io + CTRL, C_IRST);
    if (ccb.hstat == H_SELTO)
        return SCSI_NODEV;
    if (ccb.tstat == 2)
        return SCSI_CHECK;
    return (code == 1 || code == 4) && (ccb.hstat == 0 || ccb.hstat == H_UNDER) &&
           ccb.tstat == 0 ? SCSI_OK : SCSI_FAIL;
hang:                                   /* setzt auch den Bus zurueck     */
    card_reset();
    card_setup();
    delay(50);
    return SCSI_FAIL;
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
            io = (unsigned)v & 0xFFFC;
            if (claim(RES_IO, io, 4)) {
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

/* n Bytes Modellnummer holen; 0 = kein BusLogic (Adaptec lehnt 8Bh sofort
   ab, das Laengenbyte darf dann nicht mehr folgen) */
static char *get_model(char *p)
{
    unsigned t = ticks(), i;
    int c;
    if (cmd_out(B_MODEL))
        return 0;
    while ((unsigned)(ticks() - t) < 5 && !(inp(io + INTR) & I_CMDC))
        ;
    if (inp(io + INTR) & I_CMDC) {
        outp(io + CTRL, C_IRST);
        return 0;
    }
    cmd_out(5);
    for (i = 0; i < 5; i++)
        if ((c = data_in()) > ' ' && c < 127)
            *p++ = (char)c;
    *p = 0;
    cmd_done();
    return p;
}

static void init(void)
{
    static unsigned char x[14];
    struct drv_req __far *r = REQ;
    unsigned k, fw1 = 0, fw2 = 0;
    int c;
    unsigned char s;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    lin = r->base;
    if ((io = arg_port(r->args)) != 0) {
        s = inp(io + STAT);             /* erst nur lesen (AHA154X.SYS)   */
        if (s == 0xFF || (s & 0x02) || (inp(io + INTR) & 0x70)) {
            dputs("  BUSLOGIC.SYS: an diesem Port antwortet keine Karte\n");
            return;
        }
        k = claim(RES_IO, io, 4) ? 2 : 0;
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
    p = scat(line, "  BusLogic BT-");
    if ((p = get_model(p)) == 0) {
        dputs("  BUSLOGIC.SYS: keine BusLogic-Karte\n");
        return;
    }
    if (p == line + 14)                 /* Modell im NVRAM leer           */
        p = scat(line, "  BusLogic MultiMaster");
    if (cmd_out(B_BOARD) == 0) {
        data_in();
        data_in();
        fw1 = data_in();
        fw2 = data_in();
        cmd_done();
    }
    p = scat(p, ", Firmware ");
    *p++ = (char)fw1;
    *p++ = '.';
    *p++ = (char)fw2;
    if (cmd_out(B_FW3) == 0 && (c = data_in()) > ' ' && c < 127)
        *p++ = (char)c;
    cmd_done();
    if (cmd_out(B_CONFIG) == 0) {
        data_in();
        k = data_in();                  /* Bit 0-3: IRQ 9-12, 5/6: 14/15  */
        host = data_in() & 15;
        cmd_done();
        if (ploc == 0xFFFF)
            for (irq = 0, c = 0; c < 7; c++)
                if (k & (1 << c))
                    irq = c < 4 ? 9 + c : c == 4 ? 0 : 9 + c;
    }
    /* erweiterte Auskunft: Byte 0 Busart ('A' = ISA-Adressen, 24 Bit),
       Byte 13 Bit 0 = Wide */
    if (cmd_out(B_XSETUP) == 0 && cmd_out(14) == 0) {
        for (k = 0; k < 14; k++)
            x[k] = (c = data_in()) < 0 ? 0 : (unsigned char)c;
        cmd_done();
        if (x[13] & 1)
            sl_ids = 16;
    }
    if (card_setup()) {
        dputs("  BUSLOGIC.SYS: Karte kennt keine 32-Bit-Mailboxen (AHA154X.SYS nehmen)\n");
        return;
    }
    p = scat(p, " an ");
    p = hex(p, io, ploc == 0xFFFF ? 3 : 4);
    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 :
                           set_irq(ploc == 0xFFFF ? irq : irq | IRQ_SHARE, bl_irq) ? 1 : 0) : 3;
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
        drv_info_put(r, DRVC_DISK, ploc == 0xFFFF ? DRVB_ISA : DRVB_PCI,
                     (irq_on ? DRVF_IRQ : 0) | DRVF_DMA | SL_CAPS,
                     "BusLogic MultiMaster (SCSI)", io, irq_on ? irq : 0, 0xFF, ploc);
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
        r->status = card_reset() || card_setup() ? DRV_ERR_IO : DRV_OK;
        break;
    default:
        sl_strategy(r);
    }
}
