/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.2 - PCNET.SYS: AMD PCnet-PCI (Am79C970/970A/971/972/973/975,
 * PCI 1022h:2000h) - Karte von VMware ("vlance"), VirtualBox, QEMU
 * ("pcnet") und 86Box ("pcnetpci", "pcnetfast" ...).
 *
 * Mit -DISA (6.6, 09.12.2026) entsteht aus derselben Quelle PCNETISA.SYS
 * (Setup-Diskette 4, Diskette 1 ist voll): PCnet-ISA (Am79C960), PCnet-
 * ISA+ (Am79C961), PCnet-ISA II (Am79C961A) und PCnet-32 (Am79C965, VLB).
 * Suche nur lesend an 300h, 320h, 340h, 360h, dann 200h-3E0h (PnP)
 * (Kennung "WW" im Adress-PROM, Bytes 14/15), erst danach Reset und CSR0.
 * Die ISA-Chips sind Busmaster ueber einen DMA-Kanal im Kaskadenbetrieb.
 * IRQ/DMA: Am79C961/961A melden sie in ISACSR8 (PnP, vom Kernel vergeben),
 * sonst probiert der Treiber die Kanaele 5, 3, 6, 7 - der richtige laesst die
 * Initialisierung durchlaufen (IDON) - und liest den IRQ aus dem IRR der PICs.
 *
 * Seit 6.9 nur noch, was diese Karte von anderen unterscheidet: die Huelle
 * steht in nethull.h, die Karte selbst kennt chip/pcnet.h
 * (docs/TREIBERKERN.md).
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC;
 * PCNETISA.SYS dazu /P:300 (Port), /I:n (IRQ), /D:n (DMA-Kanal).
 */
#define HW_ITEXT
#ifndef ISA
#pragma disable_message(201, 303)       /* Stil 0 faellt weg               */
#define PCN_ST0(c)  0
#endif
#include "chip/pcnet.h"
#include "chip/isadma.h"

#define HULL_NAME   "PCNET"
#define HULL_CARD   struct pcn
#define X(f)        pcn_##f
#define HULL_START  card_go
#define HULL_MODE   card_go
#define HULL_NOLINK
static unsigned char card_go(void);
#ifdef ISA
#define NET_WATCH   "PCNETISA"
#define HULL_FIND   isa_find
#define HULL_OFF    dma_off
#define HULL_DMA    dma
static unsigned dma = 0xFFFF;           /* Kaskadenkanal                   */
static void dma_off(void);
#include "drvlib.h"
static int isa_find(struct drv_req __far *r);
#else
#define NET_WATCH   "PCNET"
#define HULL_VENDOR 0x1022
#define HULL_IO     0x20
#define HULL_NONE   "keine AMD PCnet-PCI gefunden\n"
static const unsigned hull_ids[] = { 0x2000, 0 };
#endif
#include "nethull.h"

static unsigned char card_up(void)
{
    pcn_reset(&card);
    pause(1);
    if (!pcn_ready(&card))
        return 1;
    pcn_setup(&card);
    return 0;
}

/* Initialisierungsblock lesen lassen -> 1 = fertig. Laeuft auch unter CLI */
static unsigned try_init(unsigned intr)
{
    unsigned i;
    pcn_init(&card, (uint8_t)intr);
    for (i = 0; i < 64000u; i++)
        if (pcn_idon(&card))
            return 1;
    pcn_stop(&card);
    return 0;
}

static unsigned char card_go(void)
{
    unsigned char on = card.ien;        /* neuer Filter mitten im Betrieb */
    if (!try_init(0))
        return 1;
    pcn_start(&card);
    if (on)
        pcn_unmask(&card, 0);
    return 0;
}

#ifdef ISA
static void dma_off(void)
{
    if (dma != 0xFFFF)
        isadma_casc((uint8_t)dma, 0);
}
#endif

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
#ifdef ISA
static unsigned want_dma = 0xFFFF, want_irq;

static unsigned hexval(const char __far *a)
{
    unsigned v = 0, d;
    for (;; a++) {
        d = *a >= '0' && *a <= '9' ? *a - '0' : (*a | 32) >= 'a' && (*a | 32) <= 'f' ?
            (*a | 32) - 'a' + 10 : 16;
        if (d == 16)
            return v;
        v = v << 4 | d;
    }
}

static const char __far *opt(const char __far *a, const char *k)
{
    int i;
    for (; *a; a++) {
        for (i = 0; k[i] && (a[i] & 0xDF) == (k[i] & 0xDF); i++)
            ;
        if (!k[i])
            return a + i;
    }
    return 0;
}

static unsigned decval(const char __far *a)
{
    unsigned v = 0;
    for (; *a >= '0' && *a <= '9'; a++)
        v = v * 10 + (*a - '0');
    return v;
}

/* nur lesend: erst die vier Jumper-Adressen, dann der PnP-Bereich 200h-3E0h
   (ISA+/II, Basis vom Kernel vergeben) */
static int isa_find(struct drv_req __far *r)
{
    static const unsigned ports[] = { 0x300, 0x320, 0x340, 0x360 };
    const char __far *a;
    unsigned i, k, want_io = 0;
    if ((a = opt(r->args, "/P:")) != 0)
        want_io = hexval(a) & 0x3E0;
    if ((a = opt(r->args, "/I:")) != 0)
        want_irq = decval(a) == 2 ? 9 : decval(a);
    if ((a = opt(r->args, "/D:")) != 0)
        want_dma = decval(a) & 7;
    for (i = 0; i < 20; i++) {
        k = want_io ? want_io : i < 4 ? ports[i] : 0x200 + (i - 4) * 0x20;
        card.io = k;
        if ((i < 12 || i >= 16) && pcn_isa(&card) && !claim(RES_IO, k, 0x20))
            return 0;                   /* 300h-360h schon gefragt        */
        if (want_io)
            break;
    }
    MSG("keine AMD PCnet-ISA gefunden\n");
    return -1;
}

static unsigned irr_now(void)
{
    outp(0x20, 0x0A);
    outp(0xA0, 0x0A);
    return inp(0x20) | ((unsigned)inp(0xA0) << 8);
}

/* Initialisierung mit Interrupt: IDON zieht die Leitung, IRR zeigt sie */
static unsigned irq_seen;               /* gemeldeter IRQ                  */

static unsigned init_irq(void)
{
    unsigned off, on, i, n = 0, ok;
    cli();
    off = irr_now();
    for (i = 0; i < 200; i++)
        off |= irr_now();
    ok = try_init(1);
    on = 0;
    if (ok)
        for (i = 0; i < 2000 && !on; i++)
            on = irr_now() & ~off & ~0x0107u;  /* Takt, Tastatur, Kaskade */
    pcn_stop(&card);                    /* Leitung wieder los              */
    sti();
    irq_seen = 0;
    for (i = 3; i < 16; i++)
        if (on & (1u << i)) {
            irq_seen = i;
            n++;
        }
    if (n != 1)
        irq_seen = 0;
    return ok;
}

static int isa_lines(unsigned chip)     /* DMA-Kanal und IRQ -> 0 ok      */
{
    static const unsigned char dmas[] = { 5, 3, 6, 7 };
    unsigned i, k = 0, ok = 0, ch;

    if (chip == 0x2260 || chip == 0x2261) {     /* ISA+/II: ISACSR8       */
        k = pcn_isacfg(&card);
        if (want_dma == 0xFFFF && (k & 7) != 4 && (k & 7) != 0)
            want_dma = k & 7;
        k = (k >> 4) & 15;
        if (k < 3)
            k = 0;
    }
    if (chip == 0x2430)                 /* VLB: Busmaster ohne DMA-Kanal   */
        ok = init_irq();
    else
        for (i = 0; i < 4 && !ok; i++) {
            ch = want_dma != 0xFFFF ? want_dma : dmas[i];
            if (!claim(RES_DMA, ch, 1)) {
                isadma_casc((uint8_t)ch, 1);
                ok = init_irq();
                if (ok)
                    dma = ch;
                else
                    isadma_casc((uint8_t)ch, 0);
            }
            if (want_dma != 0xFFFF)
                break;
        }
    if (!ok) {
        MSG("PCnet-ISA gefunden, Initialisierung l\x84uft "
            "auf keinem DMA-Kanal durch (/D:n)\n");
        return -1;
    }
    irq = want_irq ? want_irq : k ? k : irq_seen;
    return 0;
}
#endif

static const char *card_first(struct drv_req __far *r)
{
    unsigned i, n;
    (void)r;
    pcn_reset(&card);
    pause(1);
    if (!pcn_ready(&card)) {            /* erst lesen: passt es?           */
        MSG("Karte antwortet nicht wie eine PCnet\n");
        return 0;
    }
    n = pcn_chip(&card);
#ifdef ISA
    if (n != 0x0003 && n != 0x2260 && n != 0x2261 && n != 0x2430) {
        MSG("unbekannter ISA-Chip\n");
        return 0;
    }
    card.st0 = n != 0x2430;             /* PCnet-32 kann Stil 2 wie PCI    */
#endif
    for (i = 0; i < 6; i++)
        card.mac[i] = reg.mac[i] = pcn_mac(&card, i);
    for (i = 0; i < 8; i++)
        card.mar[i] = 0xFF;             /* alle Mehrfachadressen           */
    pcn_setup(&card);
#ifdef ISA
    if (isa_lines(n))
        return 0;
    return n == 0x0003 ? "Am79C960 PCnet-ISA" : n == 0x2260 ? "Am79C961 PCnet-ISA+" :
           n == 0x2261 ? "Am79C961A PCnet-ISA II" : "Am79C965 PCnet-32";
#else
    return n == 0x2420 ? "Am79C970" : n == 0x2621 ? "Am79C970A" : n == 0x2623 ? "Am79C971" :
           n == 0x2624 ? "Am79C972" : n == 0x2625 ? "Am79C973" : n == 0x2627 ? "Am79C975" :
           "PCnet";
#endif
}
#pragma code_seg("_TEXT", "CODE")
