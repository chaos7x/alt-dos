/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AHA1740.SYS - EISA-SCSI Adaptec AHA-1740/1740A/1742A/1744 im
 * erweiterten Modus - AT-DOS 6.8, braucht einen 386 (32-Bit-Portzugriff)
 *
 * CONFIG.SYS:  DEVICE=AHA1740.SYS [/I:11] [/ID:7] [/NOIRQ]
 *
 * Die Karte sitzt in einem EISA-Steckplatz (Ports zC80h-zCFFh). Der
 * Treiber gibt ihr die Adresse eines Befehlsblocks (ECB), sie holt ihn per
 * Busmaster, fuehrt ihn aus, schreibt einen Statusblock und meldet sich mit
 * einem Interrupt; bis dahin schlaeft der Task. Trennen vom Bus und
 * synchrone Uebertragung macht die Karte selbst. Ein Auftrag zur Zeit.
 *
 * Steht die Karte im Standardmodus, ist sie eine AHA-1542 (AHA154X.SYS).
 * Ohne EISA-Einrichtung (Portregister 0) stellt der Treiber den
 * erweiterten Modus selbst ein, den IRQ nennt dann /I:n.
 *
 * Nachgelesen: Linux drivers/scsi/aha1740.c/.h, FreeBSD sys/dev/ahb
 * (Register, Reihenfolge); kein Code uebernommen.
 */
#define SL_CDBOUT
#include "scsilib.h"
#include "eisa.h"

/* ---- 32-Bit-Port (386) ------------------------------------------------- */
void outl(unsigned port, unsigned lo, unsigned hi);
#pragma aux outl = "push ebx" "shl ebx,16" "mov bx,ax" "xchg eax,ebx" \
    "out dx,eax" "xchg eax,ebx" "pop ebx" \
    __parm [__dx] [__ax] [__bx] __modify __exact [];

/* ---- Register (ab zC80h) ----------------------------------------------- */
#define EBCTRL    0x04                  /* Bit 0: Karte eingeschaltet     */
#define PORTADR   0x40
#define   P_ENH     0x80                /* erweiterter Modus              */
#define INTDEF    0x42
#define   I_SEL     0x07                /* 0-6 = IRQ 9,10,11,12,-,14,15   */
#define   I_LEVEL   0x08                /* Pegel statt Flanke             */
#define   I_EN      0x10
#define SCSIDEF   0x43                  /* Bit 0-3: eigene ID             */
#define MBOXOUT   0x50                  /* 32 Bit: Adresse des ECB        */
#define ATTN      0x54
#define   A_START   0x40                /* | Ziel                         */
#define G2CNTRL   0x55
#define   G_RESET   0x80
#define   G_IRST    0x40                /* Interrupt quittieren           */
#define   G_HRDY    0x20                /* Ereignis gelesen               */
#define G2INTST   0x56                  /* oben: was fertig ist           */
#define   E_EVENT   0xD0                /* Ereignis ohne Auftrag          */
#define G2STAT    0x57
#define   S_MBOX    0x04                /* Mailbox frei                   */
#define   S_INT     0x02
#define   S_BUSY    0x01

struct ecb {
    unsigned cmd;                       /* 1 = SCSI-Befehl                */
    unsigned fl1, fl2, rsv0;
    unsigned long data, len, status, link, rsv1, sense;
    unsigned char senselen, cdblen;
    unsigned check;
    unsigned char cdb[16];
};
#define F1_SES    0x0400                /* weniger Daten ist kein Fehler  */
#define F2_DIR    0x0200                /* Daten vom Geraet               */

static struct ecb ecb;
static unsigned char st[32];            /* Statusblock: [0] Bit 0 fertig, */
                                        /* [2] Fehler der Karte, [3] Ziel */
#define T_SELTO   0x0A                  /* keine Antwort auf die Auswahl  */

static unsigned io, irq;
static unsigned char slot, intdef, use_irq;
static volatile unsigned char irq_on, done;     /* done: G2INTST          */
#define EV_DONE 1

/* Meldung der Karte abholen (Interrupt oder Abfrage) */
static void poll(void)
{
    unsigned char s;
    if (!(inp(io + G2STAT) & S_INT))
        return;
    s = inp(io + G2INTST) & 0xF0;
    outp(io + G2CNTRL, s == E_EVENT ? G_IRST | G_HRDY : G_IRST);
    if (s != E_EVENT)
        done = s;
}

static void ah_irq(unsigned n)
{
    (void)n;
    poll();
    if (done)
        proc_run(EV_DONE);
}

/* einschalten, erweiterter Modus, ID, IRQ; 0 = Karte bereit */
static int card_reset(void)
{
    unsigned t;
    outp(io + EBCTRL, inp(io + EBCTRL) | 1);
    outp(io + PORTADR, inp(io + PORTADR) | P_ENH);
    outp(io + SCSIDEF, (unsigned char)((inp(io + SCSIDEF) & 0xF0) | host));
    outp(io + INTDEF, intdef & ~I_EN);
    outp(io + G2CNTRL, G_RESET);
    delay(2);
    outp(io + G2CNTRL, 0);
    t = ticks();
    while ((inp(io + G2STAT) & (S_BUSY | S_MBOX)) != S_MBOX)
        if ((unsigned)(ticks() - t) > 500)
            return -1;
    if (inp(io + G2STAT) & S_INT)
        outp(io + G2CNTRL, G_IRST);
    done = 0;
    outp(io + INTDEF, irq_on ? intdef | I_EN : intdef & ~I_EN);
    return 0;
}

static int run(unsigned id, unsigned cdblen, unsigned len, unsigned tmo)
{
    unsigned i, t;
    unsigned long a;

    ecb.cmd = 1;
    ecb.fl1 = SCSI_FULL(cdb[0]) ? 0 : F1_SES;   /* Sense holt req_sense()  */
    ecb.fl2 = len && !cdb_out() ? F2_DIR : 0;
    ecb.data = len ? b_phys : 0;
    ecb.len = len;
    ecb.status = lin + (unsigned)st;
    ecb.cdblen = (unsigned char)cdblen;
    for (i = 0; i < 12; i++)
        ecb.cdb[i] = i < cdblen ? cdb[i] : 0;
    for (i = 0; i < 4; i++)
        st[i] = 0;

    t = ticks();
    while ((inp(io + G2STAT) & (S_BUSY | S_MBOX)) != S_MBOX)
        if ((unsigned)(ticks() - t) > 100)
            goto hang;
    done = 0;
    a = lin + (unsigned)&ecb;
    outl(io + MBOXOUT, (unsigned)a, (unsigned)(a >> 16));
    outp(io + ATTN, (unsigned char)(A_START | id));
    for (i = 0; i < 100 && !done; i++)
        if (!irq_on)
            poll();
    while (!done) {
        if (irq_on) {
            cli();
            if (!done)
                proc_block(EV_DONE, 2); /* kehrt mit STI zurueck          */
            else
                sti();
        }
        if (!done) {
            cli();
            poll();                     /* auch falls der IRQ ausblieb    */
            sti();
        }
        if ((unsigned)(ticks() - t) > tmo && !done)
            goto hang;
    }
    if (st[2] == T_SELTO)
        return SCSI_NODEV;
    if (st[3] == 2)
        return SCSI_CHECK;
    if (st[3] && !st[2])
        return SCSI_RC(st[3]);
    return st[2] == 0 && st[3] == 0 && done <= 0x50 ? SCSI_OK : SCSI_FAIL;
hang:                                   /* setzt auch den Bus zurueck     */
    card_reset();
    delay(50);
    return SCSI_FAIL;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const unsigned char irqs[] = { 9, 10, 11, 12, 0, 14, 15, 0 };

/* erste Karte, deren Ports noch frei sind: 0 = ok, 1 keine, 2 belegt,
   3 im Standardmodus */
static int find_card(void)
{
    unsigned i, rc = 1;
    unsigned long v;
    if (!eisa_bus())
        return 1;
    for (i = 1; i < 16; i++) {
        v = eisa_id(i);                 /* ADP0000/0001/0002, ADP0400     */
        if (v > 0x04900002UL && v != 0x04900400UL || v < 0x04900000UL)
            continue;
        io = (i << 12) | 0xC80;
        if (claim(RES_IO, io, 0x80)) {
            rc = 2;
            continue;
        }
        slot = (unsigned char)i;
        if (inp(io + PORTADR) & 0x7F && !(inp(io + PORTADR) & P_ENH))
            return 3;
        return 0;
    }
    return rc;
}

/* /I:n -> Nummer fuer INTDEF, 8 = nicht angegeben oder unmoeglich */
static unsigned arg_irq(const char __far *a)
{
    unsigned k, i;
    for (; *a; a++)
        if (a[0] == '/' && (a[1] & 0xDF) == 'I' && a[2] == ':') {
            for (k = 0, a += 3; *a >= '0' && *a <= '9'; a++)
                k = k * 10 + *a - '0';
            for (i = 0; i < 8; i++)
                if (k && irqs[i] == k)
                    return i;
            break;
        }
    return 8;
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned k;
    unsigned char fresh;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    lin = r->base;
    if ((k = find_card()) != 0) {
        dputs(k == 1 ? "  AHA1740.SYS: keine AHA-174x gefunden\n" :
              k == 2 ? "  AHA1740.SYS: Ports geh\x94ren schon einem anderen Treiber\n"
                     : "  AHA1740.SYS: Karte im Standardmodus (AHA154X.SYS nehmen)\n");
        return;
    }
    fresh = !(inp(io + PORTADR) & P_ENH);
    intdef = inp(io + INTDEF) & (I_SEL | I_LEVEL);
    k = arg_irq(r->args);
    if (k < 8) {
        intdef = (unsigned char)k;
        if (eisa_level(irqs[k]))
            intdef |= I_LEVEL;
    }
    irq = fresh && k == 8 ? 0 : irqs[intdef & I_SEL];
    if (!fresh)
        host = inp(io + SCSIDEF) & 7;
    sl_hostid(r->args);
    if (card_reset()) {
        dputs("  AHA1740.SYS: Karte antwortet nicht auf den Reset\n");
        return;
    }
    p = scat(line, "  Adaptec AHA-174x, EISA ");
    p = udec(p, slot);
    p = scat(p, ", Port ");
    p = hex(p, io, 4);
    k = !irq ? 3 : has_opt(r->args, "/NOIRQ") ? 2 :
        set_irq(intdef & I_LEVEL ? irq | IRQ_SHARE : irq, ah_irq) ? 1 : 0;
    irq_on = use_irq = k == 0;
    if (irq_on)
        outp(io + INTDEF, intdef | I_EN);
    if (k == 3) {
        p = scat(p, "h, kein IRQ (/I:n), Abfragebetrieb, SCSI-ID ");
        p = udec(p, host);
        scat(p, "\n");
        dputs(line);
    } else
        sl_banner(p, irq, k);
    sl_scan(r);
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISK, DRVB_ISA,
                     (irq_on ? DRVF_IRQ : 0) | DRVF_DMA | SL_CAPS,
                     "Adaptec AHA-174x (EISA-SCSI)", io, irq_on ? irq : 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_DEINIT:
    case DRV_SUSPEND:
        irq_on = 0;                     /* Interrupt aus                  */
        card_reset();
        r->status = DRV_OK;
        break;
    case DRV_RESUME:
        irq_on = use_irq;
        r->status = card_reset() ? DRV_ERR_IO : DRV_OK;
        break;
    default:
        sl_strategy(r);
    }
}
