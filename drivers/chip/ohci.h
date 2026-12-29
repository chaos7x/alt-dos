/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern OHCI: USB 1.1 von Compaq, OPTi, ALi, SiS, NEC, fuer
 * 6.x und 7.x. Aufruf: usb.h, Regeln: hw.h, docs/TREIBERKERN.md.
 *
 * Nach OpenHCI 1.0a. Alles liegt in einer Seite: vorn die HCCA, je ein
 * Endpunkt (ED) fuer Steuer- und Massenauftraege, der fuer jeden Auftrag neu
 * beschrieben wird, und acht fuer Dauerauftraege. Jeder vierte Rahmen laeuft
 * durch alle acht, die uebrigen nur durch die schnellen. Fertig ist ein
 * Auftrag, wenn der Kopf des ED auf dem leeren Schluss-TD steht oder der ED
 * anhaelt; die Liste der erledigten TDs sieht der Kern nicht an.
 *
 * Kurze Pakete: Massen-TDs ohne "Rounding", der Controller meldet dann Data
 * Underrun und haelt den ED an. Bei Steuerauftraegen und Dauerauftraegen ist
 * es erlaubt, so laeuft die Quittung gleich mit.
 *
 * Einrichten: r und m/pm (OHCI_PAGE Byte, auf 4 KB) setzen, ohci_there;
 *   ohci_take = 1: warten bis ohci_ours oder 1 s; ohci_stop, 50 ms;
 *   ohci_reset, warten bis ohci_ready (10 us); ohci_start -> ms, bis an den
 *   Anschluessen Strom ist; ohci_ints.
 * Anschluss: ohci_prst(c, n) dauert 10 ms (UXP_RESET), am Root-Hub fuenfmal
 *   nacheinander (USB 1.1 verlangt dort 50 ms).
 */
#ifndef CHIP_OHCI_H
#define CHIP_OHCI_H
#include "usb.h"

#define OHCI_PAGE   4096

#define OH_REV      0x00
#define OH_CTL      0x04                /* CBSR 3, PLE 4, IE 8, CLE 10h, BLE 20h,
                                           HCFS C0h (0 Reset, 80h laeuft), IR 100h */
#define OH_CMD      0x08                /* HCR 1, CLF 2, BLF 4, OCR 8     */
#define OH_ISTS     0x0C                /* WDH 2, SF 4, UE 10h, RHSC 40h, OC 40000000h */
#define OH_IEN      0x10
#define OH_IDIS     0x14
#define OH_HCCA     0x18
#define OH_CHEAD    0x20
#define OH_CCUR     0x24
#define OH_BHEAD    0x28
#define OH_BCUR     0x2C
#define OH_FMINT    0x34
#define OH_FMNUM    0x3C
#define OH_PSTART   0x40
#define OH_LSTH     0x44
#define OH_RHA      0x48                /* Anschluesse FFh, NPS 200h, POTPGT << 24 */
#define OH_RHS      0x50                /* LPSC 10000h: Strom fuer alle   */
#define OH_PORT     0x54                /* + 4 * n; lesen: CCS 1, PES 2, POCI 8,
        PRS 10h, PPS 100h, LSDA 200h, CSC 10000h, PESC 20000h ... PRSC 100000h;
        schreiben: 1 aus, 2 an, 10h Reset, 100h Strom, ab 10000h Merker weg */
#define OI_WDH      0x02
#define OI_RHSC     0x40
#define OI_MIE      0x80000000UL

#define OE_SKIP     0x4000UL
#define OE_LS       0x2000UL
#define OE_HALT     1                   /* im Kopf: angehalten            */
#define OE_CARRY    2                   /* im Kopf: Umschaltbit           */
#define OT_R        0x00040000UL        /* kuerzer ist kein Fehler        */
#define OT_OUT      0x00080000UL
#define OT_IN       0x00100000UL
#define OT_QUIET    0x00E00000UL        /* kein Interrupt                 */
#define OT_DATA0    0x02000000UL
#define OT_DATA1    0x03000000UL
#define OT_NEW      0xF0000000UL
#define OT_CC(w)    ((uint8_t)((w) >> 28))      /* 4 STALL, 9 kurz, ab 14 offen */

#define OO_CED      0x100
#define OO_BED      0x110
#define OO_IED      0x120
#define OO_SETUP    (OO_IED + USBX_NINT * 16)
#define OO_ITD      (OO_SETUP + 32)     /* je Dauerauftrag zwei, auf 32   */
#define OO_TD       (OO_ITD + USBX_NINT * 32)
#define OHCI_NTD    64                  /* dazu der leere Schluss-TD      */
#define OOTD(i)     (OO_TD + ((i) << 4))

struct ohci {
    HWREGS   r;
    HWMEM    m;
    uint32_t pm;
    uint8_t  nport;
    /* laufender Auftrag */
    struct usb_xfer *x;
    uint16_t ed, n;                     /* sein ED, Zahl der TDs          */
    uint32_t len;                       /* Bytes dieses Stuecks           */
    uint32_t prog;
    uint8_t  late;
    uint16_t frame;
    struct usb_intr in[USBX_NINT];      /* k: welcher der beiden TDs      */
    uint8_t  ist;
    uint16_t ilen;
};

static uint8_t ohci_there(struct ohci *c)
{
    return ((uint8_t)hm_rd32(c->r, OH_REV)) == 0x10;
}

/* dem BIOS (SMM) abnehmen; 1 = es hat ihn noch */
static uint8_t ohci_take(struct ohci *c)
{
    if (!(hm_rd32(c->r, OH_CTL) & 0x100))
        return 0;
    hm_wr32(c->r, OH_IEN, 0x40000000UL);
    hm_wr32(c->r, OH_CMD, 8);
    return 1;
}

static uint8_t ohci_ours(struct ohci *c)
{
    return !(hm_rd32(c->r, OH_CTL) & 0x100);
}

static uint8_t ohci_ports(struct ohci *c)
{
    uint8_t n = (uint8_t)hm_rd32(c->r, OH_RHA);
    return n > 15 ? 15 : n;
}

static void ohci_stop(struct ohci *c)
{
    hm_wr32(c->r, OH_IDIS, 0xFFFFFFFFUL);
    hm_wr32(c->r, OH_CTL, 0);           /* Reset auf der Leitung          */
}

static void ohci_reset(struct ohci *c)
{
    /* FMINT gehoert zum Controller, der Reset setzt es zurueck */
    c->len = hm_rd32(c->r, OH_FMINT) & 0x3FFF;
    hm_wr32(c->r, OH_CMD, 1);
}

static uint8_t ohci_ready(struct ohci *c)
{
    return !(hm_rd32(c->r, OH_CMD) & 1);
}

/* Listen anlegen, laufen lassen, Strom an. Muss innerhalb von 2 ms nach dem
   Reset kommen, sonst schlafen die Geraete ein -> ms bis zum ersten Zugriff */
static uint16_t ohci_start(struct ohci *c)
{
    uint16_t i, fi = (uint16_t)c->len, fs;
    uint32_t a;

    if (fi < 11000 || fi > 13000)
        fi = 11999;
    fs = fi - 210;
    for (i = 0; i < 32; i++)
        um_wr(c->m, i << 2, c->pm + OO_IED +
              (i & 3 ? (USBX_NINT - USBX_NFAST) << 4 : 0));
    for (i = 32; i < 64; i++)
        um_wr(c->m, i << 2, 0);
    for (i = 0; i < USBX_NINT; i++) {
        um_wr(c->m, OO_IED + (i << 4), OE_SKIP);
        um_wr(c->m, OO_IED + (i << 4) + 12,
              i + 1 < USBX_NINT ? c->pm + OO_IED + ((i + 1) << 4) : 0);
        c->in[i].st = 0;
    }
    um_wr(c->m, OO_CED, OE_SKIP);
    um_wr(c->m, OO_CED + 12, 0);
    um_wr(c->m, OO_BED, OE_SKIP);
    um_wr(c->m, OO_BED + 12, 0);
    c->x = 0;
    hm_wr32(c->r, OH_HCCA, c->pm);
    hm_wr32(c->r, OH_CHEAD, c->pm + OO_CED);
    hm_wr32(c->r, OH_CCUR, 0);
    hm_wr32(c->r, OH_BHEAD, c->pm + OO_BED);
    hm_wr32(c->r, OH_BCUR, 0);
    hm_wr32(c->r, OH_CTL, 0xBF);        /* laeuft, alle Listen, 4:1       */
    hm_wr32(c->r, OH_FMINT, (~hm_rd32(c->r, OH_FMINT) & 0x80000000UL) |
                            ((uint32_t)(fs / 7 * 6) << 16) | fi);
    hm_wr32(c->r, OH_PSTART, fi - fi / 10);
    hm_wr32(c->r, OH_LSTH, 0x628);
    hm_wr32(c->r, OH_ISTS, 0x7FFFFFFFUL);
    a = hm_rd32(c->r, OH_RHA);
    c->nport = ohci_ports(c);
    hm_wr32(c->r, OH_RHS, 0x10000UL);
    for (i = 0; i < c->nport; i++)
        hm_wr32(c->r, OH_PORT + (i << 2), 0x100);
    return (uint16_t)(uint8_t)(a >> 24) * 2;
}

/* port: auch melden, wenn an einem Anschluss etwas ist. Das meldet er nur
   einmal, bis zum naechsten Aufruf */
static void ohci_ints(struct ohci *c, uint8_t on, uint8_t port)
{
    if (on)
        hm_wr32(c->r, OH_IEN, OI_MIE | OI_WDH | (port ? OI_RHSC : 0));
    else
        hm_wr32(c->r, OH_IDIS, 0xFFFFFFFFUL);
}

static uint8_t ohci_irq(struct ohci *c)
{
    uint32_t s = hm_rd32(c->r, OH_ISTS) & hm_rd32(c->r, OH_IEN) & 0x7F;
    if (!s)
        return 0;
    if (s & OI_RHSC)
        hm_wr32(c->r, OH_IDIS, OI_RHSC);
    hm_wr32(c->r, OH_ISTS, s);
    return UI_DONE | (s & OI_RHSC ? UI_PORT : 0);
}

/* --- Steuer- und Massenauftraege --------------------------------------- */

static uint32_t ohci_ed(const struct usb_xfer *x)
{
    return x->addr | ((uint32_t)(x->ep & 15) << 7) |
           (x->speed == UX_LOW ? OE_LS : 0) | ((uint32_t)x->mps << 16);
}

/* Was von einem TD offen blieb */
static uint16_t ohci_rest(struct ohci *c, uint16_t o)
{
    uint32_t p = um_rd(c->m, o + 4), e = um_rd(c->m, o + 12);
    if (!p)
        return 0;
    if ((p ^ e) & ~0xFFFUL)
        return 0x1001 - ((uint16_t)p & 0xFFF) + ((uint16_t)e & 0xFFF);
    return (uint16_t)(e - p) + 1;
}

static void ohci_td(struct ohci *c, uint32_t w, uint32_t buf, uint16_t len)
{
    uint16_t o = OOTD(c->n);
    um_wr(c->m, o, w | OT_NEW);
    um_wr(c->m, o + 4, len ? buf : 0);
    um_wr(c->m, o + 8, c->pm + o + 16);
    um_wr(c->m, o + 12, len ? buf + len - 1 : 0);
    c->n++;
}

static void ohci_piece(struct ohci *c)
{
    struct usb_xfer *x = c->x;
    uint32_t dir, a;
    uint16_t k, i, o;
    uint8_t tog = 1;

    c->n = 0;
    c->len = 0;
    c->late = 0;
    c->ed = x->setup ? OO_CED : OO_BED;
    if (x->setup) {
        for (i = 0; i < 8; i++)
            hm_wr8(c->m, OO_SETUP + i, x->setup[i]);
        ohci_td(c, OT_QUIET | OT_DATA0, c->pm + OO_SETUP, 8);
    }
    dir = (x->setup ? x->setup[0] : x->ep) & 0x80 ? OT_IN : OT_OUT;
    while (x->at < x->nseg && c->n < OHCI_NTD - 1) {
        a = x->seg[x->at].phys + x->off;
        k = 0x2000 - ((uint16_t)a & 0xFFF);     /* hoechstens zwei Seiten */
        if (usbx_rest(x, k) < k)
            k = (uint16_t)usbx_rest(x, k);
        else if (x->off + k < x->seg[x->at].len)
            k -= k % x->mps;
        ohci_td(c, OT_QUIET | dir | (!x->setup ? 0 : tog ? OT_DATA1 | OT_R :
                                     OT_DATA0 | OT_R), a, k);
        tog ^= (uint8_t)((k + x->mps - 1) / x->mps) & 1;
        c->len += k;
        usbx_adv(x, k);
    }
    if (x->setup)
        ohci_td(c, (x->nseg && dir == OT_IN ? OT_OUT : OT_IN) | OT_DATA1, 0, 0);
    if (!c->n)
        return;
    o = OOTD(c->n - 1);
    um_wr(c->m, o, um_rd(c->m, o) & ~OT_QUIET);
    o = c->ed;
    um_wr(c->m, o, OE_SKIP);
    um_wr(c->m, o + 8, (c->pm + OO_TD) | (!x->setup && x->toggle ? OE_CARRY : 0));
    um_wr(c->m, o + 4, c->pm + OOTD(c->n));
    um_wr(c->m, o, ohci_ed(x));
    hm_wr32(c->r, OH_CMD, x->setup ? 2 : 4);
}

static uint8_t ohci_go(struct ohci *c, struct usb_xfer *x)
{
    c->x = x;
    x->at = 0;
    x->off = x->actual = 0;
    ohci_piece(c);
    return 0;
}

static uint8_t ohci_done(struct ohci *c)
{
    uint32_t h;
    if (!c->n)
        return 1;
    h = um_rd(c->m, c->ed + 8);
    if (h & OE_HALT || (h & ~15UL) == um_rd(c->m, c->ed + 4))
        return 1;
    h &= ~15UL;
    c->prog = h + um_rd(c->m, OO_TD + (uint16_t)(h - c->pm - OO_TD) + 4);
    return 0;
}

static void ohci_halt(struct ohci *c)
{
    c->late = 1;
    um_wr(c->m, c->ed, um_rd(c->m, c->ed) | OE_SKIP);
    c->frame = (uint16_t)hm_rd32(c->r, OH_FMNUM);
}

static uint8_t ohci_still(struct ohci *c)
{
    return (uint16_t)((uint16_t)hm_rd32(c->r, OH_FMNUM) - c->frame) >= 2;
}

static uint8_t ohci_end(struct ohci *c)
{
    struct usb_xfer *x = c->x;
    uint16_t i;
    uint8_t cc, late = c->late;

    c->late = 0;
    x->status = late ? UX_TIMEOUT : UX_OK;
    if (!c->n)
        return 0;
    um_wr(c->m, c->ed, OE_SKIP);
    if (!x->setup)
        x->toggle = (um_rd(c->m, c->ed + 8) & OE_CARRY) != 0;
    for (i = 0; i < c->n; i++) {
        cc = OT_CC(um_rd(c->m, OOTD(i)));
        if (cc && cc != 9 && cc < 14)
            x->status = cc == 4 ? UX_STALL : UX_ERR;
        if (x->setup && (!i || i == c->n - 1))
            continue;                   /* SETUP und Quittung             */
        c->len -= ohci_rest(c, OOTD(i));
        if (cc)                         /* kurz, Fehler oder offen        */
            x->at = x->nseg;
    }
    x->actual += c->len;
    if (x->status || x->setup || x->at >= x->nseg)
        return 0;
    ohci_piece(c);
    return 1;
}

/* --- Dauerauftraege ----------------------------------------------------- */

static void ohci_iarm(struct ohci *c, uint8_t k)
{
    struct usb_intr *t = &c->in[k];
    uint16_t base = OO_ITD + (k << 5), v = base + (t->k << 4),
             o = base + ((t->k ^ 1) << 4), ed = OO_IED + (k << 4);
    uint32_t h;

    um_wr(c->m, o + 8, 0);
    um_wr(c->m, v, OT_NEW | OT_IN | OT_R);
    um_wr(c->m, v + 4, t->buf);
    um_wr(c->m, v + 8, c->pm + o);
    um_wr(c->m, v + 12, t->buf + t->len - 1);
    t->st = 1;
    um_wr(c->m, ed + 4, c->pm + o);     /* ab jetzt gilt er               */
    h = um_rd(c->m, ed + 8);
    if (h & OE_HALT)                    /* nach einem Fehler              */
        um_wr(c->m, ed + 8, (c->pm + v) | (h & OE_CARRY));
}

static uint8_t ohci_ion(struct ohci *c, const struct usb_xfer *x)
{
    uint8_t k = usbx_slot(c->in, x->fast);
    struct usb_intr *t = &c->in[k];
    uint16_t ed = OO_IED + (k << 4);
    if (k == USBX_FULL)
        return k;
    t->len = (uint16_t)usbx_rest(x, x->mps);
    t->buf = x->seg->phys;
    t->k = 0;
    um_wr(c->m, ed, OE_SKIP);
    um_wr(c->m, ed + 4, c->pm + OO_ITD + (k << 5));
    um_wr(c->m, ed + 8, (c->pm + OO_ITD + (k << 5)) | (x->toggle ? OE_CARRY : 0));
    ohci_iarm(c, k);
    um_wr(c->m, ed, ohci_ed(x));
    return k;
}

static uint8_t ohci_inext(struct ohci *c)
{
    uint8_t k, cc;
    uint16_t o, ed;
    uint32_t h;
    for (k = 0; k < USBX_NINT; k++) {
        if (c->in[k].st != 1)
            continue;
        ed = OO_IED + (k << 4);
        h = um_rd(c->m, ed + 8);
        if (!(h & OE_HALT) && (h & ~15UL) != um_rd(c->m, ed + 4))
            continue;
        o = OO_ITD + (k << 5) + (c->in[k].k << 4);
        c->in[k].st = 2;
        c->in[k].k ^= 1;
        c->in[k].tog = ((uint8_t)h & OE_CARRY) != 0;
        cc = OT_CC(um_rd(c->m, o));
        c->ist = !cc || cc == 9 ? UX_OK : cc == 4 ? UX_STALL : UX_ERR;
        c->ilen = c->ist ? 0 : c->in[k].len - ohci_rest(c, o);
        break;
    }
    return k;
}

static uint8_t ohci_ioff(struct ohci *c, uint8_t k)
{
    uint16_t ed = OO_IED + (k << 4);
    um_wr(c->m, ed, um_rd(c->m, ed) | OE_SKIP);
    c->in[k].st = 0;
    c->frame = (uint16_t)hm_rd32(c->r, OH_FMNUM);
    return (um_rd(c->m, ed + 8) & OE_CARRY) != 0;
}

/* --- Anschluesse -------------------------------------------------------- */

static uint16_t ohci_port(struct ohci *c, uint8_t n)
{
    uint32_t v = hm_rd32(c->r, OH_PORT + (n << 2));
    return (v & 1 ? UXP_CONN : 0) | (v & 2 ? UXP_ENABLE : 0) |
           (v & 0x10000UL ? UXP_CHG : 0) | (v & 0x200 ? UXP_LOW : 0) |
           (v & 0x10 ? UXP_RESET : 0) | (v & 8 ? UXP_OVERCUR : 0) |
           (v & 0x1E0000UL ? UXP_MISC : 0);
}

static void ohci_pclr(struct ohci *c, uint8_t n)
{
    hm_wr32(c->r, OH_PORT + (n << 2), 0x1F0000UL);
}

static void ohci_poff(struct ohci *c, uint8_t n)
{
    hm_wr32(c->r, OH_PORT + (n << 2), 1);
}

static void ohci_prst(struct ohci *c, uint8_t n)
{
    hm_wr32(c->r, OH_PORT + (n << 2), 0x100000UL);      /* alter Merker   */
    hm_wr32(c->r, OH_PORT + (n << 2), 0x10);
}

#endif
