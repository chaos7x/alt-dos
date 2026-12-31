/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.2 - NE2000.SYS: Novell NE1000/NE2000 und Nachbauten (DP8390)
 *
 * ISA: NE1000 (8 Bit), NE2000 (16 Bit), RTL8019AS (ISA-PnP, die Ressourcen
 * vergibt pnp.c), PCI: RTL8029, Winbond W89C940 u. a. (ne2k_pci).
 *
 * Seit 6.8 nur noch die Huelle: Suche, IRQ, Anmeldung. Die Karte selbst
 * kennt chip/ne2000.h (docs/TREIBERKERN.md). Beide Dateien sind auf main
 * und 5.x gleich, also nur 286-Befehle. Daten gehen im IRQ direkt in den
 * Platz, den der Stapel ueber DH_NETRX vergibt.
 *
 * Suche (erst lesen): /P:300 /I:3 legen Port und IRQ fest (mit /P auch
 * Karten ohne Kennung "WW", z. B. PC-Cards hinter PCMCIA.SYS); sonst PCI,
 * dann 300h, 280h, 320h, 340h, 360h, 240h. Ein Port gilt erst, wenn das
 * Befehlsregister wie ein DP8390 aussieht, der Zaehler beim Lesen 0 wird
 * und das Adress-PROM die Kennung "WW" traegt. Ohne /I sucht der Treiber
 * den IRQ, indem die Karte einen Interrupt ausloest (IRR der PICs).
 * /NOIRQ: Abfragebetrieb (Empfang beim Senden und aus dem Nachlauf).
 */
#include "drvlib.h"
#define NET_WATCH "NE2000"
#include "netlib.h"
#include "drvinfo.h"

#include "chip/ne2000.h"

static struct ne card = { 0, 0, 0, { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF } };
static unsigned irq, irq_on;
static unsigned n_loc = 0xFFFF;         /* PCI-Ort (NE2000-PCI), DRV_INFO  */
static int ifc = -1;
static struct net_reg reg;
static struct net_pkt rp;
static struct net_stats st;
static char line[100];
static const char *kind = "NE2000";

#ifdef DRV_SUSPEND                      /* 5.x kennt keinen Schlaf         */
#define CAPS    DRVF_SUSPEND
#else
#define CAPS    0
#endif

#ifdef IRQ_SHARE                        /* PCI teilt; 5.x kann es nicht    */
#define IRQ_PCI IRQ_SHARE
#else
#define IRQ_PCI 0
#endif

unsigned irq_save(void);
#pragma aux irq_save = "pushf" "pop ax" "cli" __value [__ax];
void irq_rest(unsigned f);
#pragma aux irq_rest = "push ax" "popf" __parm [__ax];

static void mute(void)                  /* Karte fuer uns, IRQ wartet      */
{
    unsigned f = irq_save();
    ne_mute(&card);
    irq_rest(f);
}

static void card_irq(unsigned n)
{
    (void)n;
    if (!ne_irq(&card))
        return;
    while (ne_rx(&card)) {
        rp.ifc = ifc;
        rp.len = card.len;
        if (devhlp(DH_NETRX, 0, (unsigned)&rp, 0) == 0) {
            ne_copy(&card, MK_FP(rp.sel, rp.off));
            devhlp(DH_NETRXDONE, 0, (unsigned)&rp, 0);
        } else
            st.rx_drop++;
        ne_rxdone(&card);
    }
    ne_unmask(&card, 0);
}

static unsigned card_send(void __far *v)
{
    struct net_pkt __far *p = v;
    unsigned rc = NS_FULL;

    if (p->len > 1514)
        return NS_ERR;
    if (!irq_on)
        card_irq(0);                    /* ohne IRQ: hier nachsehen        */
    mute();
    if (ne_txfree(&card)) {
        ne_send(&card, MK_FP(p->sel, p->off), p->len);
        rc = NS_OK;
    }
    if (tx_stuck(rc != NS_OK))
        ne_start(&card);
    ne_unmask(&card, 0);
    return rc;
}

static unsigned card_ctl(void __far *v)
{
    struct net_ctl __far *c = v;
    switch (c->cmd) {
    case NC_LINK:
        c->result = ne_link(&card);
        return 0;
    case NC_MCAST:
    case NC_PROMISC:
        mute();
        if (c->cmd == NC_MCAST)
            hw_mcfilter(card.mar, MK_FP(c->sel, c->off), c->len);
        else
            card.promisc = c->arg ? 1 : 0;
        ne_mode(&card);
        ne_unmask(&card, 0);
        return 0;
    case NC_POLL:
        if (!irq_on)
            card_irq(0);
        return 0;
    case NC_STATS:
        if (!irq_on)
            card_irq(0);
        mute();
        ne_count(&card);
        ne_unmask(&card, 0);
        st.rx_ok = card.rx_ok - st.rx_drop;
        st.tx_ok = card.tx_ok;
        st.rx_err = card.rx_err;
        st.tx_err = card.tx_err;
        fmove(MK_FP(c->sel, c->off), (void __far *)&st, sizeof(st));
        return 0;
    }
    return 1;
}

/* ---- Suche ----------------------------------------------------------- */
/* Karte am Port b? 0 = nein, 1 = ja, 2 = ohne Kennung "WW" im PROM */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static unsigned probe(unsigned b)
{
    unsigned k;
    card.io = b;
    if (!ne_look(&card) || claim(RES_IO, b, 0x20) || !ne_probe(&card))
        return 0;                       /* oder gehoert einem anderen      */
    ne_reset(&card);
    for (k = 0; k < 30000 && !ne_ready(&card); k++)
        ;
    return ne_prom(&card) ? 1 : 2;
}
#pragma code_seg("_TEXT", "CODE")

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static unsigned irr_now(void)
{
    outp(0x20, 0x0A);
    outp(0xA0, 0x0A);
    return inp(0x20) | ((unsigned)inp(0xA0) << 8);
}
#pragma code_seg("_TEXT", "CODE")

/* Karte einen Interrupt ausloesen lassen (Remote-DMA mit 0 Bytes, wie Linux) */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static unsigned find_irq(void)
{
    static const unsigned char cand[] = { 3, 5, 9, 10, 11, 12, 15, 7, 4 };
    unsigned off, on = 0, i, k, n = 0, found = 0;
    cli();
    off = irr_now();
    for (i = 0; i < 200; i++)
        off |= irr_now();
    ne_ring(&card);
    for (i = 0; i < 20000; i++) {
        on = irr_now() & ~off & ~0x0107u;       /* Takt, Tastatur, Kaskade */
        if (on)
            break;
    }
    ne_stop(&card);
    sti();
    for (k = 0; k < sizeof(cand); k++)
        if (on & (1u << cand[k])) {
            found = cand[k];
            n++;
        }
    return n == 1 ? found : 0;
}
#pragma code_seg("_TEXT", "CODE")

static const unsigned pci_ids[][2] = {
    { 0x10EC, 0x8029 }, { 0x1050, 0x0940 }, { 0x1050, 0x5A5A },
    { 0x11F6, 0x1401 }, { 0x8E2E, 0x3000 }, { 0x4A14, 0x5000 },
    { 0x1106, 0x0926 }, { 0x10BD, 0x0E34 }, { 0x12C3, 0x0058 }
};

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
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
#pragma code_seg("_TEXT", "CODE")

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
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
#pragma code_seg("_TEXT", "CODE")

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    static const unsigned isa[] = { 0x300, 0x280, 0x320, 0x340, 0x360, 0x240 };
    struct drv_req __far *r = REQ;
    const char __far *a;
    unsigned i, k, ploc = 0xFFFF, want_irq = 0, found = 0, pci = 0;
    unsigned long v;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if ((a = opt(r->args, "/I:")) != 0)
        for (; *a >= '0' && *a <= '9'; a++)
            want_irq = want_irq * 10 + (*a - '0');
    if (want_irq == 2)
        want_irq = 9;
    if ((a = opt(r->args, "/P:")) != 0) {
        k = hexval(a);
        /* von Hand gewaehlter Port: auch ohne Kennung "WW" (PC-Card-
           Nachbauten, PCMCIA.SYS), wenn die Adresse wie eine MAC aussieht */
        found = probe(k);
        if (found == 2) {
            for (found = i = 0; i < 6 && !(card.mac[0] & 1); i++)
                if (card.mac[i])
                    found = 1;
            if (found)
                kind = "NE2000 ohne PROM-Kennung";
        }
    } else {
        for (i = 0; i < sizeof(pci_ids) / sizeof(pci_ids[0]) && !found; i++)
            if ((ploc = pci_find(pci_ids[i][0], pci_ids[i][1], 0)) != 0xFFFF &&
                ploc != 0 && ((v = pci_rd(ploc, 0x10)) & 1)) {
                k = (unsigned)v & 0xFFFC;
                v = pci_rd(ploc, 0x04);
                pci_wr(ploc, 0x04, (unsigned)v | 0x0001, 2);    /* I/O an */
                if (probe(k) == 1) {
                    found = 1;
                    pci = 1;
                    n_loc = ploc;
                    want_irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
                    kind = "NE2000-PCI";
                }
            }
        for (i = 0; i < sizeof(isa) / sizeof(isa[0]) && !found; i++)
            found = probe(isa[i]) == 1;
    }
    if (!found) {
        dputs("  NE2000.SYS: keine NE1000/NE2000-kompatible Karte gefunden\n");
        return;
    }
    if (!card.w16 && !pci)
        kind = "NE1000";
    for (i = 0; i < 6; i++)
        reg.mac[i] = card.mac[i];

    k = 0;                              /* IRQ: 0 ok, 1 belegt, 2 /NOIRQ, 3 keiner */
    if (has_opt(r->args, "/NOIRQ"))
        k = 2;
    else {
        irq = want_irq ? want_irq : find_irq();
        if (!irq || irq > 15)
            k = 3;
        else if (set_irq(pci ? irq | IRQ_PCI : irq, card_irq))
            k = 1;
    }
    irq_on = k == 0;
    if (has_opt(r->args, "/PROMISC"))
        card.promisc = 1;
    card.poll = !irq_on;
    ne_start(&card);
    ne_unmask(&card, 0);

    reg.version = 1;
    reg.size = sizeof(reg);
    reg.mtu = 1500;
    reg.features = NF_MCAST;
    reg.send_off = fent(0, card_send);
    reg.ctl_off = fent(1, card_ctl);
    scat(reg.name, card.w16 ? "NE2000" : "NE1000");
    reg.irq = irq_on ? irq : 0;
    reg.io = card.io;
    ifc = (int)devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc < 0 || ifc >= NNETIF) {
        ne_stop(&card);
        if (irq_on)
            unset_irq(irq);
        dputs("  NE2000.SYS: kein Platz f\x81r eine weitere Netzwerkkarte (oder Kernel ohne Netz)\n");
        return;
    }

    p = scat(line, "  ");
    p = scat(p, kind);
    p = scat(p, " an ");
    p = hex(p, card.io, card.io > 0xFFF ? 4 : 3);
    p = scat(p, "h, IRQ ");
    if (k < 2)
        p = udec(p, irq);
    if (k)
        p = scat(p, k == 1 ? " belegt" : k == 2 ? "nicht benutzt" : "nicht gefunden (/I:n)");
    p = scat(p, ", ");
    p = scat(p, card.w16 ? "16" : "8");
    p = scat(p, " Bit, MAC ");
    for (i = 0; i < 6; i++) {
        p = hex(p, reg.mac[i], 2);
        if (i < 5)
            *p++ = ':';
    }
    p = scat(p, ", Karte ");
    *p++ = (char)('0' + ifc);
    scat(p, "\n");
    dputs(line);
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        NET_INFO(r, n_loc != 0xFFFF ? DRVB_PCI : DRVB_ISA, CAPS, n_loc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
#ifdef DRV_SUSPEND
    case DRV_SUSPEND:                   /* APM: Schlaf (6.6)               */
#endif
    case DRV_DEINIT:                    /* DEVLOAD /U: Karte anhalten      */
        ne_stop(&card);
        r->status = DRV_OK;
        break;
#ifdef DRV_SUSPEND
    case DRV_RESUME:                    /* wie beim Start; ein Sendeauftrag */
        ne_start(&card);                /* von vorher ist verloren         */
        ne_unmask(&card, 0);
        r->status = DRV_OK;
        break;
#endif
    default:
        r->status = DRV_ERR_CMD;
    }
}
