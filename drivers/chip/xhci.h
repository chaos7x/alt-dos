/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern xHCI: USB 3 und auf neueren Rechnern und in VMs alles
 * andere auch, fuer 6.x und 7.x. Aufruf: usb.h, Regeln: hw.h,
 * docs/TREIBERKERN.md.
 *
 * Nach der xHCI-Spezifikation 1.2, uebernommen aus dem Treiber der 7.x. Eine
 * Seite fuer den Controller (Geraetetabelle, Befehls- und Ereignisring), dazu
 * je Geraet ein Stueck von XHCI_DEVSZ Byte: Zustand, wie ihn der Controller
 * fuehrt, und die Ringe seiner Endpunkte. Ein Endpunkt wird eingerichtet, wenn
 * der erste Auftrag fuer ihn kommt.
 *
 * Anders als bei UHCI, OHCI und EHCI vergibt der Controller die Adressen
 * selbst und will wissen, wo ein Geraet steckt. Daher gibt es zusaetzlich
 *   c->o ausfuellen, xhci_open(c)      Geraet am Anschluss ist zurueckgesetzt
 *   xhci_hub(c, addr, n, ttt)          es ist ein Hub mit n Anschluessen
 *   xhci_close(c, addr)                abgezogen
 * danach immer: solange xhci_step(c) 0 liefert, ein bisschen warten; 1 =
 * fertig (nach open: Adresse in c->res), 2 = ging nicht. SET_ADDRESS schickt
 * die Huelle nicht. Die Umschaltbits fuehrt ebenfalls der Controller; der Kern
 * merkt an CLEAR_FEATURE, SET_CONFIGURATION und SET_INTERFACE, wann sie von
 * vorn beginnen.
 *
 * Alle Aufrufe mit gesperrten Interrupts (Ausnahme: Einrichten), denn auch
 * xhci_irq liest den Ereignisring. Wartet die Huelle zu lange auf xhci_go,
 * xhci_ion oder xhci_step: xhci_abort(c), dann 20 ms Zeit lassen, bis
 * xhci_still 1 liefert.
 *
 * Einrichten: r (Register ab BAR, eine Seite) setzen, xhci_init; rt und db auf
 *   die Register bei c->rtoff und c->dboff (je eine Seite genuegt); die
 *   erweiterten Faehigkeiten ab c->xcap durchgehen (xhci_xcap); xhci_stop,
 *   warten bis xhci_off (20 ms); xhci_reset, warten bis xhci_ready (1 s);
 *   m/pm (XHCI_PAGE Byte), d[1..XHCI_NDEV].m/.pm (je xhci_devsz(c) Byte, auf
 *   ihre eigene Groesse ausgerichtet) und, wenn c->nsp nicht 0 ist, psp:
 *   Adresse einer Liste aus nsp Adressen (64 Bit) genullter Seiten;
 *   xhci_start, warten bis !xhci_off, 20 ms fuer den Strom, xhci_ints.
 * Anschluss: xhci_prst(c, n, 1); fertig, wenn UXP_RESET weg ist.
 */
#ifndef CHIP_XHCI_H
#define CHIP_XHCI_H
#include "usb.h"

#define XHCI_PAGE   4096
#ifndef XHCI_NDEV
#define XHCI_NDEV   14                  /* Geraete je Controller          */
#endif
#ifndef XHCI_RING
#define XHCI_RING   12                  /* Eintraege je Endpunkt          */
#endif
#define XHCI_RING0  16                  /* ... und bei Endpunkt 0         */
#define XHCI_NEP    4                   /* Endpunkte ausser 0 zugleich    */

/* Faehigkeiten ab BAR */
#define XH_HCS1     0x04                /* Geraete FFh, Anschluesse FF000000h */
#define XH_HCS2     0x08
#define XH_HCC      0x10                /* CSZ 4, PPC 8, xECP FFFF0000h   */
#define XH_DBOFF    0x14
#define XH_RTOFF    0x18
/* ab CAPLENGTH */
#define XH_CMD      0x00
#define XH_STS      0x04
#define XH_PGSZ     0x08
#define XH_CRCR     0x18
#define XH_DCBAA    0x30
#define XH_CONFIG   0x38
#define XH_PORT     0x400               /* + 16 * n                       */
#define XC_RUN      1UL
#define XC_RESET    2UL
#define XC_INTE     4UL
#define XS_HALT     1
#define XS_EINT     8
#define XS_CNR      0x800
/* Runtime, Interrupter 0 */
#define XR_IMAN     0x20
#define XR_IMOD     0x24
#define XR_ERSTSZ   0x28
#define XR_ERSTBA   0x30
#define XR_ERDP     0x38
/* Anschluss */
#define XP_CONN     0x0001
#define XP_ENABLE   0x0002
#define XP_OVERCUR  0x0008
#define XP_RESET    0x0010
#define XP_POWER    0x0200
#define XP_KEEP     0x0E00C200UL        /* was beim Schreiben bleiben muss */
#define XP_CSC      0x00020000UL
#define XP_CHG      0x00FE0000UL
#define XP_WARM     0x80000000UL

/* Eintraege der Ringe (TRB) */
#define XT(t)       ((uint32_t)(t) << 10)
#define XT_NORMAL   1
#define XT_SETUP    2
#define XT_DATA     3
#define XT_STATUS   4
#define XT_LINK     6
#define XT_ENABLE   9
#define XT_DISABLE  10
#define XT_ADDRESS  11
#define XT_CONFIG   12
#define XT_EVAL     13
#define XT_RESETEP  14
#define XT_STOPEP   15
#define XT_SETDEQ   16
#define XT_XFER     32
#define XT_CMDDONE  33
#define XF_CYCLE    1UL                 /* bei xhci_put: noch zurueckhalten */
#define XF_ISP      0x04UL              /* melden, wenn kuerzer           */
#define XF_CHAIN    0x10UL
#define XF_IOC      0x20UL
#define XF_IDT      0x40UL
#define XF_IN       0x10000UL
#define XE_OK       1
#define XE_TRANS    4
#define XE_STALL    6
#define XE_SHORT    13
#define XE_STOPPED  26                  /* 27 ohne Angabe wie weit, 28 kurz */

/* Seite des Controllers */
#define XO_DCBAA    0x000
#define XO_ERST     0x140
#define XO_IN       0x180               /* Input Context, 33 * 64 Byte    */
#define XO_CMD      0x9C0
#define XHCI_NCMD   16
#define XO_EV       0xAC0
#define XHCI_NEV    64

struct xhci_ring {
    uint8_t  dci;                       /* 0 = frei                       */
    uint8_t  at, cyc, n;
    uint8_t  fl;                        /* XRF_*                          */
};
#define XRF_NEW     1                   /* noch nicht eingerichtet        */
#define XRF_FRESH   2                   /* wieder ab DATA0                */
#define XRF_DIRTY   4                   /* steht, wo wir nicht mehr sind  */

struct xhci_dev {
    HWMEM    m;
    uint32_t pm;
    uint8_t  used, root;
    uint16_t mps0;
    struct xhci_ring r[1 + XHCI_NEP];
};

struct xhci {
    HWREGS   r;
    HWREGS   op;
    HWREGS   rt;
    HWREGS   db;
    HWMEM    m;
    uint32_t pm, psp;
    uint32_t rtoff, dboff, xcap;        /* ab BAR; xcap 0 = keine         */
    uint16_t nsp, ctx;
    uint8_t  nport, ndev;
    uint32_t usb3;                      /* Anschluesse mit USB 3          */
    uint8_t  ev, evc;
    struct xhci_dev d[XHCI_NDEV + 1];
    /* Befehle */
    struct xhci_ring cr;
    uint32_t cmdp;                      /* der letzte                     */
    uint8_t  cbusy, ccc, cres;
    uint8_t  act;                       /* was er fuer xhci_prep tut      */
    uint8_t  op_, oslot;                /* xhci_step                      */
    /* fuer xhci_open */
    struct {
        uint8_t  speed, root;           /* UX_*, Anschluss am Controller ab 0 */
        uint8_t  hub;                   /* 0 = steckt direkt dort         */
        uint8_t  tt, ttport;            /* wie in struct usb_xfer         */
        uint16_t mps0;
        uint32_t route;                 /* Anschluesse der Hubs ab 1, je 4
                                           Bit, der erste Hub unten       */
    } o;
    uint8_t  res;
    /* laufender Auftrag */
    struct usb_xfer *x;
    uint8_t  slot, ri, run, fin, cc, first, n, t0, pos, late;
    uint8_t  dpos;                      /* Steuer: hier war Schluss       */
    uint8_t  hcc, hpos;                 /* ... bzw. beim Anhalten         */
    uint32_t left, dleft, hleft;
    uint32_t pa[XHCI_RING], end[XHCI_RING];
    uint32_t prog;
    struct usb_intr in[USBX_NINT];      /* k: Ring, w: Geraet << 8 | dci,
                                           st 3: fertig, noch nicht gemeldet */
    uint8_t  icc[USBX_NINT];
    uint16_t ires[USBX_NINT];
    uint8_t  ist;
    uint16_t ilen;
};
#define xh_rd(c, o)     hm_rd32((c)->op, o)
#define xh_wr(c, o, v)  hm_wr32((c)->op, o, v)
#define xh_wr64(b, o, v) { hm_wr32(b, o, v); hm_wr32(b, (o) + 4, 0UL); }

static void xhci_init(struct xhci *c)
{
    uint32_t v = hm_rd32(c->r, XH_HCS1), h = hm_rd32(c->r, XH_HCS2);
    c->op = c->r + (uint8_t)hm_rd32(c->r, 0);
    c->nport = (uint8_t)(v >> 24);
    if (c->nport > 32)
        c->nport = 32;
    c->ndev = (uint8_t)v < XHCI_NDEV ? (uint8_t)v : XHCI_NDEV;
    c->nsp = (uint16_t)(h >> 16 & 0x3E0) | (uint16_t)(h >> 27);
    v = hm_rd32(c->r, XH_HCC);
    c->ctx = (uint8_t)v & 4 ? 64 : 32;
    c->xcap = v >> 16 << 2;
    c->rtoff = hm_rd32(c->r, XH_RTOFF) & ~31UL;
    c->dboff = hm_rd32(c->r, XH_DBOFF) & ~3UL;
    c->usb3 = 0;
}

static uint16_t xhci_devsz(struct xhci *c)
{
    return c->ctx * 32 + (XHCI_RING0 + XHCI_NEP * XHCI_RING) * 16 <= 2048 ? 2048 : 4096;
}

/* Eine erweiterte Faehigkeit bei e; Abstand zur naechsten in *next (0 = letzte).
   1 = das BIOS gibt den Controller noch nicht her, gleich noch einmal; will es
   nie, mit force */
static uint8_t xhci_xcap(struct xhci *c, HWREGS e, uint8_t force, uint16_t *next)
{
    uint32_t v = hm_rd32(e, 0);
    uint8_t k, n;

    *next = (uint16_t)(v >> 6) & 0x3FC;
    if ((uint8_t)v == 1) {
        if (v & 0x10000UL && !force) {
            hm_wr32(e, 0, v | 0x1000000UL);
            return 1;
        }
        /* SMI aus, Merker weg */
        hm_wr32(e, 4, (hm_rd32(e, 4) & ~0x000E1FEEUL) | 0xE0000000UL);
    } else if ((uint8_t)v == 2 && (uint8_t)(v >> 24) == 3) {
        v = hm_rd32(e, 8);
        for (k = (uint8_t)v, n = (uint8_t)(v >> 8); n && k && k <= 32; k++, n--)
            c->usb3 |= 1UL << (k - 1);
    }
    return 0;
}

static void xhci_stop(struct xhci *c)
{
    xh_wr(c, XH_CMD, xh_rd(c, XH_CMD) & ~(XC_RUN | XC_INTE));
}

static uint8_t xhci_off(struct xhci *c)
{
    return (uint8_t)xh_rd(c, XH_STS) & XS_HALT;
}

static void xhci_reset(struct xhci *c) { xh_wr(c, XH_CMD, XC_RESET); }

static uint8_t xhci_ready(struct xhci *c)
{
    return !(xh_rd(c, XH_CMD) & XC_RESET) && !(xh_rd(c, XH_STS) & XS_CNR);
}

static void xhci_clear(HWMEM m, uint16_t n)
{
    uint16_t i;
    for (i = 0; i < n; i += 4)
        um_wr(m, i, 0UL);
}

static void xhci_ring0(struct xhci_ring *r, HWMEM m, uint8_t n)
{
    xhci_clear(m, (uint16_t)n << 4);
    r->n = n;
    r->at = 0;
    r->cyc = 1;
}

/* 1 = der Controller kennt keine Seiten zu 4 KB */
static uint8_t xhci_start(struct xhci *c)
{
    uint8_t i;

    if (!(xh_rd(c, XH_PGSZ) & 1))
        return 1;
    xhci_clear(c->m, XHCI_PAGE);
    for (i = 0; i <= XHCI_NDEV; i++)
        c->d[i].used = 0;
    for (i = 0; i < USBX_NINT; i++)
        c->in[i].st = 0;
    c->cbusy = c->act = c->op_ = c->run = c->late = 0;
    c->x = 0;
    c->ev = 0;
    c->evc = 1;
    xhci_ring0(&c->cr, c->m + XO_CMD, XHCI_NCMD);
    um_wr(c->m, XO_DCBAA, c->nsp ? c->psp : 0UL);
    um_wr(c->m, XO_ERST, c->pm + XO_EV);
    um_wr(c->m, XO_ERST + 8, XHCI_NEV);
    xh_wr(c, XH_CONFIG, c->ndev);
    xh_wr64(c->op, XH_DCBAA, c->pm + XO_DCBAA);
    xh_wr64(c->op, XH_CRCR, c->pm + XO_CMD + 1);
    hm_wr32(c->rt, XR_ERSTSZ, 1UL);
    xh_wr64(c->rt, XR_ERDP, c->pm + XO_EV);
    xh_wr64(c->rt, XR_ERSTBA, c->pm + XO_ERST);
    hm_wr32(c->rt, XR_IMOD, 160UL);     /* hoechstens alle 40 us          */
    xh_wr(c, XH_CMD, XC_RUN);
    for (i = 0; i < c->nport; i++)
        xh_wr(c, XH_PORT + ((uint16_t)i << 4),
              (xh_rd(c, XH_PORT + ((uint16_t)i << 4)) & XP_KEEP) | XP_POWER);
    return 0;
}

static void xhci_ints(struct xhci *c, uint8_t on)
{
    hm_wr32(c->rt, XR_IMAN, on ? 3UL : 1UL);
    xh_wr(c, XH_CMD, on ? XC_RUN | XC_INTE : XC_RUN);
}

/* --- Ringe -------------------------------------------------------------- */

/* Eintrag anhaengen; mit XF_CYCLE in f gilt er noch nicht */
static uint32_t xhci_put(struct xhci_ring *r, HWMEM m, uint32_t pm,
                         uint32_t a, uint32_t b, uint32_t l, uint32_t f)
{
    uint16_t o = (uint16_t)r->at << 4;
    um_wr(m, o, a);
    um_wr(m, o + 4, b);
    um_wr(m, o + 8, l);
    um_wr(m, o + 12, f ^ r->cyc);
    if (++r->at == r->n - 1) {          /* der letzte fuehrt nach vorn    */
        um_wr(m, o + 16, pm);
        um_wr(m, o + 20, 0UL);
        um_wr(m, o + 24, 0UL);
        um_wr(m, o + 28, XT(XT_LINK) | 2 | (f & XF_CHAIN) | r->cyc);
        r->at = 0;
        r->cyc ^= 1;
    }
    return pm + o;
}

/* Ring i eines Geraets ab hier */
static uint16_t xhci_ro(struct xhci *c, uint8_t i)
{
    return c->ctx * 32 + (i ? (XHCI_RING0 + (i - 1) * XHCI_RING) * 16 : 0);
}

static void xhci_cmd(struct xhci *c, uint32_t a, uint8_t type, uint8_t slot, uint8_t ep)
{
    c->cbusy = 1;
    c->cmdp = xhci_put(&c->cr, c->m + XO_CMD, c->pm + XO_CMD, a, 0UL, 0UL,
                       XT(type) | (uint32_t)slot << 24 | (uint32_t)ep << 16);
    hm_wr32(c->db, 0, 0UL);
}

/* --- Ereignisse --------------------------------------------------------- */

static void xhci_xevent(struct xhci *c, uint32_t p, uint8_t cc, uint32_t left, uint16_t who)
{
    struct xhci_dev *d;
    uint8_t k;

    for (k = 0; k < USBX_NINT; k++)
        if (c->in[k].st == 1 && (uint16_t)c->in[k].w == who) {
            if (cc >= XE_STOPPED && cc <= XE_STOPPED + 2)
                return;                 /* wir halten ihn an              */
            c->icc[k] = cc;
            c->ires[k] = (uint16_t)left;
            c->in[k].st = 3;
            return;
        }
    d = &c->d[c->slot];
    if (!c->run || c->fin || who != ((uint16_t)c->slot << 8 | d->r[c->ri].dci))
        return;
    /* der wievielte Eintrag des Auftrags? Nachzuegler vom vorigen zaehlen
       nicht: nach einem kurzen Paket melden manche auch den letzten Eintrag */
    p -= d->pm + xhci_ro(c, c->ri);
    k = d->r[c->ri].n - 1;              /* ohne den Verweis nach vorn     */
    if (p >> 4 >= k)
        return;
    k = (uint8_t)(((uint8_t)(p >> 4) + k - c->t0) % k);
    if (k >= c->n)
        return;
    if (cc >= XE_STOPPED && cc <= XE_STOPPED + 2) {
        c->hcc = cc;
        c->hpos = k;
        c->hleft = left;
        return;
    }
    if (c->first && cc == XE_SHORT && k < c->n - 1) {
        c->dpos = k;                    /* die Quittung kommt noch        */
        c->dleft = left;
        return;
    }
    if (cc == XE_OK && k < c->n - 1)
        return;
    c->cc = cc;
    c->pos = k;
    c->left = left;
    c->fin = 1;
}

/* alles abholen; 1 = es war etwas, 2 = auch von einem Anschluss */
static uint8_t xhci_events(struct xhci *c)
{
    uint8_t n = 0, t;
    uint16_t o;
    uint32_t f, l;

    for (;;) {
        o = XO_EV + ((uint16_t)c->ev << 4);
        f = um_rd(c->m, o + 12);
        if (((uint8_t)f & 1) != c->evc)
            break;
        l = um_rd(c->m, o + 8);
        t = (uint8_t)(f >> 10) & 63;
        n |= 1;
        if (t == XT_CMDDONE) {
            if (c->cbusy && um_rd(c->m, o) == c->cmdp) {
                c->cbusy = 0;
                c->ccc = (uint8_t)(l >> 24);
                c->cres = (uint8_t)(f >> 24);
            }
        } else if (t == XT_XFER)
            xhci_xevent(c, um_rd(c->m, o), (uint8_t)(l >> 24), l & 0xFFFFFFUL,
                        (uint16_t)(f >> 16) & 0xFF1F);
        else
            n |= 2;
        if (++c->ev == XHCI_NEV) {
            c->ev = 0;
            c->evc ^= 1;
        }
    }
    if (n)
        xh_wr64(c->rt, XR_ERDP, (c->pm + XO_EV + ((uint16_t)c->ev << 4)) | 8);
    return n;
}

static uint8_t xhci_irq(struct xhci *c)
{
    uint8_t n;
    if (!((uint8_t)xh_rd(c, XH_STS) & XS_EINT) && !(hm_rd32(c->rt, XR_IMAN) & 1))
        return 0;
    xh_wr(c, XH_STS, XS_EINT);
    hm_wr32(c->rt, XR_IMAN, 3UL);
    n = xhci_events(c);
    return UI_DONE | (n & 2 ? UI_PORT : 0);
}

/* --- Zustand der Geraete, wie ihn der Controller fuehrt ------------------ */

#define XI(c, i)    (XO_IN + (i) * (c)->ctx)    /* 0 Steuerung, 1 Geraet  */

static uint8_t xhci_epst(struct xhci *c, uint8_t s, uint8_t dci)
{
    return (uint8_t)um_rd(c->d[s].m, dci * c->ctx) & 7; /* 1 laeuft, 2 Halt */
}

/* Input Context neu, noch ohne Endpunkte */
static void xhci_inew(struct xhci *c, uint8_t s)
{
    uint16_t i;
    xhci_clear(c->m + XO_IN, c->ctx * 33);
    um_wr(c->m, XO_IN + 4, 1UL);
    for (i = 0; i < 12; i += 4)
        um_wr(c->m, XI(c, 1) + i, um_rd(c->d[s].m, i));
}

/* ... mit dem Endpunkt an Ring i, x = 0: Endpunkt 0 */
static void xhci_iep(struct xhci *c, uint8_t s, uint8_t i, const struct usb_xfer *x,
                     uint16_t mps)
{
    struct xhci_ring *r = &c->d[s].r[i];
    uint8_t type = 4, k = 0, burst = 0;
    uint16_t o = XI(c, 1 + r->dci), v;
    uint32_t w;

    if (i) {
        type = (r->dci & 1 ? 4 : 0) | (x->intr ? 3 : 2);
        if (x->speed == UX_SUPER)
            burst = x->burst & 15;
        if (x->intr)                    /* ms -> 2^k mal 125 us           */
            for (k = 3, v = x->interval; k < 10 && v > 1; k++)
                v >>= 1;
    }
    um_wr(c->m, o, (uint32_t)k << 16);
    um_wr(c->m, o + 4, (3 << 1) | (uint16_t)type << 3 | (uint16_t)burst << 8 | (uint32_t)mps << 16);
    um_wr(c->m, o + 8, (c->d[s].pm + xhci_ro(c, i) + ((uint16_t)r->at << 4)) | r->cyc);
    um_wr(c->m, o + 16, !i ? 8 : x->intr ? mps | (uint32_t)mps << 16 : 3072);
    um_wr(c->m, XO_IN + 4, um_rd(c->m, XO_IN + 4) | 1UL << r->dci);
    w = um_rd(c->m, XI(c, 1));
    if ((uint8_t)(w >> 27) < r->dci)
        um_wr(c->m, XI(c, 1), (w & 0x07FFFFFFUL) | (uint32_t)r->dci << 27);
}

/* Schritte vor einem Auftrag (c->act): dieser Befehl laeuft */
#define XA_CONFIG   1
#define XA_EVAL     2
#define XA_SETDEQ   3
#define XA_OTHER    4

/* Endpunkt fuer x bereit machen; Ring in c->ri. 0 = gleich noch einmal,
   1 = bereit, 2 = geht nicht */
static uint8_t xhci_prep(struct xhci *c, const struct usb_xfer *x)
{
    uint8_t s = x->addr, i = 0, k, a, dci = 1;
    struct xhci_dev *d;
    struct xhci_ring *r;

    if (!s || s > c->ndev || !c->d[s].used)
        return 2;
    if (c->cbusy) {
        xhci_events(c);
        if (c->cbusy)
            return 0;
    }
    d = &c->d[s];
    if (!x->setup) {
        dci = (uint8_t)((x->ep & 15) << 1) | (x->ep >> 7);
        for (i = 1, k = 0; i <= XHCI_NEP && d->r[i].dci != dci; i++)
            if (!d->r[i].dci && !k)
                k = i;
        if (i > XHCI_NEP) {
            if (!k)
                return 2;
            i = k;
            d->r[i].dci = dci;
            d->r[i].fl = XRF_NEW;
        }
    }
    r = &d->r[i];
    a = c->act;
    c->act = 0;
    if (a && a != XA_OTHER) {
        if (c->ccc != XE_OK) {
            if (r->fl & XRF_NEW)
                r->dci = 0;
            return 2;
        }
        if (a == XA_CONFIG)
            r->fl = 0;
        else if (a == XA_EVAL)
            d->mps0 = x->mps;
        else
            r->fl &= ~XRF_DIRTY;
    }
    if (!i && d->mps0 != x->mps) {
        xhci_inew(c, s);
        xhci_iep(c, s, 0, 0, x->mps);
        um_wr(c->m, XO_IN + 4, 2UL);
        xhci_cmd(c, c->pm + XO_IN, XT_EVAL, s, 0);
        c->act = XA_EVAL;
        return 0;
    }
    if (!r->fl) {
        c->ri = i;
        return 1;
    }
    c->act = XA_OTHER;
    k = r->fl & XRF_NEW ? 0 : xhci_epst(c, s, dci);
    if (k == 1)
        xhci_cmd(c, 0UL, XT_STOPEP, s, dci);
    else if (r->fl & (XRF_NEW | XRF_FRESH)) {
        xhci_ring0(r, d->m + xhci_ro(c, i), XHCI_RING);
        xhci_inew(c, s);
        xhci_iep(c, s, i, x, x->mps);
        if (!(r->fl & XRF_NEW))
            um_wr(c->m, XO_IN, 1UL << dci);
        xhci_cmd(c, c->pm + XO_IN, XT_CONFIG, s, 0);
        c->act = XA_CONFIG;
    } else if (k == 2)
        xhci_cmd(c, 0UL, XT_RESETEP, s, dci);
    else {
        xhci_cmd(c, (d->pm + xhci_ro(c, i) + ((uint16_t)r->at << 4)) | r->cyc,
                 XT_SETDEQ, s, dci);
        c->act = XA_SETDEQ;
    }
    return 0;
}

/* Befehl antwortet nicht: abbrechen */
static void xhci_abort(struct xhci *c)
{
    c->act = c->op_ = 0;
    if (c->cbusy)
        xh_wr64(c->op, XH_CRCR, 4UL);
}

/* --- An- und Abmelden --------------------------------------------------- */

enum { XO_NONE, XO_ENABLE, XO_ADDRESS, XO_UNDO, XO_CLOSE, XO_HUB };

static void xhci_open(struct xhci *c) { c->op_ = XO_ENABLE; c->oslot = 0; }

static void xhci_close(struct xhci *c, uint8_t s)
{
    uint8_t k;
    c->op_ = XO_NONE;
    if (!s || s > XHCI_NDEV || !c->d[s].used)
        return;
    for (k = 0; k < USBX_NINT; k++)
        if (c->in[k].st && (uint8_t)(c->in[k].w >> 8) == s)
            c->in[k].st = 0;
    c->d[s].used = 0;
    c->op_ = XO_CLOSE;
    c->oslot = s;
    c->act = 0;
    xhci_cmd(c, 0UL, XT_DISABLE, s, 0);
}

static void xhci_hub(struct xhci *c, uint8_t s, uint8_t n, uint8_t ttt)
{
    uint32_t v;
    c->op_ = XO_NONE;
    if (!s || s > c->ndev || !c->d[s].used)
        return;
    xhci_inew(c, s);
    v = um_rd(c->m, XI(c, 1));
    um_wr(c->m, XI(c, 1), v | 0x04000000UL);
    um_wr(c->m, XI(c, 1) + 4, (um_rd(c->m, XI(c, 1) + 4) & 0xFFFFFFUL) | (uint32_t)n << 24);
    if (((uint8_t)(v >> 20) & 15) == 3)
        um_wr(c->m, XI(c, 1) + 8, um_rd(c->m, XI(c, 1) + 8) | (uint32_t)(ttt & 3) << 16);
    xhci_cmd(c, c->pm + XO_IN, XT_CONFIG, s, 0);
    c->op_ = XO_HUB;
    c->act = 0;
}

static uint8_t xhci_step(struct xhci *c)
{
    static const uint8_t speeds[] = { 1, 2, 3, 4 };
    struct xhci_dev *d;
    uint8_t i, s, v;

    if (c->cbusy) {
        xhci_events(c);
        if (c->cbusy)
            return 0;
    }
    s = c->oslot;
    switch (c->op_) {
    case XO_ENABLE:
        if (!s) {
            c->oslot = 0xFF;
            c->act = 0;
            xhci_cmd(c, 0UL, XT_ENABLE, 0, 0);
            return 0;
        }
        c->op_ = XO_NONE;
        s = c->cres;
        if (c->ccc != XE_OK || !s || s > c->ndev || c->d[s].used)
            return 2;
        d = &c->d[s];
        xhci_clear(d->m, c->ctx * 32);
        for (i = 0; i <= XHCI_NEP; i++) {
            d->r[i].dci = !i;
            d->r[i].fl = 0;
        }
        xhci_ring0(&d->r[0], d->m + xhci_ro(c, 0), XHCI_RING0);
        d->root = c->o.root;
        d->mps0 = c->o.mps0;
        um_wr(c->m, XO_DCBAA + ((uint16_t)s << 3), d->pm);
        xhci_inew(c, s);
        /* am Controller so schnell, wie er selbst sagt (auch ueber 5 Gbit/s) */
        v = (uint8_t)(xh_rd(c, XH_PORT + ((uint16_t)c->o.root << 4)) >> 10) & 15;
        if (c->o.hub || !v)
            v = speeds[c->o.speed & 3];
        um_wr(c->m, XI(c, 1), c->o.route | (uint32_t)v << 20);
        um_wr(c->m, XI(c, 1) + 4, (uint32_t)(c->o.root + 1) << 16);
        if (c->o.tt)
            um_wr(c->m, XI(c, 1) + 8, c->o.tt | (uint16_t)(c->o.ttport + 1) << 8);
        xhci_iep(c, s, 0, 0, d->mps0);
        d->used = 1;
        c->oslot = s;
        c->op_ = XO_ADDRESS;
        xhci_cmd(c, c->pm + XO_IN, XT_ADDRESS, s, 0);
        return 0;
    case XO_ADDRESS:
        if (c->ccc == XE_OK) {
            c->op_ = XO_NONE;
            c->res = s;
            return 1;
        }
        c->d[s].used = 0;
        c->op_ = XO_UNDO;
        xhci_cmd(c, 0UL, XT_DISABLE, s, 0);
        return 0;
    case XO_UNDO:
    case XO_CLOSE:
        um_wr(c->m, XO_DCBAA + ((uint16_t)s << 3), 0UL);
        i = c->op_ == XO_CLOSE;
        c->op_ = XO_NONE;
        return i ? 1 : 2;
    case XO_HUB:
        c->op_ = XO_NONE;
        return c->ccc == XE_OK ? 1 : 2;
    }
    return 2;
}

/* --- Steuer- und Massenauftraege --------------------------------------- */

static void xhci_piece(struct xhci *c)
{
    struct usb_xfer *x = c->x;
    struct xhci_dev *d = &c->d[c->slot];
    struct xhci_ring *r = &d->r[c->ri];
    HWMEM m = d->m + xhci_ro(c, c->ri);
    uint32_t pm = d->pm + xhci_ro(c, c->ri), tot = 0, l, f, a, w;
    uint8_t n = 0, i, sh, in, cyc;
    uint16_t start;

    in = (x->setup ? x->setup[0] : x->ep) & 0x80;
    while (x->at < x->nseg && n < XHCI_RING - 2) {
        a = x->seg[x->at].phys + x->off;
        l = usbx_rest(x, 0x10000UL - (uint16_t)a);
        c->pa[n] = a;
        tot += l;
        c->end[n++] = tot;
        usbx_adv(x, l);
    }
    if (x->at < x->nseg && !x->setup)   /* mehr geht nicht hinein: ganze  */
        while ((w = tot & (x->mps - 1)) != 0) {         /* Pakete         */
            l = c->end[n - 1] - (n > 1 ? c->end[n - 2] : 0);
            if (l > w)
                l = w;
            if (!x->off)
                x->off = x->seg[--x->at].len;
            x->off -= l;
            tot -= l;
            c->end[n - 1] -= l;
            if (n > 1 && c->end[n - 1] == c->end[n - 2])
                n--;
        }
    for (sh = 0; (x->mps >> sh) > 1; sh++)
        ;
    c->t0 = r->at;
    cyc = r->cyc;
    start = (uint16_t)r->at << 4;
    c->first = x->setup != 0;
    f = XF_CYCLE;                       /* der erste gilt erst am Schluss */
    if (x->setup) {
        for (a = l = 0, i = 4; i--; ) {
            a = a << 8 | x->setup[i];
            l = l << 8 | x->setup[i + 4];
        }
        xhci_put(r, m, pm, a, l, 8UL,
                 XT(XT_SETUP) | XF_IDT | XF_CYCLE | (!n ? 0 : in ? 0x30000UL : 0x20000UL));
        f = 0;
    }
    for (i = 0; i < n; i++) {
        l = c->end[i] - (i ? c->end[i - 1] : 0);
        w = (tot - c->end[i] + x->mps - 1) >> sh;       /* noch so viele Pakete */
        f |= x->setup && !i ? XT(XT_DATA) | (in ? XF_IN : 0) : XT(XT_NORMAL);
        if (i < n - 1)
            f |= XF_CHAIN;
        else if (!x->setup)
            f |= XF_IOC;
        if (in)
            f |= XF_ISP;
        xhci_put(r, m, pm, c->pa[i], 0UL, l | (w > 31 ? 31 : w) << 17, f);
        f = 0;
    }
    if (x->setup)
        xhci_put(r, m, pm, 0UL, 0UL, 0UL, XT(XT_STATUS) | XF_IOC | (n && in ? 0 : XF_IN));
    c->n = n + (x->setup ? 2 : 0);
    c->fin = c->late = c->hcc = c->dpos = 0;
    c->run = 1;
    um_wr(m, start + 12, (um_rd(m, start + 12) & ~1UL) | cyc);
    hm_wr32(c->db, (uint16_t)c->slot << 2, r->dci);
}

/* 1 = noch nicht gestartet, gleich noch einmal */
static uint8_t xhci_go(struct xhci *c, struct usb_xfer *x)
{
    uint8_t k = xhci_prep(c, x);
    if (!k)
        return 1;
    c->x = x;
    x->at = 0;
    x->off = x->actual = 0;
    c->slot = x->addr;
    if (k == 1) {
        xhci_piece(c);
        return 0;
    }
    c->run = c->late = c->n = 0;        /* kein solches Geraet            */
    c->fin = 1;
    return 0;
}

static uint8_t xhci_done(struct xhci *c)
{
    uint32_t v;
    xhci_events(c);
    if (c->fin)
        return 1;
    /* Abgezogen: dann meldet nicht jeder Controller den Auftrag zurueck   */
    v = xh_rd(c, XH_PORT + ((uint16_t)c->d[c->slot].root << 4));
    if ((uint8_t)v & XP_CONN && !(v & XP_CSC))
        return 0;
    c->cc = XE_TRANS;
    c->pos = c->n - 1;
    c->left = 0;
    c->n = 0;
    c->fin = 1;
    return 1;
}

static void xhci_halt(struct xhci *c)
{
    c->late = 1;
    c->act = 0;
    if (c->run && !c->fin)
        xhci_cmd(c, 0UL, XT_STOPEP, c->slot, c->d[c->slot].r[c->ri].dci);
}

static uint8_t xhci_still(struct xhci *c)
{
    if (c->cbusy)
        xhci_events(c);
    return !c->cbusy;
}

static uint8_t xhci_end(struct xhci *c)
{
    struct usb_xfer *x = c->x;
    struct xhci_dev *d = &c->d[c->slot];
    uint32_t got = 0;
    uint8_t cut = 0, i, k;

    x->status = UX_OK;
    c->run = 0;
    if (c->late && !c->fin) {
        x->status = UX_TIMEOUT;
        d->r[c->ri].fl |= XRF_DIRTY;
        /* Wie viel war schon durch? Angehalten und doch alles kann nicht
           sein, dann waere er fertig: QEMU zaehlt Abgebrochenes mit        */
        if (!x->setup && c->hcc) {
            k = c->hpos;
            if (c->hcc == XE_STOPPED + 2)
                got = c->hleft;
            else if (c->hcc == XE_STOPPED && c->hleft)
                got = c->end[k] - c->hleft;
            else if (k)
                got = c->end[k - 1];
        }
        x->actual += got;
        return 0;
    }
    if (!c->n) {
        x->status = UX_ERR;             /* kein Geraet mehr               */
        return 0;
    }
    if (c->cc != XE_OK && c->cc != XE_SHORT) {
        x->status = c->cc == XE_STALL ? UX_STALL : UX_ERR;
        d->r[c->ri].fl |= XRF_DIRTY;
    }
    if (!x->setup) {
        got = c->end[c->pos] - c->left;
        cut = c->cc != XE_OK;
    } else if (c->dpos)
        got = c->end[c->dpos - 1] - c->dleft;
    else if (c->n > 2 && !x->status)
        got = c->end[c->n - 3];
    x->actual += got;
    if (x->status || cut)
        return 0;
    if (x->setup) {
        /* ab jetzt zaehlt das Geraet wieder ab DATA0 */
        k = x->setup[1];
        if (x->setup[0] == 2 && k == 1 && !x->setup[2])
            cut = (uint8_t)((x->setup[4] & 15) << 1) | (x->setup[4] >> 7);
        else if ((x->setup[0] == 0 && k == 9) || (x->setup[0] == 1 && k == 11))
            cut = 0xFF;
        for (i = 1; cut && i <= XHCI_NEP; i++)
            if (d->r[i].dci && (cut == 0xFF || d->r[i].dci == cut))
                d->r[i].fl |= XRF_FRESH;
        return 0;
    }
    if (x->at >= x->nseg)
        return 0;
    xhci_piece(c);
    return 1;
}

/* --- Dauerauftraege ----------------------------------------------------- */

static void xhci_iarm(struct xhci *c, uint8_t k)
{
    struct usb_intr *t = &c->in[k];
    uint8_t s = (uint8_t)(t->w >> 8);
    struct xhci_dev *d = &c->d[s];
    uint16_t o = xhci_ro(c, t->k);
    t->st = 1;
    xhci_put(&d->r[t->k], d->m + o, d->pm + o, t->buf, 0UL, t->len,
             XT(XT_NORMAL) | XF_ISP | XF_IOC);
    hm_wr32(c->db, (uint16_t)s << 2, (uint8_t)t->w);
}

static uint8_t xhci_ion(struct xhci *c, const struct usb_xfer *x)
{
    uint8_t k = usbx_slot(c->in, 0), i;
    struct usb_intr *t = &c->in[k];

    if (k == USBX_FULL)
        return k;
    i = xhci_prep(c, x);
    if (i != 1)
        return i ? USBX_FULL : USBX_WAIT;
    t->k = c->ri;
    t->w = (uint16_t)x->addr << 8 | c->d[x->addr].r[c->ri].dci;
    t->len = (uint16_t)usbx_rest(x, x->mps);
    t->buf = x->seg->phys;
    t->tog = 0;
    xhci_iarm(c, k);
    return k;
}

static uint8_t xhci_inext(struct xhci *c)
{
    uint8_t k;
    xhci_events(c);
    for (k = 0; k < USBX_NINT && c->in[k].st != 3; k++)
        ;
    if (k == USBX_NINT)
        return k;
    c->in[k].st = 2;
    c->ilen = 0;
    if (c->icc[k] == XE_OK || c->icc[k] == XE_SHORT) {
        c->ist = UX_OK;
        c->ilen = c->in[k].len - c->ires[k];
    } else {
        c->ist = c->icc[k] == XE_STALL ? UX_STALL : UX_ERR;
        c->d[(uint8_t)(c->in[k].w >> 8)].r[c->in[k].k].fl |= XRF_DIRTY;
    }
    return k;
}

static uint8_t xhci_ioff(struct xhci *c, uint8_t k)
{
    struct usb_intr *t = &c->in[k];
    uint8_t s = (uint8_t)(t->w >> 8), st = t->st;
    t->st = 0;
    if (st && c->d[s].used) {
        c->d[s].r[t->k].fl |= XRF_DIRTY;
        if (st == 1)
            xhci_cmd(c, 0UL, XT_STOPEP, s, (uint8_t)t->w);
    }
    return 0;
}

/* --- Anschluesse -------------------------------------------------------- */

#define xhci_pr(c, n)       xh_rd(c, XH_PORT + ((uint16_t)(n) << 4))
#define xhci_pw(c, n, v)    xh_wr(c, XH_PORT + ((uint16_t)(n) << 4), v)

static uint16_t xhci_port(struct xhci *c, uint8_t n)
{
    uint32_t v = xhci_pr(c, n);
    uint8_t b = (uint8_t)v, s = (uint8_t)(v >> 10) & 15;
    return (b & XP_CONN ? UXP_CONN : 0) | (b & XP_ENABLE ? UXP_ENABLE : 0) |
           (b & XP_OVERCUR ? UXP_OVERCUR : 0) | (b & XP_RESET ? UXP_RESET : 0) |
           (v & XP_CSC ? UXP_CHG : 0) | (v & (XP_CHG & ~XP_CSC) ? UXP_MISC : 0) |
           (s == 2 ? UXP_LOW : s == 3 ? UXP_HIGH : s > 3 ? UXP_SUPER : 0);
}

/* what: XP_CHG alle Merker, XP_CHG & ~XP_CSC nur die anderen */
static void xhci_pack(struct xhci *c, uint8_t n, uint32_t what)
{
    uint32_t v = xhci_pr(c, n);
    xhci_pw(c, n, (v & XP_KEEP) | (v & what));
}

static void xhci_pclr(struct xhci *c, uint8_t n) { xhci_pack(c, n, XP_CHG); }

/* Einen Anschluss mit USB 3 schaltet man nicht ab, er kaeme nicht wieder */
static void xhci_poff(struct xhci *c, uint8_t n)
{
    if (!(c->usb3 >> n & 1))
        xhci_pw(c, n, (xhci_pr(c, n) & XP_KEEP) | XP_ENABLE);
}

/* beginnen; das Ende bestimmt der Controller */
static void xhci_prst(struct xhci *c, uint8_t n, uint8_t on)
{
    uint32_t v = xhci_pr(c, n);
    if (on)
        xhci_pw(c, n, (v & XP_KEEP) |
                (c->usb3 >> n & 1 && !(v & XP_ENABLE) ? XP_WARM : XP_RESET));
}

#endif
