/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - gemeinsame Huelle der Netzkarten ohne Busmaster: der Rechner
 * holt und bringt jeden Rahmen selbst (NE2000, WD8003, 3C503, 3C509).
 * Kartenkerne nach dem Muster von chip/ne2000.h; Karten mit Ringen: nethull.h.
 * Nur 286-Befehle, laeuft auch auf 5.x. Ein Treiber legt fest:
 *
 *   NET_WATCH            Name, auch der Datei ("WD8003")
 *   HULL_CARD, X(f)      Typ der Karte, Name der Funktion f im Kern
 *   static int card_find(req)       ITEXT: suchen und einrichten bis vor
 *                        X(start); setzt card.io, card.mac, kind -> 0 ok,
 *                        sonst ist der Fehler gemeldet
 * und nach Bedarf vor dem Einbinden:
 *   HULL_HOOK(w)         statt hull_hook: IRQ waehlen und uebernehmen, w = /I:
 *   HULL_RING(), HULL_RINGOFF()     Interrupt zur Probe an und aus
 *   HULL_MCAST(v)        statt des Filters mar[]; dazu HULL_FEAT
 *   HULL_TXFREE(n)       Sendeplatz fuer n Byte?
 *   HULL_OFF()           nach X(stop), wenn der Treiber geht
 *   HULL_BANNER(p)       Zusatz in der Startmeldung vor der MAC
 *   HULL_WAKES, HULL_WAKE()         Karte (HULL_WAKES zur Laufzeit wahr)
 *                        nach dem APM-Schlaf vor X(start) einschalten
 *   HULL_SLEEP           X(start) genuegt nach dem APM-Schlaf
 */
#ifndef NETHULLP_H
#define NETHULLP_H
#include "drvlib.h"
#include "netlib.h"
#include "drvinfo.h"

#define MSG(t)  dputs("  " NET_WATCH ".SYS: " t)

#ifndef HULL_FEAT
#define HULL_MAR
#define HULL_FEAT       NF_MCAST
#define HULL_MCAST(v)   hw_mcfilter(card.mar, MK_FP((v)->sel, (v)->off), (v)->len)
#endif
#ifndef HULL_TXFREE
#define HULL_TXFREE(n)  X(txfree)(&card)
#endif
#ifndef HULL_RING
#define HULL_RING()     X(ring)(&card)
#define HULL_RINGOFF()  X(stop)(&card)
#endif

#ifndef HULL_WAKES
#define HULL_WAKES      1
#define HULL_WAKE()
#elif !defined(HULL_SLEEP)
#define HULL_SLEEP
#endif
#if defined(HULL_SLEEP) && defined(DRV_SUSPEND)     /* 5.x: kein Schlaf   */
#define HULL_CAPS       DRVF_SUSPEND
#else
#define HULL_CAPS       0
#endif
#ifdef IRQ_SHARE                        /* PCI teilt; 5.x kann es nicht    */
#define HULL_SHARE      (ploc != 0xFFFF ? IRQ_SHARE : 0)
#else
#define HULL_SHARE      0
#endif

static HULL_CARD card;
static unsigned irq, irq_on, ploc = 0xFFFF;
static int ifc = -1;
static struct net_reg reg;
static struct net_pkt rp;               /* DS, nicht Stapel (SS != DS)     */
static struct net_stats st;
static char line[160];
static const char *kind = NET_WATCH;

static unsigned irq_off(void);
#pragma aux irq_off = "pushf" "pop ax" "cli" __value [__ax];
static void irq_restore(unsigned f);
#pragma aux irq_restore = "push ax" "popf" __parm [__ax];

static void mute(void)                  /* Karte fuer uns, IRQ wartet      */
{
    unsigned f = irq_off();
    X(mute)(&card);
    irq_restore(f);
}

static void card_irq(unsigned n)
{
    (void)n;
    if (!X(irq)(&card))
        return;
    while (X(rx)(&card)) {
        rp.ifc = ifc;
        rp.len = card.len;
        if (devhlp(DH_NETRX, 0, (unsigned)&rp, 0) == 0) {
            X(copy)(&card, MK_FP(rp.sel, rp.off));
            devhlp(DH_NETRXDONE, 0, (unsigned)&rp, 0);
        } else
            st.rx_drop++;
        X(rxdone)(&card);
    }
    X(unmask)(&card, 0);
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
    if (HULL_TXFREE(p->len)) {
        X(send)(&card, MK_FP(p->sel, p->off), p->len);
        rc = NS_OK;
    }
    if (tx_stuck(rc != NS_OK))
        X(start)(&card);
    X(unmask)(&card, 0);
    return rc;
}

static unsigned card_ctl(void __far *v)
{
    struct net_ctl __far *c = v;
    switch (c->cmd) {
    case NC_LINK:
        mute();
        c->result = X(link)(&card);
        X(unmask)(&card, 0);
        return 0;
    case NC_MCAST:
    case NC_PROMISC:
        mute();
        if (c->cmd == NC_MCAST)
            HULL_MCAST(c);
        else
            card.promisc = c->arg ? 1 : 0;
        X(mode)(&card);
        X(unmask)(&card, 0);
        return 0;
    case NC_POLL:
        if (!irq_on)
            card_irq(0);
        return 0;
    case NC_STATS:
        if (!irq_on)
            card_irq(0);
        mute();
        X(count)(&card);
        X(unmask)(&card, 0);
        st.rx_ok = card.rx_ok - st.rx_drop;
        st.tx_ok = card.tx_ok;
        st.rx_err = card.rx_err;
        st.tx_err = card.tx_err;
#ifdef HULL_COLL
        st.tx_coll = card.tx_coll;
#endif
        fmove(MK_FP(c->sel, c->off), (void __far *)&st, sizeof(st));
        return 0;
    }
    return 1;
}

/* ---- Suche ------------------------------------------------------------ */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int card_find(struct drv_req __far *r);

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

static unsigned irr_now(void)
{
    outp(0x20, 0x0A);
    outp(0xA0, 0x0A);
    return inp(0x20) | ((unsigned)inp(0xA0) << 8);
}

/* Karte einen Interrupt ausloesen lassen -> IRQ, 0 = keiner, mehrdeutig */
static unsigned find_irq(void)
{
    unsigned off, on = 0, i, n = 0, found = 0;
    cli();
    off = irr_now();
    for (i = 0; i < 200; i++)
        off |= irr_now();
    HULL_RING();
    for (i = 0; i < 20000; i++) {
        on = irr_now() & ~off & ~0x0107u;       /* Takt, Tastatur, Kaskade */
        if (on)
            break;
    }
    HULL_RINGOFF();
    sti();
    for (i = 3; i < 16; i++)
        if (on & (1u << i)) {
            found = i;
            n++;
        }
    return n == 1 ? found : 0;
}

/* IRQ n uebernehmen -> 0 ok, 1 belegt, 3 keiner */
static unsigned hull_take(unsigned n)
{
    irq = n;
    if (irq < 3 || irq > 15)
        return 3;
    return set_irq(irq | HULL_SHARE, card_irq) ? 1 : 0;
}

#ifndef HULL_HOOK
#define HULL_HOOK(w)    hull_take((w) ? (w) : find_irq())
#endif

static void init(void)
{
    struct drv_req __far *r = REQ;
    const char __far *a;
    unsigned i, k, want = 0;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if (card_find(r))
        return;
    for (i = 0; i < 6; i++)
        reg.mac[i] = card.mac[i];
#ifdef HULL_MAR
    for (i = 0; i < 8; i++)
        card.mar[i] = 0xFF;
#endif
    if ((a = opt(r->args, "/I:")) != 0)
        for (; *a >= '0' && *a <= '9'; a++)
            want = want * 10 + (*a - '0');
    if (want == 2)
        want = 9;
    if (ploc != 0xFFFF)
        want = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    k = has_opt(r->args, "/NOIRQ") ? 2 : HULL_HOOK(want);
    irq_on = k == 0;
    card.poll = !irq_on;
    card.promisc = has_opt(r->args, "/PROMISC") ? 1 : 0;
    X(start)(&card);
    X(unmask)(&card, 0);

    reg.version = 1;
    reg.size = sizeof(reg);
    reg.mtu = 1500;
    reg.features = HULL_FEAT;
    reg.send_off = fent(0, card_send);
    reg.ctl_off = fent(1, card_ctl);
    for (i = 0; i < 11 && kind[i] > '-'; i++)
        reg.name[i] = kind[i];
    reg.irq = irq_on ? irq : 0;
    reg.io = card.io;
    ifc = (int)devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc < 0 || ifc >= NNETIF) {
        X(stop)(&card);
#ifdef HULL_OFF
        HULL_OFF();
#endif
        if (irq_on)
            unset_irq(irq);
        MSG("kein Platz f\x81r eine weitere Netzwerkkarte (oder Kernel ohne Netz)\n");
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
#ifdef HULL_BANNER
    p = HULL_BANNER(p);
#endif
    p = scat(p, ", MAC ");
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
        NET_INFO(r, ploc != 0xFFFF ? DRVB_PCI : DRVB_ISA, HULL_WAKES ? HULL_CAPS : 0, ploc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
#if HULL_CAPS
    case DRV_SUSPEND:                   /* APM: Schlaf (6.6)               */
        r->status = DRV_ERR_CMD;
        if (!(HULL_WAKES))
            break;
        X(stop)(&card);
        r->status = DRV_OK;
        break;
    case DRV_RESUME:                    /* wie beim Start; ein Sendeauftrag */
        r->status = DRV_ERR_CMD;
        if (!(HULL_WAKES))
            break;
        HULL_WAKE();
        X(start)(&card);                /* von vorher ist verloren         */
        X(unmask)(&card, 0);
        r->status = DRV_OK;
        break;
#endif
    case DRV_DEINIT:                    /* DEVLOAD /U: Karte anhalten      */
        X(stop)(&card);
#ifdef HULL_OFF
        HULL_OFF();
#endif
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}

#endif
