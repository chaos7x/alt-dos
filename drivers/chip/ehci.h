/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern EHCI: USB 2.0, fuer 6.x und 7.x. Aufruf: usb.h, Regeln:
 * hw.h, docs/TREIBERKERN.md.
 *
 * Nach EHCI 1.0. An seinen Anschluessen bedient er nur Geraete mit 480 MBit/s;
 * langsamere bekommt der Begleiter (UHCI oder OHCI), hinter einem
 * USB-2.0-Hub gehen sie ueber dessen Umsetzer (x->tt).
 *
 * Je Endpunkt eine Warteschlange (QH), die stehen bleibt: naechstes Mal haengt
 * nur eine Kette von qTDs daran, ohne die Liste anzuhalten. Sind alle belegt,
 * beginnt die Liste von vorn. Sie laeuft nur, solange Auftraege kommen, sonst
 * liest der Controller ununterbrochen den Speicher: ehci_idle(c) von Zeit zu
 * Zeit aufrufen, wenn nichts zu tun ist.
 *
 * Einrichten: r (Register ab BAR), fl/pfl, q/pq, m/pm (je EHCI_PAGE Byte, auf
 *   4 KB) setzen, ehci_init; dem BIOS abnehmen (EHCI_EECP); ehci_stop, warten
 *   bis ehci_off (20 ms); ehci_reset, warten bis ehci_ready (250 ms);
 *   ehci_start, warten bis !ehci_off (20 ms); ehci_own, 5 ms (mit Strom-
 *   schalter 20 ms); ehci_ints.
 * Anschluss: ehci_prst(c, n, 1), 50 ms, ehci_prst(c, n, 0), warten, bis
 *   UXP_RESET weg ist (2 ms), dann ehci_pgive: 1 = der Begleiter hat ihn.
 */
#ifndef CHIP_EHCI_H
#define CHIP_EHCI_H
#include "usb.h"

#define EHCI_PAGE   4096

#define EH_SPARAMS  0x04                /* Anschluesse Fh, Stromschalter 10h */
#define EH_CPARAMS  0x08                /* 64 Bit 1, EECP FF00h           */
/* ab CAPLENGTH */
#define EH_CMD      0x00
#define EH_STS      0x04
#define EH_INTR     0x08
#define EH_FRINDEX  0x0C
#define EH_SEG      0x10
#define EH_PLIST    0x14
#define EH_ALIST    0x18
#define EH_CONFIG   0x40
#define EH_PORT     0x44                /* + 4 * n: CCS 1, CSC 2, PE 4, PEC 8,
        OCA 10h, OCC 20h, PR 100h, LS C00h (400h = Low-Speed), PP 1000h, PO 2000h */
#define EC_RUN      0x01
#define EC_RESET    0x02
#define EC_PSE      0x10
#define EC_ASE      0x20
#define EC_IAAD     0x40
#define EC_ITC      0x10000UL           /* Interrupt nach 125 us          */
#define ES_HALT     0x1000
#define ES_PSS      0x4000
#define ES_ASS      0x8000U
#define EP_W1C      0x2AUL
#define EP_OWNER    0x2000UL

/* qTD, drittes Wort */
#define ET_ACT      0x80
#define ET_HALT     0x40
#define ET_ERRS     0x38                /* Puffer, Babble, Uebertragung   */
#define ET_IN       0x100UL
#define ET_SETUP    0x200UL
#define ET_CERR     0xC00UL
#define ET_IOC      0x8000UL
#define ET_DATA1    0x80000000UL

/* q: Warteschlangen (0 = Anker), m: alles andere */
#define EHCI_QSZ    96                  /* 68 mit 64-Bit-Adressen, je 32  */
#define EHCI_NQH    42
#define EHCI_NTD    24
#define EOQ(i)      ((uint16_t)(i) * EHCI_QSZ)
#define EOTD(i)     ((uint16_t)(i) << 6)
#define ET_SIZE     56                  /* im qTD frei: seine Laenge      */
#define EO_ITD      (EHCI_NTD * 64)
#define EO_STOP     (EO_ITD + USBX_NINT * 64)   /* nie aktiv: hier endet ein
                                           Massenauftrag nach kurzem Paket */
#define EO_SETUP    (EO_STOP + 64)

struct ehci {
    HWREGS   r;
    HWMEM    fl;
    HWMEM    q;
    HWMEM    m;
    uint32_t pfl, pq, pm;
    uint8_t  op, nport, pwr;            /* CAPLENGTH, Anschluesse, Schalter */
    uint32_t cmd;                       /* was in CMD stehen soll         */
    uint32_t key[EHCI_NQH];             /* 0 = frei                       */
    /* laufender Auftrag */
    struct usb_xfer *x;
    uint8_t  qi;                        /* seine Warteschlange            */
    uint16_t n;
    uint32_t prog;
    uint8_t  late;
    uint8_t  bell;                      /* IAAD geschrieben, nicht quittiert */
    uint16_t frame;
    struct usb_intr in[USBX_NINT];      /* k: Warteschlange               */
    uint8_t  ist;
    uint16_t ilen;
};
#define eh_rd(c, o)     hm_rd32((c)->r, (c)->op + (o))
#define eh_wr(c, o, v)  hm_wr32((c)->r, (c)->op + (o), v)

/* PCI-Ort der erweiterten Faehigkeiten (USBLEGSUP), 0 = keine */
#define EHCI_EECP(c)    ((uint8_t)(hm_rd32((c)->r, EH_CPARAMS) >> 8))

static void ehci_init(struct ehci *c)
{
    uint32_t s = hm_rd32(c->r, EH_SPARAMS);
    c->op = (uint8_t)hm_rd32(c->r, 0);
    c->nport = (uint8_t)s & 15;
    c->pwr = ((uint8_t)s & 0x10) != 0;
}

static void ehci_stop(struct ehci *c)
{
    eh_wr(c, EH_INTR, 0);
    eh_wr(c, EH_CMD, eh_rd(c, EH_CMD) & ~(uint32_t)(EC_RUN | EC_PSE | EC_ASE));
}

static uint8_t ehci_off(struct ehci *c)
{
    return (eh_rd(c, EH_STS) & ES_HALT) != 0;
}

static void ehci_reset(struct ehci *c) { eh_wr(c, EH_CMD, EC_RESET); }

static uint8_t ehci_ready(struct ehci *c)
{
    return !(eh_rd(c, EH_CMD) & EC_RESET);
}

static void ehci_start(struct ehci *c)
{
    uint16_t i;
    for (i = 0; i < EHCI_PAGE; i += 4) {
        um_wr(c->fl, i, 1);
        um_wr(c->q, i, 0);
        um_wr(c->m, i, 0);
    }
    um_wr(c->q, 0, c->pq | 2);          /* der Anker zeigt auf sich       */
    um_wr(c->q, 4, 0xA000UL);           /* H, 480 MBit/s                  */
    um_wr(c->q, 8, 0x40000000UL);
    um_wr(c->q, 16, 1);
    um_wr(c->q, 20, 1);
    um_wr(c->q, 24, ET_HALT);
    um_wr(c->m, EO_STOP, 1);
    um_wr(c->m, EO_STOP + 4, 1);
    for (i = 0; i < EHCI_NQH; i++)
        c->key[i] = 0;
    for (i = 0; i < USBX_NINT; i++)
        c->in[i].st = 0;
    c->x = 0;
    if (hm_rd32(c->r, EH_CPARAMS) & 1)
        eh_wr(c, EH_SEG, 0);
    eh_wr(c, EH_PLIST, c->pfl);
    eh_wr(c, EH_ALIST, c->pq);
    eh_wr(c, EH_FRINDEX, 0);
    eh_wr(c, EH_STS, 0x3F);
    c->cmd = EC_ITC | EC_RUN;
    eh_wr(c, EH_CMD, c->cmd);
}

/* alle Anschluesse zu uns, Strom an */
static void ehci_own(struct ehci *c)
{
    uint8_t i;
    eh_wr(c, EH_CONFIG, 1);
    if (c->pwr)
        for (i = 0; i < c->nport; i++)
            eh_wr(c, EH_PORT + (i << 2),
                  (eh_rd(c, EH_PORT + (i << 2)) & ~EP_W1C) | 0x1000UL);
}

/* Anschluesse an die Begleiter zurueck (vor dem Schlaf) */
static void ehci_leave(struct ehci *c)
{
    eh_wr(c, EH_INTR, 0);
    eh_wr(c, EH_CMD, 0);
    eh_wr(c, EH_CONFIG, 0);
}

static void ehci_ints(struct ehci *c, uint8_t on, uint8_t port)
{
    eh_wr(c, EH_INTR, !on ? 0 : port ? 0x37 : 0x33);
}

static uint8_t ehci_irq(struct ehci *c)
{
    uint8_t s = (uint8_t)eh_rd(c, EH_STS) & 0x37;       /* ohne Umlauf    */
    if (!s)
        return 0;
    eh_wr(c, EH_STS, s);
    if (s & 0x20)
        c->bell = 0;
    return (s == 0x20 ? UI_MINE : UI_DONE) | (s & 4 ? UI_PORT : 0);
}

/* --- Listen an und aus -------------------------------------------------- */

/* Eine Liste (EC_ASE, EC_PSE) schalten. Erst wenn der Controller dem vorigen
   Befehl gefolgt ist, darf der naechste kommen. 1 = steht wie gewuenscht */
static uint8_t ehci_list(struct ehci *c, uint8_t bit, uint8_t on)
{
    uint16_t s = (uint16_t)eh_rd(c, EH_STS) & (bit == EC_ASE ? ES_ASS : ES_PSS);
    if (!((uint8_t)c->cmd & bit) != !s)
        return 0;
    if (!s == !on)
        return 1;
    c->cmd ^= bit;
    eh_wr(c, EH_CMD, c->cmd);
    return 0;
}

static void ehci_idle(struct ehci *c)
{
    if ((uint8_t)c->cmd & EC_ASE)
        ehci_list(c, EC_ASE, 0);
}

/* --- Warteschlangen ----------------------------------------------------- */

static uint32_t ehci_word1(const struct usb_xfer *x, uint8_t intr)
{
    uint32_t a = x->addr | ((uint32_t)(x->ep & 15) << 8) |
        ((uint32_t)(x->speed == UX_HIGH ? 2 : x->speed == UX_LOW ? 1 : 0) << 12) |
        ((uint32_t)x->mps << 16);
    if (x->setup)
        a |= 0x4000UL | (x->speed == UX_HIGH ? 0 : 0x08000000UL);
    if (x->speed == UX_HIGH && !intr)
        a |= 0x40000000UL;              /* NAKs zaehlen, sonst keine Ruhe */
    return a;
}

static uint32_t ehci_word2(const struct usb_xfer *x, uint8_t intr)
{
    uint32_t b = 0x40000000UL;
    if (x->speed != UX_HIGH && x->tt)
        b |= ((uint32_t)x->tt << 16) | ((uint32_t)(x->ttport + 1) << 23);
    if (intr)                           /* Mikrorahmen 0, Umsetzer 2 bis 4 */
        b |= x->speed == UX_HIGH ? 1 : 0x1C01;
    return b;
}

/* Kette ab t an eine ruhende Warteschlange haengen */
static void ehci_hang(struct ehci *c, uint8_t i, uint32_t t, uint8_t tog)
{
    uint16_t o = EOQ(i);
    um_wr(c->q, o + 16, 1);
    um_wr(c->q, o + 24, tog ? ET_DATA1 : 0);
    um_wr(c->q, o + 20, 1);
    um_wr(c->q, o + 16, t);
}

/* Warteschlange fuer x suchen, sonst einrichten; 0 = die Liste muss erst
   stehen, gleich noch einmal */
static uint8_t ehci_queue(struct ehci *c, const struct usb_xfer *x)
{
    uint32_t key = 0x80000000UL | (x->setup ? 0x100 : (uint32_t)(x->ep & 0x8F) << 16) |
                   x->addr;
    uint32_t a = ehci_word1(x, 0), b = ehci_word2(x, 0);
    uint16_t o, k;
    uint8_t i;

    for (i = 1; i < EHCI_NQH && c->key[i] != key; i++)
        ;
    if (i < EHCI_NQH && um_rd(c->q, EOQ(i) + 4) == a && um_rd(c->q, EOQ(i) + 8) == b)
        return i;
    if (!ehci_list(c, EC_ASE, 0))
        return 0;
    if (i == EHCI_NQH) {
        for (i = 1; i < EHCI_NQH && c->key[i]; i++)
            ;
        if (i == EHCI_NQH) {            /* alle ruhen: von vorn           */
            um_wr(c->q, 0, c->pq | 2);
            for (i = EHCI_NQH - 1; i; i--)
                if ((c->key[i] & 0xFF000000UL) == 0x80000000UL)
                    c->key[i] = 0;
            for (i = 1; i < EHCI_NQH && c->key[i]; i++)
                ;
        }
        o = EOQ(i);
        for (k = 0; k < EHCI_QSZ; k += 4)
            um_wr(c->q, o + k, 0);
        um_wr(c->q, o + 16, 1);
        um_wr(c->q, o + 20, 1);
        um_wr(c->q, o, um_rd(c->q, 0));
        um_wr(c->q, 0, (c->pq + o) | 2);
        c->key[i] = key;
    }
    o = EOQ(i);
    um_wr(c->q, o + 4, a);
    um_wr(c->q, o + 8, b);
    return i;
}

/* --- Steuer- und Massenauftraege --------------------------------------- */

static void ehci_td(struct ehci *c, uint32_t w, uint16_t len, uint32_t alt)
{
    uint16_t o = EOTD(c->n);
    um_wr(c->m, o, c->pm + o + 64);
    um_wr(c->m, o + 4, alt);
    um_wr(c->m, o + ET_SIZE, len);
    um_wr(c->m, o + 8, w | ((uint32_t)len << 16) | ET_CERR | ET_ACT);
    c->n++;
}

static void ehci_piece(struct ehci *c)
{
    struct usb_xfer *x = c->x;
    uint32_t dir, a, l;
    uint16_t o, len, k;
    uint8_t i, first, tog = 1;

    c->n = 0;
    c->late = 0;
    dir = (x->setup ? x->setup[0] : x->ep) & 0x80 ? ET_IN : 0;
    if (x->setup) {
        for (i = 0; i < 8; i++)
            hm_wr8(c->m, EO_SETUP + i, x->setup[i]);
        um_wr(c->m, EOTD(0) + 12, c->pm + EO_SETUP);
        ehci_td(c, ET_SETUP, 8, 1);
    }
    first = (uint8_t)c->n;
    while (x->at < x->nseg && c->n < EHCI_NTD - 1) {
        /* bis fuenf Seiten; nur die erste darf mittendrin anfangen und nur
           die letzte vorher aufhoeren */
        o = EOTD(c->n);
        for (len = 0, i = 0; i < 5 && x->at < x->nseg; i++) {
            a = x->seg[x->at].phys + x->off;
            if (i && (uint16_t)a & 0xFFF)
                break;
            k = 0x1000 - ((uint16_t)a & 0xFFF);
            l = usbx_rest(x, k);
            k = (uint16_t)l;
            /* mehr geht nicht hinein: ganze Pakete */
            if (i == 4 && (len + k) % x->mps && x->off + k < x->seg[x->at].len)
                k -= (len + k) % x->mps;
            um_wr(c->m, o + 12 + (i << 2), a);
            len += k;
            usbx_adv(x, k);
            if ((uint16_t)(a + k) & 0xFFF)
                break;
        }
        ehci_td(c, dir | (x->setup && tog ? ET_DATA1 : 0), len,
                x->setup ? 1 : c->pm + EO_STOP);
        tog ^= (uint8_t)((len + x->mps - 1) / x->mps) & 1;
    }
    if (x->setup) {
        /* nach einer kurzen Antwort gleich zur Quittung */
        for (i = first; i < c->n; i++)
            um_wr(c->m, EOTD(i) + 4, c->pm + EOTD(c->n));
        ehci_td(c, (x->nseg && dir ? 0 : ET_IN) | ET_DATA1, 0, 1);
    }
    if (!c->n)
        return;
    o = EOTD(c->n - 1);
    um_wr(c->m, o, 1);
    um_wr(c->m, o + 8, um_rd(c->m, o + 8) | ET_IOC);
    ehci_hang(c, c->qi, c->pm, x->setup ? 0 : x->toggle);
    /* Klingel (IAAD) an der laufenden Liste: QEMU sieht damit sofort nach
       statt erst nach Millisekunden, verlangt aber, dass jemand quittiert */
    if ((uint16_t)eh_rd(c, EH_STS) & ES_ASS && (uint8_t)c->cmd & EC_ASE) {
        if (c->bell)
            eh_wr(c, EH_STS, 0x20);
        c->bell = 1;
        eh_wr(c, EH_CMD, c->cmd | EC_IAAD);
    }
}

/* 1 = noch nicht gestartet, gleich noch einmal */
static uint8_t ehci_go(struct ehci *c, struct usb_xfer *x)
{
    /* Die Liste haelt gerade an oder laeuft gerade los (ehci_idle) */
    if (!((uint8_t)c->cmd & EC_ASE) != !((uint16_t)eh_rd(c, EH_STS) & ES_ASS))
        return 1;
    c->qi = ehci_queue(c, x);
    if (!c->qi)
        return 1;
    c->x = x;
    x->at = 0;
    x->off = x->actual = 0;
    ehci_piece(c);
    ehci_list(c, EC_ASE, 1);
    return 0;
}

static uint8_t ehci_done(struct ehci *c)
{
    uint16_t i, o = EOQ(c->qi);
    uint32_t w;

    for (i = 0; i < c->n; i++) {
        w = um_rd(c->m, EOTD(i) + 8);
        if (w & ET_ACT) {
            if (c->bell && eh_rd(c, EH_STS) & 0x20) {   /* ohne Interrupt */
                eh_wr(c, EH_STS, 0x20);
                c->bell = 0;
            }
            c->prog = um_rd(c->q, o + 12) + (um_rd(c->q, o + 24) >> 16);
            return 0;
        }
        if (w & ET_HALT)
            return 1;
        if ((uint16_t)(w >> 16) & 0x7FFF) {     /* kurz                   */
            if (!c->x->setup)
                return 1;
            if (i < c->n - 2)
                i = c->n - 2;           /* weiter bei der Quittung        */
        }
    }
    return 1;
}

static void ehci_halt(struct ehci *c)
{
    c->late = 1;
    ehci_list(c, EC_ASE, 0);
}

static uint8_t ehci_still(struct ehci *c)
{
    if (c->late)
        return ehci_list(c, EC_ASE, 0);
    return (uint16_t)(((uint16_t)eh_rd(c, EH_FRINDEX) - c->frame) & 0x3FFF) >= 16;
}

static uint8_t ehci_end(struct ehci *c)
{
    struct usb_xfer *x = c->x;
    uint32_t w;
    uint16_t i, left, o = EOQ(c->qi);
    uint8_t late = c->late, cut = 0;

    c->late = 0;
    x->status = late ? UX_TIMEOUT : UX_OK;
    if (!c->n)
        return 0;
    if (!x->setup)
        x->toggle = (um_rd(c->q, o + 24) & ET_DATA1) != 0;
    for (i = 0; i < c->n; i++) {
        w = um_rd(c->m, EOTD(i) + 8);
        if (w & ET_ACT) {
            cut = 1;
            if (!late)                  /* Steuer: nach kurzer Antwort    */
                continue;
            /* angefangen: wie weit, steht in der Warteschlange */
            if (um_rd(c->q, o + 12) != c->pm + EOTD(i))
                break;
            w = um_rd(c->q, o + 24);
        }
        left = (uint16_t)(w >> 16) & 0x7FFF;
        if (!x->setup || (i && i < c->n - 1))
            x->actual += (uint16_t)um_rd(c->m, EOTD(i) + ET_SIZE) - left;
        if (w & ET_HALT && !(w & ET_ACT)) {
            x->status = w & ET_ERRS ? UX_ERR : UX_STALL;
            break;
        }
        if (left)
            cut = 1;
        if (cut && (late || !x->setup))
            break;
    }
    um_wr(c->q, o + 16, 1);
    if (late)
        um_wr(c->q, o + 24, 0);
    if (x->status || cut || x->setup || x->at >= x->nseg)
        return 0;
    ehci_piece(c);
    return 1;
}

/* --- Dauerauftraege ----------------------------------------------------- */

static void ehci_iarm(struct ehci *c, uint8_t k)
{
    struct usb_intr *t = &c->in[k];
    uint16_t o = EO_ITD + (k << 6);
    um_wr(c->m, o, 1);
    um_wr(c->m, o + 4, 1);
    um_wr(c->m, o + 12, t->buf);
    um_wr(c->m, o + 16, (t->buf & ~0xFFFUL) + 0x1000);
    um_wr(c->m, o + 8, ((uint32_t)t->len << 16) | ET_IOC | ET_CERR | ET_IN | ET_ACT);
    t->st = 1;
    ehci_hang(c, t->k, c->pm + o, t->tog);
}

/* Rahmen k, k + 8 ... auf w */
static void ehci_frames(struct ehci *c, uint8_t k, uint32_t w)
{
    uint16_t i;
    for (i = k; i < 1024; i += USBX_NINT)
        um_wr(c->fl, i << 2, w);
}

static uint8_t ehci_ion(struct ehci *c, const struct usb_xfer *x)
{
    uint8_t k = usbx_slot(c->in, 0), i;
    struct usb_intr *t = &c->in[k];
    uint16_t o, j;

    if (k == USBX_FULL)
        return k;
    if (!((uint8_t)c->cmd & EC_PSE) != !((uint16_t)eh_rd(c, EH_STS) & ES_PSS))
        return USBX_WAIT;
    for (i = 1; i < EHCI_NQH && c->key[i]; i++)
        ;
    if (i == EHCI_NQH)
        return USBX_FULL;
    c->key[i] = 0x81000000UL | x->addr; /* gehoert nicht zur anderen Liste */
    o = EOQ(i);
    for (j = 0; j < EHCI_QSZ; j += 4)
        um_wr(c->q, o + j, 0);
    um_wr(c->q, o, 1);
    um_wr(c->q, o + 4, ehci_word1(x, 1));
    um_wr(c->q, o + 8, ehci_word2(x, 1));
    t->len = (uint16_t)usbx_rest(x, x->mps);
    t->buf = x->seg->phys;
    t->tog = x->toggle;
    t->k = i;
    ehci_iarm(c, k);
    ehci_frames(c, k, (c->pq + o) | 2);
    ehci_list(c, EC_PSE, 1);
    return k;
}

static uint8_t ehci_inext(struct ehci *c)
{
    uint8_t k;
    uint32_t w;
    for (k = 0; k < USBX_NINT; k++) {
        if (c->in[k].st != 1)
            continue;
        w = um_rd(c->m, EO_ITD + (k << 6) + 8);
        if (w & ET_ACT)
            continue;
        c->in[k].st = 2;
        c->ilen = 0;
        if (w & ET_HALT)
            c->ist = w & ET_ERRS ? UX_ERR : UX_STALL;
        else {
            c->ist = UX_OK;
            c->ilen = c->in[k].len - ((uint16_t)(w >> 16) & 0x7FFF);
            c->in[k].tog = (um_rd(c->q, EOQ(c->in[k].k) + 24) & ET_DATA1) != 0;
        }
        break;
    }
    return k;
}

static uint8_t ehci_ioff(struct ehci *c, uint8_t k)
{
    uint8_t i;
    ehci_frames(c, k, 1);
    c->in[k].st = 0;
    c->key[c->in[k].k] = 0;
    c->frame = (uint16_t)eh_rd(c, EH_FRINDEX);
    for (i = 0; i < USBX_NINT && !c->in[i].st; i++)
        ;
    if (i == USBX_NINT)
        ehci_list(c, EC_PSE, 0);
    return c->in[k].tog;
}

/* --- Anschluesse -------------------------------------------------------- */

static uint16_t ehci_port(struct ehci *c, uint8_t n)
{
    uint16_t v = (uint16_t)eh_rd(c, EH_PORT + (n << 2));
    if (v & EP_OWNER)
        return UXP_OTHER | (v & 2 ? UXP_CHG : 0);
    return (v & 1 ? UXP_CONN : 0) | (v & 4 ? UXP_ENABLE | UXP_HIGH : 0) |
           (v & 2 ? UXP_CHG : 0) | (v & 0x10 ? UXP_OVERCUR : 0) |
           (v & 0x100 ? UXP_RESET : 0) | (v & 0x28 ? UXP_MISC : 0) |
           ((v & 0xC05) == 0x401 ? UXP_LOW : 0);
}

static void ehci_pset(struct ehci *c, uint8_t n, uint32_t clr, uint32_t set)
{
    uint32_t v = eh_rd(c, EH_PORT + (n << 2)) & ~EP_W1C;
    eh_wr(c, EH_PORT + (n << 2), (v & ~clr) | set);
}

static void ehci_pclr(struct ehci *c, uint8_t n) { ehci_pset(c, n, 0, EP_W1C); }
static void ehci_poff(struct ehci *c, uint8_t n) { ehci_pset(c, n, 4, 0); }

static void ehci_prst(struct ehci *c, uint8_t n, uint8_t on)
{
    if (on)
        ehci_pset(c, n, 4, 0x100);
    else
        ehci_pset(c, n, 0x100, 0);
}

/* nach dem Reset, oder statt dessen bei UXP_LOW: kein Geraet mit 480 MBit/s
   geht an den Begleiter. 1 = abgegeben */
static uint8_t ehci_pgive(struct ehci *c, uint8_t n)
{
    if (((uint8_t)eh_rd(c, EH_PORT + (n << 2)) & 5) != 1)
        return 0;
    ehci_pset(c, n, 0, EP_OWNER);
    return 1;
}

#endif
