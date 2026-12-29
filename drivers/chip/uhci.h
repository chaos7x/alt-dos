/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern UHCI: USB 1.1 von Intel (PIIX3 bis ICH) und VIA, fuer
 * 6.x und 7.x. Aufruf: usb.h, Regeln: hw.h, docs/TREIBERKERN.md.
 *
 * Nach dem UHCI Design Guide 1.1 (Intel). Eine Seite Rahmenliste, eine mit
 * allem anderen: acht Ketten (QH) fuer Dauerauftraege, dahinter die eine fuer
 * Steuer- und Massenauftraege, je Paket ein Eintrag (TD). Jeder achte Rahmen
 * laeuft durch alle acht, die uebrigen nur durch die schnellen.
 *
 * Einrichten: io, fl/pfl und m/pm (je UHCI_PAGE Byte, auf 4 KB) setzen,
 *   uhci_stop, warten bis uhci_off oder 20 ms; uhci_bus(c, 1), ab 10 ms,
 *   uhci_bus(c, 0), 10 ms; uhci_reset, warten bis uhci_ready; uhci_start;
 *   uhci_ints(c, 1).
 * Anschluss: uhci_prst(c, n, 1), 50 ms, uhci_prst(c, n, 0), dann uhci_pen in
 *   Abstaenden, bis es 1 liefert (hoechstens zehnmal).
 */
#ifndef CHIP_UHCI_H
#define CHIP_UHCI_H
#include "usb.h"

#define UHCI_PAGE   4096
#define UHCI_LEGSUP 0xC0                /* PCI: 8F00h = BIOS-Nachbildung aus,
                                           2000h = INTx an die Leitung    */

#define UH_CMD      0x00                /* RS 1, HCRESET 2, GRESET 4, CF 40h, MAXP 80h */
#define UH_STS      0x02                /* INT 1, ERR 2, RD 4, HSE 8, HCPE 10h, HCH 20h */
#define UH_INTR     0x04
#define UH_FRNUM    0x06
#define UH_FRBASE   0x08
#define UH_SOF      0x0C
#define UH_PORT     0x10                /* + 2 * n: CCS 1, CSC 2 (w1c), PE 4,
                                           PEC 8 (w1c), LSDA 100h, PR 200h */
#define UH_PRW      0x1244              /* bleiben beim Schreiben stehen  */

#define UT_ACT      0x00800000UL
#define UT_STALL    0x00400000UL
#define UT_ERRS     0x00760000UL        /* Stall, Puffer, Babble, CRC/Zeit, Bitstuff */
#define UT_IOC      0x01000000UL
#define UT_LS       0x04000000UL
#define UT_CERR     0x18000000UL
#define UT_SPD      0x20000000UL
#define UP_SETUP    0x2D
#define UP_IN       0x69
#define UP_OUT      0xE1

/* zweite Seite */
#define UO_QH       0x000               /* Steuer- und Massenauftraege    */
#define UO_IQH      0x010
#define UO_ITD      (UO_IQH + USBX_NINT * 16)
#define UO_SETUP    (UO_ITD + USBX_NINT * 16)
#define UO_TD       (UO_SETUP + 16)
#define UHCI_NTD    ((UHCI_PAGE - UO_TD) / 16)
#define UOTD(i)     (UO_TD + ((i) << 4))

struct uhci {
    hwreg_t  io;
    HWMEM    fl;
    HWMEM    m;
    uint32_t pfl, pm;
    uint8_t  nport;
    /* laufender Auftrag */
    struct usb_xfer *x;
    uint16_t at, n;                     /* TDs: fertig, insgesamt         */
    uint16_t prog;
    uint8_t  late;                      /* Frist abgelaufen               */
    uint8_t  tog;                       /* Umschaltbit und Bytes, wenn    */
    uint16_t len;                       /* dieses Stueck ganz durchgeht   */
    uint8_t  full;                      /* 1 = ging ganz durch, 2 = Antwort war kurz */
    uint16_t frame;                     /* angehalten in diesem Rahmen    */
    /* Dauerauftraege */
    struct usb_intr in[USBX_NINT];
    uint8_t  ist;
    uint16_t ilen;
};

static void uhci_stop(struct uhci *c)
{
    hw_wr16(c->io, UH_INTR, 0);
    hw_wr16(c->io, UH_CMD, 0);
}

static uint8_t uhci_off(struct uhci *c)
{
    return (hw_rd16(c->io, UH_STS) & 0x20) != 0;
}

static void uhci_bus(struct uhci *c, uint8_t on)
{
    hw_wr16(c->io, UH_CMD, on ? 4 : 0);
}

static void uhci_reset(struct uhci *c)
{
    hw_wr16(c->io, UH_CMD, 2);
}

static uint8_t uhci_ready(struct uhci *c)
{
    return !(hw_rd16(c->io, UH_CMD) & 2);
}

static uint8_t uhci_ports(struct uhci *c)
{
    uint16_t v;
    uint8_t i;
    for (i = 0; i < 8; i++) {
        v = hw_rd16(c->io, UH_PORT + 2 * i);
        if (!(v & 0x80) || v == 0xFFFF)
            break;
    }
    return i;
}

/* Listen anlegen und laufen lassen */
static void uhci_start(struct uhci *c)
{
    uint16_t i;
    uint32_t a = (c->pm + UO_IQH) | 2, f = a + ((USBX_NINT - USBX_NFAST) << 4);

    for (i = 0; i < 1024; i++)
        um_wr(c->fl, i << 2, i & 7 ? f : a);
    um_wr(c->m, UO_QH, 1);
    um_wr(c->m, UO_QH + 4, 1);
    for (i = 0; i < USBX_NINT; i++) {
        um_wr(c->m, UO_IQH + (i << 4),
              i + 1 < USBX_NINT ? a + ((i + 1) << 4) : (c->pm + UO_QH) | 2);
        um_wr(c->m, UO_IQH + (i << 4) + 4, 1);
        c->in[i].st = 0;
    }
    c->x = 0;
    hw_wr32(c->io, UH_FRBASE, c->pfl);
    hw_wr16(c->io, UH_FRNUM, 0);
    hw_wr8(c->io, UH_SOF, 64);
    hw_wr16(c->io, UH_STS, 0x3F);
    hw_wr16(c->io, UH_CMD, 0xC1);       /* RS, CF, Pakete bis 64 Byte     */
    c->nport = uhci_ports(c);
}

static void uhci_ints(struct uhci *c, uint8_t on)
{
    hw_wr16(c->io, UH_INTR, on ? 0x0D : 0);     /* Fehler, fertig, kurz   */
}

static uint8_t uhci_irq(struct uhci *c)
{
    uint16_t s = hw_rd16(c->io, UH_STS) & 0x1F;
    if (s)
        hw_wr16(c->io, UH_STS, s);
    return s ? UI_DONE : 0;
}

/* --- Steuer- und Massenauftraege --------------------------------------- */

static uint32_t uhci_tok(const struct usb_xfer *x, uint8_t pid, uint8_t tog,
                         uint16_t len)
{
    return ((uint32_t)((len - 1) & 0x7FF) << 21) | ((uint32_t)tog << 19) |
           ((uint32_t)(x->ep & 15) << 15) |
           ((uint32_t)x->addr << 8) | pid;
}

static uint16_t uhci_len(uint32_t w)    /* Laenge 0 steht als 7FFh        */
{
    return ((uint16_t)w + 1) & 0x7FF;
}

static void uhci_td(struct uhci *c, uint32_t w, uint32_t tok, uint32_t buf)
{
    uint16_t o = UOTD(c->n);
    um_wr(c->m, o, (c->pm + o + 16) | 4);       /* erst in die Tiefe      */
    um_wr(c->m, o + 8, tok);
    um_wr(c->m, o + 12, buf);
    um_wr(c->m, o + 4, w | UT_ACT | UT_CERR);
    c->n++;
}

/* das naechste Stueck von x, so viel in die Seite passt */
static void uhci_piece(struct uhci *c)
{
    struct usb_xfer *x = c->x;
    uint32_t ls = x->speed == UX_LOW ? UT_LS : 0;
    uint32_t w, tok, buf, l;
    uint8_t pid, tog = x->toggle, i;
    uint16_t k, o, n;
    HWMEM m;

    c->at = c->n = c->len = 0;
    c->late = c->full = 0;
    if (x->setup) {
        for (i = 0; i < 8; i++)
            hm_wr8(c->m, UO_SETUP + i, x->setup[i]);
        uhci_td(c, ls, uhci_tok(x, UP_SETUP, 0, 8), c->pm + UO_SETUP);
        tog = 1;
    }
    pid = (x->setup ? x->setup[0] : x->ep) & 0x80 ? UP_IN : UP_OUT;
    /* je Paket nur, was sich aendert: 64 Pakete muessen in einem Rahmen
       stehen, sonst verliert jeder Auftrag einen */
    w = ls | (pid == UP_IN ? UT_SPD : 0) | UT_ACT | UT_CERR;
    for (n = c->n; x->at < x->nseg; x->at++, x->off = 0) {
        tok = uhci_tok(x, pid, tog, x->mps);
        buf = x->seg[x->at].phys + x->off;
        l = x->seg[x->at].len - x->off;
        while (l && n < UHCI_NTD - 1) {
            k = x->mps;
            if (l < k) {
                k = (uint16_t)l;
                tok = uhci_tok(x, pid, tog, k);
            }
            m = c->m + UOTD(n);
            n++;
            um_wr(m, 0, (c->pm + UOTD(n)) | 4);         /* erst in die Tiefe */
            um_wr(m, 8, tok);
            um_wr(m, 12, buf);
            um_wr(m, 4, w);
            tok ^= 0x80000UL;
            tog ^= 1;
            c->len += k;
            buf += k;
            l -= k;
        }
        if (l) {
            x->off = x->seg[x->at].len - l;
            break;
        }
    }
    c->n = n;
    c->tog = tog;
    if (x->setup)
        uhci_td(c, ls, uhci_tok(x, x->nseg && pid == UP_IN ? UP_OUT : UP_IN, 1, 0), 0);
    if (!c->n)
        return;
    o = UOTD(c->n - 1);
    um_wr(c->m, o, 1);
    um_wr(c->m, o + 4, um_rd(c->m, o + 4) | UT_IOC);
    um_wr(c->m, UO_QH + 4, c->pm + UO_TD);
}

static uint8_t uhci_go(struct uhci *c, struct usb_xfer *x)
{
    c->x = x;
    x->at = 0;
    x->off = x->actual = 0;
    uhci_piece(c);
    return 0;
}

static uint8_t uhci_done(struct uhci *c)
{
    uint32_t w;
    uint16_t o;

    /* Kette am Ende: alles ohne Fehler und in voller Laenge angekommen */
    if (um_rd(c->m, UO_QH + 4) & 1) {
        if (!c->full)
            c->full = 1;
        c->prog += c->n - c->at;
        c->at = c->n;
        return 1;
    }
    for (; c->at < c->n; c->at++, c->prog++) {
        o = UOTD(c->at);
        w = um_rd(c->m, o + 4);
        if (w & UT_ACT)
            return 0;
        if (w & UT_ERRS)
            return 1;
        /* kuerzer als gefragt: der Controller bleibt auf diesem TD stehen */
        if (uhci_len(w) < uhci_len(um_rd(c->m, o + 8) >> 21)) {
            if (!c->x->setup || c->at + 1 >= c->n)
                return 1;
            c->at = c->n - 2;           /* nur noch die Quittung          */
            c->full = 2;
            um_wr(c->m, UO_QH + 4, c->pm + UOTD(c->n - 1));
        }
    }
    return 1;
}

static void uhci_halt(struct uhci *c)
{
    c->late = 1;
    um_wr(c->m, UO_QH + 4, 1);
    c->frame = hw_rd16(c->io, UH_FRNUM);
}

/* Der Rahmen, in dem angehalten wurde, ist durch. Setzte der Controller die
   Kette dabei selbst weiter, noch einmal. Ein stehender zaehlt nicht mehr:
   die Huelle wartet hoechstens 20 ms */
static uint8_t uhci_still(struct uhci *c)
{
    if (((hw_rd16(c->io, UH_FRNUM) - c->frame) & 0x3FF) < 2)
        return 0;
    if (!c->late || um_rd(c->m, UO_QH + 4) & 1)
        return 1;
    uhci_halt(c);
    return 0;
}

static uint8_t uhci_end(struct uhci *c)
{
    struct usb_xfer *x = c->x;
    uint32_t w, t;
    uint16_t i, k;
    uint8_t cut = 0, late = c->late;

    um_wr(c->m, UO_QH + 4, 1);
    x->status = late ? UX_TIMEOUT : UX_OK;
    c->late = 0;
    if (c->full == 1) {                      /* der uebliche Fall              */
        x->actual += c->len;
        if (!x->setup)
            x->toggle = c->tog;
    } else for (i = 0; i < c->n; i++) {
        w = um_rd(c->m, UOTD(i) + 4);
        if (w & UT_ACT) {               /* Steuer: hinter kurzer Antwort  */
            cut = 1;
            if (x->setup && !late)
                continue;
            break;
        }
        if (w & UT_ERRS) {
            x->status = w & UT_STALL ? UX_STALL : UX_ERR;
            break;
        }
        if (x->setup && (!i || i == c->n - 1))
            continue;
        t = um_rd(c->m, UOTD(i) + 8);
        k = uhci_len(w);
        x->actual += k;
        x->toggle = !(uint8_t)(t >> 19 & 1);
        if (k < uhci_len(t >> 21))
            cut = 1;
    }
    if (x->status || cut || x->setup || x->at >= x->nseg)
        return 0;
    uhci_piece(c);
    return 1;
}

/* --- Dauerauftraege ----------------------------------------------------- */

static void uhci_iarm(struct uhci *c, uint8_t k)
{
    struct usb_intr *t = &c->in[k];
    uint16_t o = UO_ITD + (k << 4);
    um_wr(c->m, o, 1);
    um_wr(c->m, o + 8, t->w | ((uint32_t)t->tog << 19));
    um_wr(c->m, o + 12, t->buf);
    um_wr(c->m, o + 4, (t->k ? UT_LS : 0) | UT_ACT | UT_CERR | UT_IOC);
    t->st = 1;
    um_wr(c->m, UO_IQH + (k << 4) + 4, c->pm + o);
}

static uint8_t uhci_ion(struct uhci *c, const struct usb_xfer *x)
{
    uint8_t k = usbx_slot(c->in, x->fast);
    struct usb_intr *t = &c->in[k];
    if (k == USBX_FULL)
        return k;
    t->len = (uint16_t)usbx_rest(x, x->mps);
    t->buf = x->seg->phys;
    t->tog = x->toggle;
    t->k = x->speed == UX_LOW;
    t->w = uhci_tok(x, UP_IN, 0, t->len);
    uhci_iarm(c, k);
    return k;
}

static uint8_t uhci_inext(struct uhci *c)
{
    uint8_t k;
    uint32_t w;
    for (k = 0; k < USBX_NINT; k++) {
        if (c->in[k].st != 1)
            continue;
        w = um_rd(c->m, UO_ITD + (k << 4) + 4);
        if (w & UT_ACT)
            continue;
        c->in[k].st = 2;
        c->ilen = 0;
        c->ist = w & UT_STALL ? UX_STALL : w & UT_ERRS ? UX_ERR : UX_OK;
        if (c->ist)                     /* die Kette zeigt noch darauf    */
            um_wr(c->m, UO_IQH + (k << 4) + 4, 1);
        else {
            c->ilen = uhci_len(w);
            c->in[k].tog ^= 1;
        }
        break;
    }
    return k;
}

static uint8_t uhci_ioff(struct uhci *c, uint8_t k)
{
    um_wr(c->m, UO_IQH + (k << 4) + 4, 1);
    c->in[k].st = 0;
    c->frame = hw_rd16(c->io, UH_FRNUM);
    return c->in[k].tog;
}

/* --- Anschluesse -------------------------------------------------------- */

static uint16_t uhci_port(struct uhci *c, uint8_t n)
{
    uint16_t v = hw_rd16(c->io, UH_PORT + 2 * n);
    return (v & 1 ? UXP_CONN : 0) | (v & 4 ? UXP_ENABLE : 0) |
           (v & 2 ? UXP_CHG : 0) | (v & 0x100 ? UXP_LOW : 0) |
           (v & 0x200 ? UXP_RESET : 0) | (v & 8 ? UXP_MISC : 0);
}

static void uhci_pset(struct uhci *c, uint8_t n, uint16_t clr, uint16_t set)
{
    uint16_t v = hw_rd16(c->io, UH_PORT + 2 * n) & UH_PRW;
    hw_wr16(c->io, UH_PORT + 2 * n, (v & ~clr) | set);
}

static void uhci_pclr(struct uhci *c, uint8_t n) { uhci_pset(c, n, 0, 0x0A); }
static void uhci_poff(struct uhci *c, uint8_t n) { uhci_pset(c, n, 4, 0); }

static void uhci_prst(struct uhci *c, uint8_t n, uint8_t on)
{
    if (on)
        uhci_pset(c, n, 4, 0x200);
    else
        uhci_pset(c, n, 0x200, 0);
}

/* einschalten; 1 = ist an oder leer */
static uint8_t uhci_pen(struct uhci *c, uint8_t n)
{
    uint16_t v = hw_rd16(c->io, UH_PORT + 2 * n);
    if (!(v & 1) || (v & 0x0C) == 4)
        return 1;
    uhci_pset(c, n, 0, 0x0C);
    return 0;
}

#endif
