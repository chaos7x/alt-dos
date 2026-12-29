/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AIC6360.SYS - ISA-SCSI mit Adaptec AIC-6260/6360/6370: AHA-1510/1520/
 * 1522, AVA-1502/1505, Iomega ZIP Zoom, SCSI-Teil der Sound Blaster 16
 * SCSI-2 - AT-DOS 6.7
 *
 * CONFIG.SYS:  DEVICE=AIC6360.SYS [/P:340|140] [/I:9-12] [/ID:7] [/NOIRQ]
 *
 * Seit 6.9 auch die PC Card Adaptec APA-1450/1460, die PCMCIA.SYS vorher an
 * 340h oder 140h einblendet: sie hat keine Steckbruecken (PORTA liest FFh),
 * den IRQ zeigt ein Probe-Interrupt.
 *
 * Der Chip ist kein Busmaster: Befehl, Status und Meldungen gehen Byte
 * fuer Byte ueber SCSIDAT (der Chip quittiert selbst), die Daten ueber
 * seinen 128-Byte-FIFO mit REP INSW/OUTSW. Waehrend die Platte sucht,
 * schlaeft der Task bis zum Interrupt (/NOIRQ oder belegter IRQ:
 * Abfrage je Takt). Asynchron, ohne Trennen vom Bus, ein Auftrag zur Zeit.
 *
 * Suche an 340h und 140h: erst nur lesen (dort kann eine NE2000 oder ein
 * T130B sitzen), geschrieben wird nur, wenn alles zum Chip passt. IRQ und
 * eigene ID stehen auf PORTA (Steckbruecken der Karte).
 *
 * Nachgelesen: Adaptec AIC-6360 Datenblatt (Register) und Linux
 * drivers/scsi/aha152x.c. Nur 286-Befehle, laeuft auch auf 5.x.
 */
#include "scsilib.h"

#define SCSISEQ   0x00
#define SXFRCTL0  0x01
#define SXFRCTL1  0x02
#define SCSISIG   0x03
#define SCSIRATE  0x04
#define SCSIID    0x05
#define SCSIDAT   0x06
#define SSTAT0    0x0B
#define SSTAT1    0x0C
#define SSTAT2    0x0D
#define SSTAT4    0x0F
#define SIMODE0   0x10
#define SIMODE1   0x11
#define DMACNTRL0 0x12
#define DMACNTRL1 0x13
#define DMASTAT   0x14
#define FIFOSTAT  0x15
#define DATAPORT  0x16
#define BRSTCNTRL 0x18
#define PORTA     0x1A
#define REV       0x1C
#define STACK     0x1D                  /* 1Fh loest Selbsttests aus: nie */

#define ENSELO    0x40                  /* SCSISEQ                        */
#define ENAUTOATNO 0x08
#define SCSIRSTO  0x01
#define X_SCSIEN  0x80                  /* SXFRCTL0                       */
#define X_DMAEN   0x40
#define X_CH1     0x20
#define X_CLRCNT  0x10
#define X_SPIOEN  0x08
#define X_CLRCH1  0x02
#define ENSTIMER  0x04                  /* SXFRCTL1: Auswahlfrist 256 ms  */
#define SELDO     0x40                  /* SSTAT0                         */
#define SPIORDY   0x02
#define SELTO     0x80                  /* SSTAT1, SIMODE1                */
#define CLRATNO   0x40
#define SCSIRSTI  0x20
#define PHASEMIS  0x10
#define BUSFREE   0x08
#define SCSIPERR  0x04
#define REQINIT   0x01
#define ENSPCHK   0x20                  /* SXFRCTL1: Paritaet pruefen     */
#define SEMPTY    0x10                  /* SSTAT2: SCSI-FIFO leer         */
#define D_ENDMA   0x80                  /* DMACNTRL0                      */
#define D_8BIT    0x40
#define D_WRITE   0x08
#define D_INTEN   0x04
#define D_RSTFIFO 0x02
#define D_SWINT   0x01                  /* Interrupt von Hand             */

#define PH_DO     0x00                  /* CD IO MSG wie in SCSISIG       */
#define PH_DI     0x40
#define PH_CMD    0x80
#define PH_MO     0xA0
#define PH_ST     0xC0
#define PH_MI     0xE0

static unsigned char par = ENSPCHK, perr;
static unsigned io, irq;
static volatile unsigned char done, armed;
static unsigned char irq_on;
#define EV_DONE 1

#define IN(r)     inp(io + (r))
#define OUT(r, v) outp(io + (r), (unsigned char)(v))

static void aic_irq(unsigned n)
{
    (void)n;
    if (!armed)
        return;
    armed = 0;
    OUT(DMACNTRL0, 0);                  /* Leitung weg, run() sieht nach  */
    done = 1;
    proc_run(EV_DONE);
}

static unsigned t0, t_max;              /* Beginn und Frist des Befehls   */

/* bis SSTAT0 & m0 oder SSTAT1 & m1: erst abfragen, dann bis zum Interrupt
   schlafen (hoechstens 2 Takte, danach selbst nachsehen); -1 = Frist um */
static int wait_for(unsigned char m0, unsigned char m1)
{
    unsigned k;
    for (k = 0; k < 400; k++)
        if ((IN(SSTAT0) & m0) || (IN(SSTAT1) & m1))
            return 0;
    for (;;) {
        cli();
        if (irq_on) {
            done = 0;
            armed = 1;
            OUT(SIMODE0, m0);
            OUT(SIMODE1, m1);
            OUT(DMACNTRL0, D_INTEN);
        }
        if ((IN(SSTAT0) & m0) || (IN(SSTAT1) & m1)) {
            if (irq_on) {
                armed = 0;
                OUT(DMACNTRL0, 0);
            }
            sti();
            return 0;
        }
        proc_block(EV_DONE, irq_on ? 2 : 1);    /* kehrt mit STI zurueck  */
        if (irq_on) {
            cli();
            armed = 0;
            OUT(DMACNTRL0, 0);
            sti();
        }
        if ((unsigned)(ticks() - t0) > t_max)
            return (IN(SSTAT0) & m0) || (IN(SSTAT1) & m1) ? 0 : -1;
    }
}

static void chip_init(void)
{
    OUT(SCSISEQ, 0);
    OUT(SXFRCTL0, X_CH1 | X_CLRCNT | X_CLRCH1);
    OUT(SXFRCTL1, par);
    OUT(SCSISIG, 0);
    OUT(SCSIRATE, 0);                   /* asynchron                      */
    OUT(SIMODE0, 0);
    OUT(SIMODE1, 0);
    OUT(DMACNTRL0, D_RSTFIFO);
    OUT(DMACNTRL0, 0);
    OUT(DMACNTRL1, 0);                  /* nicht im Schlafbetrieb         */
    OUT(BRSTCNTRL, 0xF1);
    OUT(SSTAT0, 0x7D);                  /* alles loeschen (nicht SETSDONE) */
    OUT(SSTAT1, 0xEF);
    OUT(SSTAT4, 0x07);
}

static void bus_reset(void)
{
    unsigned k;
    OUT(SCSISEQ, SCSIRSTO);
    for (k = 0; k < 100; k++)           /* > 25 us                        */
        inp(0x80);
    chip_init();
    delay(50);                          /* Geraete erholen sich           */
}

/* Datenphase ueber den FIFO: left Bytes ab b_sel:o -> Rest, FFFFh = Frist */
static unsigned data(int in, unsigned o, unsigned left)
{
    unsigned n, k = 0;
    unsigned char s;

    OUT(SXFRCTL0, X_CH1 | X_CLRCNT | X_CLRCH1);
    OUT(DMACNTRL0, (in ? 0 : D_WRITE) | D_RSTFIFO);
    OUT(DMACNTRL0, D_ENDMA | (in ? 0 : D_WRITE));
    OUT(SXFRCTL0, X_SCSIEN | X_DMAEN | X_CH1);
    for (;;) {
        s = IN(SSTAT1) & (PHASEMIS | BUSFREE);  /* vor dem FIFO lesen     */
        n = IN(FIFOSTAT);
        if (in) {
            if (n > left)
                n = left + (n > left + 1 ? 2 : 1);  /* Ueberzaehliges     */
            if (n >= 2 && left >= 2) {
                n = (n > left ? left : n) >> 1;
                insw_far(io + DATAPORT, MK_FP(b_sel, o), n);
            } else if (n == 1 && (!s || !(IN(SSTAT2) & SEMPTY)))
                n = 0;                  /* das zweite Byte kommt noch     */
            else if (n) {               /* einzelnes letztes Byte         */
                OUT(DMACNTRL0, D_ENDMA | D_8BIT);
                s = IN(DATAPORT);
                OUT(DMACNTRL0, D_ENDMA);
                if (left) {
                    *(unsigned char __far *)MK_FP(b_sel, o) = s;
                    left--;
                    o++;
                }
                k = 0;
                continue;
            }
        } else {
            n = left ? 128 - n : 0;
            if (n > left)
                n = left;
            if (left == 1 && n) {
                OUT(DMACNTRL0, D_ENDMA | D_WRITE | D_8BIT);
                OUT(DATAPORT, *(unsigned char __far *)MK_FP(b_sel, o));
                left = 0;
                k = 0;
                continue;
            }
            if ((n >>= 1) != 0)
                outsw_far(io + DATAPORT, b_sel, o, n);
        }
        if (n) {
            o += n << 1;
            left -= n << 1;
            k = 0;
            continue;
        }
        if (s && (IN(SSTAT2) & SEMPTY) && (!in || !IN(FIFOSTAT)))
            break;                      /* Phase vorbei, nichts unterwegs */
        if (++k > 3000) {               /* Platte liefert langsam         */
            cli();
            proc_block(0xFFFF, 1);
            if ((unsigned)(ticks() - t0) > t_max) {
                left = 0xFFFF;
                break;
            }
            k = 2000;
        }
    }
    if (!in && left != 0xFFFF)
        left += IN(FIFOSTAT);           /* Phase endete vorzeitig         */
    OUT(SXFRCTL0, X_CH1 | X_CLRCNT | X_CLRCH1);
    OUT(DMACNTRL0, D_RSTFIFO);
    OUT(DMACNTRL0, 0);
    return left;
}

static int run(unsigned id, unsigned cdblen, unsigned len, unsigned tmo)
{
    unsigned ci = 0, left = len;
    unsigned char st = 0xFF, m = 0xFF, ph, ident = 0;

    t0 = ticks();
    t_max = tmo;
    OUT(SCSISEQ, 0);
    OUT(SCSISIG, 0);
    OUT(SXFRCTL0, X_CH1 | X_CLRCNT | X_CLRCH1);
    OUT(SSTAT0, 0x7D);
    OUT(SSTAT1, 0xEF);
    OUT(SCSIID, (host << 4) | id);
    OUT(SXFRCTL1, par | ENSTIMER);
    OUT(SCSISEQ, ENSELO | ENAUTOATNO);
    if (wait_for(SELDO, SELTO | SCSIRSTI))
        goto hang;
    if (!(IN(SSTAT0) & SELDO)) {
        OUT(SCSISEQ, 0);
        OUT(SXFRCTL1, par);
        OUT(SSTAT1, SELTO);
        return IN(SSTAT1) & SCSIRSTI ? SCSI_FAIL : SCSI_NODEV;
    }
    OUT(SXFRCTL1, par);
    OUT(SCSISEQ, 0);
    OUT(SSTAT1, SELTO | BUSFREE);       /* BUSFREE steht noch von vorher  */
    OUT(SSTAT0, SELDO);

    for (;;) {
        if (wait_for(0, REQINIT | BUSFREE | SCSIRSTI))
            goto hang;
        ph = IN(SSTAT1);
        if (ph & SCSIRSTI)
            goto hang;
        if (!(ph & REQINIT))
            return SCSI_FAIL;           /* Bus frei ohne Abschluss        */
        ph = IN(SCSISIG) & 0xE0;
        OUT(SCSISIG, ph);               /* erwartete Phase                */
        if (ph == PH_DI || ph == PH_DO) {
            if (!left)                  /* Ziel will mehr als vereinbart  */
                goto hang;
            left = data(ph == PH_DI, b_off + (len - left), left);
            if (left == 0xFFFF)
                goto hang;
            continue;
        }
        OUT(SXFRCTL0, X_CH1 | X_SPIOEN);
        if (!(IN(SSTAT0) & SPIORDY)) {  /* REQINIT vom vorigen Byte       */
            if ((unsigned)(ticks() - t0) > t_max)
                goto hang;
            continue;
        }
        switch (ph) {
        case PH_MO:
            OUT(SSTAT1, CLRATNO);       /* letztes (einziges) Byte        */
            OUT(SCSIDAT, ident ? 0x08 : 0x80);  /* IDENTIFY, dann NOP     */
            ident = 1;
            break;
        case PH_CMD:
            if (ci >= cdblen)
                goto hang;
            OUT(SCSIDAT, cdb[ci++]);
            break;
        case PH_ST:
            st = IN(SCSIDAT);
            break;
        case PH_MI:
            m = IN(SCSIDAT);
            if (m == 0) {               /* COMMAND COMPLETE               */
                perr = IN(SSTAT1) & SCSIPERR;   /* Paritaet, /NOPAR: nie  */
                if (wait_for(0, BUSFREE | SCSIRSTI))
                    goto hang;
                OUT(SXFRCTL0, X_CH1);
                OUT(SCSISIG, 0);
                return perr || (st == 0 && left && SCSI_FULL(cdb[0])) ? SCSI_FAIL : SCSI_RC(st);
            }
            break;                      /* andere uebergehen              */
        default:
            goto hang;
        }
    }
hang:
    bus_reset();
    return SCSI_FAIL;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const unsigned ports[] = { 0x340, 0x140 };

/* Sitzt an b ein AIC-6x60? Zuerst nur Register lesen, die nichts ausloesen:
   Host-FIFO leer, SCSI-FIFO ohne Offset, Revision (zuletzt: bei einer
   NE2000 liegt dort der Reset-Port). Passt das, die Ports anmelden - eine
   Anmeldung laesst sich nicht einzeln zuruecknehmen, daher nicht frueher -
   und den 16-Byte-Stapel des Chips beschreiben und zuruecklesen */
static int looks_like(unsigned b)
{
    unsigned k;
    if ((inp(b + DMASTAT) & 0x1C) != 0x08 || inp(b + FIFOSTAT) != 0)
        return 0;
    if ((inp(b + SIMODE0) & 0x80) || (inp(b + SXFRCTL1) & 0x01))
        return 0;                       /* gibt es im Chip nicht          */
    if ((inp(b + SSTAT2) & 0xE0) != 0 || (inp(b + REV) & 0xF8) != 0)
        return 0;
    if (claim(RES_IO, b, 32) == 1)
        return 0;                       /* gehoert schon jemandem         */
    outp(b + DMACNTRL1, 0);
    for (k = 0; k < 16; k++)
        outp(b + STACK, (unsigned char)(k * 13 + 0x35));
    outp(b + DMACNTRL1, 0);
    for (k = 0; k < 16; k++)
        if (inp(b + STACK) != (unsigned char)(k * 13 + 0x35))
            return 0;
    return 1;
}

static unsigned irr_now(void)
{
    outp(0x20, 0x0A);
    outp(0xA0, 0x0A);
    return inp(0x20) | ((unsigned)inp(0xA0) << 8);
}

/* PC Card: welcher IRQ kommt an? 0 = keiner oder mehrdeutig */
static unsigned probe_irq(void)
{
    unsigned off, on = 0, i, f = 0;
    cli();
    off = irr_now();
    for (i = 0; i < 200; i++)
        off |= irr_now();
    OUT(DMACNTRL0, D_INTEN | D_SWINT);
    for (i = 0; i < 20000 && !on; i++)
        on = irr_now() & ~off & ~0x0107u;       /* Takt, Tastatur, Kaskade */
    OUT(DMACNTRL0, 0);
    sti();
    for (i = 3; i < 16; i++)
        if (on == 1u << i)
            f = i;
    return f;
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    const char __far *a = r->args;
    unsigned i, k, only = 0;
    unsigned char pa;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    lin = r->base;
    if (has_opt(a, "/P:340")) only = 0x340;
    else if (has_opt(a, "/P:140")) only = 0x140;
    io = 0;
    for (i = 0; i < 2 && !io; i++) {
        if (only && only != ports[i])
            continue;
        if (looks_like(ports[i]))
            io = ports[i];
    }
    if (!io)
        return;
    pa = IN(PORTA);
    host = pa & 7;
    irq = 9 + ((pa >> 3) & 3);
    if (has_opt(a, "/I:9")) irq = 9;
    else if (has_opt(a, "/I:10")) irq = 10;
    else if (has_opt(a, "/I:11")) irq = 11;
    else if (has_opt(a, "/I:12")) irq = 12;
    sl_hostid(a);
    bus_reset();
    if (pa == 0xFF && !has_opt(a, "/I:") && (k = probe_irq()) != 0)
        irq = k;

    p = scat(line, "  Adaptec AIC-6360 an Port ");
    p = hex(p, io, 3);
    if (has_opt(a, "/NOPAR"))
        par = 0;
    k = has_opt(a, "/NOIRQ") ? 2 : set_irq(irq, aic_irq) ? 1 : 0;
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
        drv_info_put(r, DRVC_DISK, DRVB_ISA, (irq_on ? DRVF_IRQ : 0) | SL_CAPS,
                     "Adaptec AIC-6360 (SCSI)", io, irq_on ? irq : 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U                     */
    case DRV_SUSPEND:
        chip_init();
        r->status = DRV_OK;
        break;
    case DRV_RESUME:
        bus_reset();
        r->status = DRV_OK;
        break;
    default:
        sl_strategy(r);
    }
}
