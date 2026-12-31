/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern NVMe (PCI-Klasse 01/08/02: SSDs am PCI-Express-Bus,
 * VMware, QEMU) fuer 6.x und 7.x. Regeln: hw.h, docs/TREIBERKERN.md.
 *
 * Nach der NVM-Express-Spezifikation 1.4, hervorgegangen aus dem Treiber der
 * 7.x. Auftraege stehen in einer Schlange im Speicher, Antworten in einer
 * zweiten; ein Schreiben ins Register ("Klingel") sagt der Karte, wie weit
 * beide sind. Ein Paar Schlangen fuer die Verwaltung, eins fuer Daten, ein
 * Auftrag zur Zeit.
 *
 * Puffer (NV_BYTES, auf 4 KB ausgerichtet), je eine Seite: Auftraege der
 * Verwaltung und Seitenliste, Antworten dazu, Datenauftraege, Antworten.
 *
 * Ablauf: nv_init (0 = brauchbar), dann nv_start und nv_step, bis es nicht
 * mehr 0 liefert. Vor jedem nv_step wartet die Huelle c->pause ms und loescht
 * es; dazwischen ruft sie nv_irq. nv_go startet einen Auftrag, nv_irq holt Antworten ab (Interrupts
 * gesperrt rufen, auch ohne Interrupt erlaubt), nv_done sagt, ob er fertig
 * ist. Ausschalten: nv_bye, bis nv_gone 1 liefert, dann nv_stop, bis
 * nv_stopped 1 liefert: erst danach gehoert der Puffer wieder dem Rechner.
 */
#ifndef CHIP_NVME_H
#define CHIP_NVME_H
#include "hw.h"

#ifndef NV_SEGS
#define NV_SEGS     1                   /* Speicherstuecke, 7.x: mehr     */
#endif

#define NV_REGS     0x2000              /* Bytes Registerfenster (BAR 0)  */
#define NV_BYTES    0x4000
#define NV_INFO     0x2000              /* Seite der Datenauftraege: solange
                                           keiner laeuft, Platz fuer NV_IDENT */

/* Register */
#define NV_CAP      0x00
#define NV_VS       0x08
#define NV_INTMS    0x0C                /* Interrupts sperren             */
#define NV_INTMC    0x10                /* ... und freigeben              */
#define NV_CC       0x14
#define NV_CSTS     0x1C
#define NV_AQA      0x24
#define NV_ASQ      0x28
#define NV_ACQ      0x30
#define NV_BELL     0x1000

#define NVC_EN      1UL
#define NVC_ON      (NVC_EN | 6UL << 16 | 4UL << 20)    /* 64 und 16 Byte */
#define NVC_BYE     (1UL << 14)
#define NVC_BYES    (3UL << 14)
#define NVS_RDY     1UL
#define NVS_FAIL    2UL
#define NVS_BYE     0x0CUL
#define NVS_GONE    0x08UL

#define NV_ENT      8                   /* Eintraege je Schlange          */
#define NV_LIST     0x800               /* Seitenliste, 256 Eintraege     */
#define NV_L(c, o)  (*(volatile uint32_t HWPTR)((c)->mem + (o)))

/* Auftraege: op, rc */
#define NV_READ     2                   /* wie im Datenauftrag            */
#define NV_WRITE    1
#define NV_FLUSH    0
#define NV_IDENT    6                   /* Auskunft, 4096 Byte: lba = NVI_* */
#define NVI_NS      0                   /* Namensraum nsid                */
#define NVI_CTRL    1                   /* Karte                          */
#define NVI_LIST    2                   /* Nummern hinter nsid            */

#define NV_OK       0
#define NV_BUSY     1                   /* gleich noch einmal versuchen   */
#define NV_RO       2                   /* schreibgeschuetzt              */
#define NV_NOCMD    3                   /* kennt den Befehl nicht         */
#define NV_FAIL     4

struct nv_req {
    uint8_t  op, ns;
    uint8_t  rc;                        /* Ergebnis NV_OK ...             */
    uint16_t st;                        /* Status der Karte dazu          */
    uint16_t cnt;                       /* Sektoren                       */
    uint32_t nsid;
    uint32_t lba, lbahi;
    /* nur das erste Stueck darf mitten in einer Seite beginnen, nur das
       letzte darf mitten in einer enden; Adressen durch 4 teilbar        */
    struct { uint32_t phys, len; } seg[NV_SEGS];
};

struct nv {
    HWREGS   reg;
    HWMEM    mem;
    uint32_t phys;
    uint32_t to;                        /* ms, bis sie bereit sein muss   */
    uint16_t pause;
    uint8_t  slow;                      /* setzt die Huelle, nv_quirk     */
    uint8_t  on;                        /* Interrupts erwuenscht          */
    uint8_t  shift;                     /* Abstand der Klingeln           */
    uint8_t  state;
    struct {
        uint8_t  tail, head, phase, live;
    } q[2];                             /* Verwaltung, Daten              */
    uint8_t  cur;                       /* Schlange des Auftrags          */
    volatile uint8_t fin;               /* Antwort ist da                 */
    uint16_t id, st;
};

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif
/* Diese Karten stolpern, wenn man nach dem Abschalten gleich nachsieht (die
   Liste fuehrt Linux): Seagate Nytro, HGST/WD SN200, Memblaze, Samsung
   PM1725 */
static uint8_t nv_quirk(uint16_t ven, uint16_t dev)
{
    return (ven == 0x1BB1 && dev == 0x0100) ||
           (ven == 0x1C58 && (dev == 0x0003 || dev == 0x0023)) ||
           (ven == 0x1C5F && dev == 0x0540) ||
           (ven == 0x144D && (dev == 0xA821 || dev == 0xA822));
}

/* Taugt sie? Seiten zu 4 KB, der uebliche Befehlssatz, Klingeln im Fenster */
static uint8_t nv_init(struct nv *c)
{
    uint32_t lo = hm_rd32(c->reg, NV_CAP), hi = hm_rd32(c->reg, NV_CAP + 4);
    uint16_t t = (uint16_t)(lo >> 24);
    c->q[0].live = c->q[1].live = 0;
    c->on = c->slow = 0;
    c->pause = 0;
    c->id = 0;
    c->shift = (uint8_t)((hi & 15) + 2);
    c->to = hw_mul16(t, 500) + 500;
    if ((lo & hi) == 0xFFFFFFFFUL || (hi >> 16 & 15) || !(hi >> 5 & 1) ||
        c->shift > 10 || (uint16_t)lo < NV_ENT - 1)
        return 1;
    hm_wr32(c->reg, NV_INTMS, 0xFFFFFFFFUL);
    return 0;
}

#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

static void nv_bell(struct nv *c, uint8_t n, uint8_t v)
{
    hm_wr32(c->reg, NV_BELL + ((uint16_t)n << c->shift), (uint32_t)v);
}

static void nv_ring(struct nv *c, uint8_t k)    /* leere Schlangen        */
{
    uint16_t i, o = (k ? 0x3000 : 0x1000);
    for (i = 0; i < NV_ENT * 16; i += 4)
        NV_L(c, o + i) = 0;
    c->q[k].tail = c->q[k].head = 0;
    c->q[k].phase = 1;
    c->q[k].live = 1;
}

static void nv_stop(struct nv *c)
{
    hm_wr32(c->reg, NV_INTMS, 0xFFFFFFFFUL);
    hm_wr32(c->reg, NV_CC, hm_rd32(c->reg, NV_CC) & ~NVC_EN);
    if (c->slow)
        c->pause = 2300;
    c->state = 1;
}

static uint8_t nv_stopped(struct nv *c)
{
    return !(hm_rd32(c->reg, NV_CSTS) & NVS_RDY);
}

/* Aus und wieder an, mit leeren Schlangen: beim Start und nach einem
   Auftrag, auf den keine Antwort kam */
static void nv_start(struct nv *c)
{
    c->q[0].live = c->q[1].live = 0;
    c->pause = 0;
    c->state = 0;
}

/* Auftrag vorn in Schlange k: Wort 0 bis 15 stehen schon, ohne Nummer */
static void nv_ask(struct nv *c, uint8_t k)
{
    uint16_t o = (k ? 0x2000 : 0) + ((uint16_t)c->q[k].tail << 6);
    c->id++;
    NV_L(c, o) |= (uint32_t)c->id << 16;
    if (++c->q[k].tail == NV_ENT)
        c->q[k].tail = 0;
    c->cur = k;
    c->fin = 0;
    nv_bell(c, k << 1, c->q[k].tail);
}

static uint16_t nv_slot(struct nv *c, uint8_t k)    /* genullter Eintrag  */
{
    uint16_t i, o = (k ? 0x2000 : 0) + ((uint16_t)c->q[k].tail << 6);
    for (i = 0; i < 64; i += 4)
        NV_L(c, o + i) = 0;
    return o;
}

static int nv_step(struct nv *c)        /* 0 laeuft, 1 bereit, 2 Fehler   */
{
    uint32_t s = hm_rd32(c->reg, NV_CSTS);
    uint16_t o;

    if (s == 0xFFFFFFFFUL)
        return 2;
    switch (c->state) {
    case 0:                             /* mitten im Anlaufen darf man sie
                                           nicht abschalten               */
        if ((hm_rd32(c->reg, NV_CC) & NVC_EN) && !(s & (NVS_RDY | NVS_FAIL)))
            return 0;
        nv_stop(c);
        return 0;
    case 1:
        if (s & NVS_RDY)
            return 0;
        nv_ring(c, 0);
        hm_wr32(c->reg, NV_AQA, (uint32_t)(NV_ENT - 1) << 16 | (NV_ENT - 1));
        hm_wr32(c->reg, NV_ASQ, c->phys);
        hm_wr32(c->reg, NV_ASQ + 4, 0UL);
        hm_wr32(c->reg, NV_ACQ, c->phys + 0x1000);
        hm_wr32(c->reg, NV_ACQ + 4, 0UL);
        hm_wr32(c->reg, NV_CC, NVC_ON);
        break;
    case 2:
        if (s & NVS_FAIL)
            return 2;
        if (!(s & NVS_RDY))
            return 0;
        /* das Einschalten hat die Sperre der Interrupts aufgehoben       */
        hm_wr32(c->reg, c->on ? NV_INTMC : NV_INTMS, 0xFFFFFFFFUL);
        nv_ring(c, 1);
        o = nv_slot(c, 0);              /* erst die Antworten ...         */
        NV_L(c, o) = 5;
        NV_L(c, o + 24) = c->phys + 0x3000;
        NV_L(c, o + 40) = (uint32_t)(NV_ENT - 1) << 16 | 1;
        NV_L(c, o + 44) = 3;            /* am Stueck, mit Interrupt 0     */
        nv_ask(c, 0);
        break;
    case 3:
        if (!c->fin)
            return 0;
        if (c->st)
            return 2;
        o = nv_slot(c, 0);              /* ... dann die Auftraege         */
        NV_L(c, o) = 1;
        NV_L(c, o + 24) = c->phys + 0x2000;
        NV_L(c, o + 40) = (uint32_t)(NV_ENT - 1) << 16 | 1;
        NV_L(c, o + 44) = 1UL << 16 | 1;
        nv_ask(c, 0);
        break;
    default:
        if (!c->fin)
            return 0;
        return c->st ? 2 : 1;
    }
    c->state++;
    return 0;
}

static void nv_int(struct nv *c, uint8_t on)
{
    c->on = on;
    hm_wr32(c->reg, on ? NV_INTMC : NV_INTMS, 0xFFFFFFFFUL);
}

/* Antworten abholen; die Klingel nimmt auch den Interrupt weg. 1 = es war
   eine da */
static uint8_t nv_irq(struct nv *c)
{
    uint8_t k, got, any = 0;
    uint16_t o, s;
    for (k = 0; k < 2; k++) {
        for (got = 0; c->q[k].live; got = 1) {
            o = (k ? 0x3000 : 0x1000) + ((uint16_t)c->q[k].head << 4);
            s = hw_get16(c->mem + o + 14);      /* zuerst, die Karte
                                                   schreibt es zuletzt    */
            if ((uint8_t)(s & 1) != c->q[k].phase)
                break;
            if (k == c->cur && hw_get16(c->mem + o + 12) == c->id) {
                c->st = (s >> 1) & 0x7FF;
                c->fin = 1;
            }
            if (++c->q[k].head == NV_ENT) {
                c->q[k].head = 0;
                c->q[k].phase ^= 1;
            }
        }
        if (got)
            nv_bell(c, (k << 1) + 1, c->q[k].head);
        any |= got;
    }
    return any;
}

static void nv_go(struct nv *c, struct nv_req *r)
{
    uint8_t k = r->op != NV_IDENT;
    uint16_t o = nv_slot(c, k), n = 0, i;
    uint32_t p, e;

    NV_L(c, o) = r->op;
    NV_L(c, o + 4) = r->nsid;
    /* Die Karte will die erste Adresse und dann Seite fuer Seite; eine
       zweite steht im Auftrag selbst, mehrere in der Liste               */
    for (i = 0; i < r->ns; i++) {
        p = r->seg[i].phys;
        e = p + r->seg[i].len;
        if (!i) {
            NV_L(c, o + 24) = p;
            p = (p | 0xFFF) + 1;
        }
        for (; p < e && n < 256; p += 0x1000, n++) {
            NV_L(c, NV_LIST + n * 8) = p;
            NV_L(c, NV_LIST + n * 8 + 4) = 0;
        }
    }
    if (n)
        NV_L(c, o + 32) = n > 1 ? c->phys + NV_LIST : NV_L(c, NV_LIST);
    NV_L(c, o + 40) = r->lba;
    if (k && r->ns) {
        NV_L(c, o + 44) = r->lbahi;
        NV_L(c, o + 48) = (uint32_t)(r->cnt - 1);
    }
    nv_ask(c, k);
}

static uint8_t nv_done(struct nv *c, struct nv_req *r)
{
    uint16_t s = c->st;
    if (!c->fin)
        return 0;
    r->st = s;
    r->rc = !s ? NV_OK : s == 1 ? NV_NOCMD :
            s == 0x82 || s == 7 || s == 8 ? NV_BUSY :   /* noch nicht so
                                           weit, abgebrochen              */
            s == 0x20 || s == 0x182 ? NV_RO : NV_FAIL;
    return 1;
}

static uint8_t nv_dead(struct nv *c)    /* Karte meldet Totalausfall/weg  */
{
    return (hm_rd32(c->reg, NV_CSTS) & NVS_FAIL) != 0;
}

/* Vor dem Ausschalten: die Karte will gefragt werden, sonst zaehlt sie einen
   Stromausfall und raeumt beim naechsten Start auf */
static void nv_bye(struct nv *c)
{
    hm_wr32(c->reg, NV_CC, (hm_rd32(c->reg, NV_CC) & ~NVC_BYES) | NVC_BYE);
}

static uint8_t nv_gone(struct nv *c)
{
    return (hm_rd32(c->reg, NV_CSTS) & NVS_BYE) == NVS_GONE;
}

#endif
