/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * VNE2000.SYS - virtuelle NE2000 in der DOS-Box (6.7, docs/DOSBOX.md
 * "Netzwerkkarte in der Box")
 *
 * Jede Box, die die Ports anspricht (Vorgabe 300h-31Fh, IRQ 3), bekommt
 * eine eigene NE2000 mit 16 KB Kartenspeicher und eigener MAC-Adresse:
 * DOS-Programme mit eigenem Netz (MS Network Client 3.0 mit NE2000.DOS,
 * Packet Driver, IPX/ODI) laufen damit unveraendert. Die Rahmen gehen
 * ueber die Netz-Schnittstelle des Kernels (include/net.h, DH_NETTAP) an
 * eine echte Karte - welcher Kartentreiber das ist, spielt keine Rolle.
 * Der Kernel verteilt nach der Zieladresse an AT-DOS bzw. die Boxen und
 * reicht Rahmen zwischen beiden direkt weiter; Rahmen zwischen zwei Boxen
 * reicht das Modul selbst weiter.
 *
 * Nachgebildet ist der DP8390 (Datenblatt DP8390D, National
 * Semiconductor) so weit, wie ihn Treiber fuer die NE2000 benutzen:
 * Seiten 0-2 der Register, Remote-DMA ueber den Datenport (Byte, Wort,
 * REP INSW/OUTSW in Bloecken), Empfangsring mit Kopf (Status, naechste
 * Seite, Laenge), Senden, Adressfilter (eigene, Rundruf, Mehrfach ueber
 * die Hash-Tabelle, alles), Reset-Port, Adress-PROM mit "WW". Verhalten
 * im Einzelnen wie die NE2000 von QEMU (hw/net/ne2000.c, nur gelesen).
 *
 * Schalter: /P:300 Basisport, /I:3 Leitung (2-7), /N:0 Karte des Kernels.
 * Zwei Boxen gleichzeitig (Kartenspeicher im DS des Moduls).
 */
#include "drvlib.h"
#include "netlib.h"
#include "drvinfo.h"
#include "../include/vdd.h"

#define NT      VDD_NTASK
#define NNIC    2                       /* Boxen mit Netz gleichzeitig    */
#define RAM0    0x4000                  /* Kartenspeicher 4000h-7FFFh     */
#define RAMN    0x4000

#define I_PRX   0x01
#define I_PTX   0x02
#define I_RDC   0x40
#define I_RST   0x80

struct nic {
    unsigned char  t;                   /* Box + 1, 0 = frei              */
    unsigned char  cr, pstart, pstop, bnry, tpsr, isr, rcr, tcr, dcr, imr;
    unsigned char  curr, tsr, rsr, line, txp, irqp;
    unsigned char  par[6], mar[8], cnt[3];
    unsigned short tbcr, rsar, rbcr;
    unsigned char  mem[RAMN];
};

static struct nic nic[NNIC];
static unsigned char box_nic[NT];       /* Box -> Karte + 1               */
static unsigned base = 0x300, line = 3, ifc;
static unsigned char mac0[6];           /* Adresse der ersten Karte       */
static unsigned char have_mac, tapped, nrun;
static struct vdd_reg reg;
static struct vdd_svc sv;
static struct net_tap tap;
static struct net_reg nr;
static struct net_ctl nc;
static struct net_pkt tx;
static unsigned char stage[1536];       /* Empfang aus dem IRQ der Karte  */
static char lbuf[100];

unsigned save_cli(void);
#pragma aux save_cli = "pushf" "pop ax" "cli" __value [__ax];
void restore_fl(unsigned f);
#pragma aux restore_fl = "push ax" "popf" __parm [__ax];

static unsigned svc(unsigned fn, unsigned t, unsigned a1)
{
    sv.fn = fn;
    sv.task = t;
    sv.a1 = a1;
    return devhlp(DH_VDDSVC, 0, (unsigned)&sv, 0);
}

/* Adresse der Karten: aus der echten Karte (damit zwei AT-DOS-Rechner im
   selben Netz verschiedene haben), Bit 1 = lokal verwaltet; Karte n hat
   mac0 + n im letzten Byte */
static void mac_get(void)
{
    unsigned i;
    if (have_mac)
        return;
    if (!devhlp(DH_NETINFO, 0, ifc, (unsigned)&nr)) {
        for (i = 0; i < 6; i++)
            mac0[i] = nr.mac[i];
        mac0[0] = (unsigned char)((mac0[0] & 0xFC) ^ 0x06);
        mac0[5] = (unsigned char)(mac0[5] & 0xF0);
        have_mac = 1;
    } else {                            /* noch keine Karte: fest         */
        mac0[0] = 0x02; mac0[1] = 'A'; mac0[2] = 'T';
        mac0[3] = 'V'; mac0[4] = 'N'; mac0[5] = 0;
    }
}

/* ---- Leitung zur Box ------------------------------------------------- */

/* Interruptleitung nachfuehren (nur im Zusammenhang der Box) */
static void irq_upd(struct nic *n)
{
    if (!(n->isr & n->imr & 0x7F)) {
        n->line = 0;
        return;
    }
    if (n->line)
        return;
    n->line = 1;
    n->irqp = 0;
    if (svc(VS_IRQ, n->t - 1, line))    /* ruht (kein Handler): spaeter   */
        n->line = 0;                    /* noch einmal                    */
}

/* ---- Empfang -------------------------------------------------------- */

static unsigned long crc_be(const unsigned char *p)
{
    unsigned long c = 0xFFFFFFFFUL;
    unsigned i, k;
    for (i = 0; i < 6; i++)
        for (k = 0; k < 8; k++) {
            unsigned b = ((p[i] >> k) & 1) ^ (unsigned)(c >> 31);
            c <<= 1;
            if (b)
                c ^= 0x04C11DB7UL;
        }
    return c;
}

/* Nimmt die Karte den Rahmen? (eigene Adresse, Rundruf, Mehrfach, alles) */
static int accepts(struct nic *n, const unsigned char *d)
{
    unsigned k;
    if (n->rcr & 0x10)
        return 1;
    if (d[0] == 0xFF && d[1] == 0xFF && d[2] == 0xFF && d[3] == 0xFF &&
        d[4] == 0xFF && d[5] == 0xFF)
        return (n->rcr & 0x04) != 0;
    if (d[0] & 1) {
        if (!(n->rcr & 0x08))
            return 0;
        k = (unsigned)(crc_be(d) >> 26);
        return (n->mar[k >> 3] >> (k & 7)) & 1;
    }
    for (k = 0; k < 6 && d[k] == n->par[k]; k++)
        ;
    return k == 6;
}

/* Rahmen in den Ring der Karte (Interrupts aus) */
static void nic_rx(struct nic *n, const unsigned char *b, unsigned len)
{
    unsigned st = (unsigned)n->pstart << 8, sp = (unsigned)n->pstop << 8;
    unsigned idx, nxt, bd, avail, tot, k;
    if (!n->t || (n->cr & 1) || !(n->cr & 2) || n->pstart < 0x40 ||
        sp > RAM0 + RAMN || sp <= st || !accepts(n, b))
        return;
    if (len < 60)
        len = 60;                       /* Mindestlaenge (Rest Nullen)    */
    idx = (unsigned)n->curr << 8;
    if (idx < st || idx >= sp)
        idx = st;
    bd = (unsigned)n->bnry << 8;
    avail = idx < bd ? bd - idx : (sp - st) - (idx - bd);
    tot = len + 4;
    if (avail < tot + 256 + 4) {        /* Ring voll: verloren            */
        n->cnt[2]++;
        return;
    }
    nxt = idx + ((tot + 4 + 255) & ~255U);
    if (nxt >= sp)
        nxt -= sp - st;
    n->rsr = (unsigned char)(1 | (b[0] & 1 ? 0x20 : 0));
    n->mem[idx - RAM0] = n->rsr;
    n->mem[idx - RAM0 + 1] = (unsigned char)(nxt >> 8);
    n->mem[idx - RAM0 + 2] = (unsigned char)tot;
    n->mem[idx - RAM0 + 3] = (unsigned char)(tot >> 8);
    idx += 4;
    for (k = 0; k < len; k++) {
        n->mem[idx - RAM0] = k < 1536 ? b[k] : 0;
        if (++idx == sp)
            idx = st;
    }
    n->curr = (unsigned char)(nxt >> 8);
    n->isr |= I_PRX;
    n->irqp = 1;                        /* Leitung beim naechsten Takt    */
}

/* Rahmen an alle Karten, die ihn nehmen (ausser skip) */
static void rx_all(const unsigned char *b, unsigned len, struct nic *skip)
{
    unsigned i;
    for (i = 0; i < NNIC; i++)
        if (&nic[i] != skip)
            nic_rx(&nic[i], b, len);
}

/* Kernel (IRQ der Karte): Platz fuer einen Rahmen */
static unsigned tap_rx(void __far *a)
{
    struct net_pkt __far *p = a;
    if (p->len > sizeof(stage) || !nrun)
        p->sel = p->off = 0;
    else {
        p->sel = getds();
        p->off = (unsigned)stage;
    }
    return 0;
}

static unsigned tap_done(void __far *a)
{
    struct net_pkt __far *p = a;
    unsigned f = save_cli();
    if (p->sel == getds() && p->off == (unsigned)stage)
        rx_all(stage, p->len, 0);
    restore_fl(f);
    return 0;
}

/* ---- Senden --------------------------------------------------------- */

/* Unicast an eine der Boxen? -> 1 (nicht ins Netz) */
static int for_box(const unsigned char *d)
{
    unsigned k;
    for (k = 0; k < 5 && d[k] == mac0[k]; k++)
        ;
    return k == 5 && (unsigned char)(d[5] - mac0[5]) < NNIC;
}

static void nic_tx(struct nic *n)
{
    unsigned a = (unsigned)n->tpsr << 8, len = n->tbcr;
    unsigned char *b;
    unsigned f;
    if (len > 1518)
        len = 1518;
    if (a >= RAM0 && a + len <= RAM0 + RAMN && len >= 14) {
        b = &n->mem[a - RAM0];
        f = save_cli();
        rx_all(b, len, n);              /* andere Boxen                  */
        restore_fl(f);
        if (!for_box(b) && tapped) {
            tx.ifc = ifc;
            tx.len = len < 60 ? 60 : len;
            tx.off = (unsigned)b;
            tx.sel = getds();
            if (devhlp(DH_NETSEND, 0, (unsigned)&tx, 0) == NS_FULL &&
                n->txp < 50) {          /* spaeter noch einmal (Takt)     */
                n->txp++;
                return;
            }
        }
    }
    n->txp = 0;
    n->tsr = 1;                         /* gesendet                       */
    n->cr &= (unsigned char)~0x04;
    n->isr |= I_PTX;
}

/* ---- Anbindung an die Karte des Kernels ---------------------------- */

static void tap_on(int on)
{
    if (on && !tapped) {
        mac_get();
        tap.version = 1;
        tap.size = sizeof(tap);
        tap.ifc = ifc;
        tap.nmac = NNIC;
        for (on = 0; on < 6; on++)
            tap.mac[on] = mac0[on];
        tap.rx_off = fent(3, tap_rx);
        tap.done_off = fent(4, tap_done);
        if (devhlp(DH_NETTAP, 0, (unsigned)&tap, 0))
            return;                     /* keine Karte: nur Boxen unter sich */
        tapped = 1;
        nc.ifc = ifc;
        nc.cmd = NC_PROMISC;
        nc.arg = 1;
        devhlp(DH_NETCTL, 0, (unsigned)&nc, 0);
    } else if (!on && tapped) {
        nc.ifc = ifc;
        nc.cmd = NC_PROMISC;
        nc.arg = 0;
        devhlp(DH_NETCTL, 0, (unsigned)&nc, 0);
        tap.ifc = 0xFFFF;
        devhlp(DH_NETTAP, 0, (unsigned)&tap, 0);
        tapped = 0;
    }
}

/* laufende Karten zaehlen: die echte Karte nur dann im Promiscuous-Modus */
static void run_upd(void)
{
    unsigned i, k = 0;
    for (i = 0; i < NNIC; i++)
        if (nic[i].t && (nic[i].cr & 3) == 2)
            k++;
    nrun = (unsigned char)k;
    tap_on(k != 0);
}

static void nic_reset(struct nic *n)
{
    n->cr = 0x21;
    n->isr = I_RST;
    n->imr = n->line = n->irqp = n->txp = 0;
    n->dcr = 0x48;
}

static struct nic *nic_of(unsigned t, int make)
{
    unsigned i;
    struct nic *n;
    if (box_nic[t])
        return &nic[box_nic[t] - 1];
    if (!make)
        return 0;
    for (i = 0; i < NNIC && nic[i].t; i++)
        ;
    if (i == NNIC)
        return 0;                       /* alle vergeben: keine Karte     */
    mac_get();
    n = &nic[i];
    {
        unsigned char *z = (unsigned char *)n;
        unsigned k;
        for (k = 0; k < sizeof(*n) - RAMN; k++)
            z[k] = 0;
    }
    n->t = (unsigned char)(t + 1);
    for (i = 0; i < 6; i++)
        n->par[i] = mac0[i];
    n->par[5] = (unsigned char)(mac0[5] + (n - nic));
    nic_reset(n);
    box_nic[t] = (unsigned char)(n - nic + 1);
    svc(VS_TICK, t, 1);
    return n;
}

static void nic_free(unsigned t)
{
    struct nic *n = nic_of(t, 0);
    if (!n)
        return;
    n->t = 0;
    n->cr = 0x21;
    box_nic[t] = 0;
    svc(VS_TICK, t, 0);
    run_upd();
}

/* ---- Remote-DMA ------------------------------------------------------ */

static unsigned char ram_rd(struct nic *n, unsigned a)
{
    if (a < 32) {                       /* PROM: 16 Byte, je doppelt (8-  */
        a >>= 1;                        /* Bit-PROM am 16-Bit-Bus)         */
        if (a < 5)
            return mac0[a];
        if (a == 5)
            return (unsigned char)(mac0[5] + (n - nic));
        return a >= 14 ? 0x57 : 0;      /* "WW": NE2000                    */
    }
    if (a >= RAM0 && a < RAM0 + RAMN)
        return n->mem[a - RAM0];
    return 0xFF;
}

/* naechste Adresse, Zaehler, RDC am Ende */
static void dma_step(struct nic *n, unsigned k)
{
    n->rsar += k;
    if (n->pstop && n->rsar == (unsigned)n->pstop << 8)
        n->rsar = (unsigned)n->pstart << 8;
    if (n->rbcr <= k) {
        n->rbcr = 0;
        n->isr |= I_RDC;
    } else
        n->rbcr -= k;
}

/* Ein Zugriff am Datenport: im Wortmodus (DCR Bit 0) immer ein Wort und
   zwei Adressen weiter, auch bei einem Bytezugriff (der liest das untere
   Byte - so liest der Packet Driver von Crynwr das PROM), sonst ein Byte */
static unsigned dma_in(struct nic *n)
{
    unsigned v = ram_rd(n, n->rsar), w = n->dcr & 1;
    if (w)
        v |= ram_rd(n, n->rsar + 1) << 8;
    dma_step(n, w ? 2 : 1);
    return v;
}

static void dma_out(struct nic *n, unsigned v)
{
    unsigned a = n->rsar, w = n->dcr & 1;
    if (a >= RAM0 && a < RAM0 + RAMN)
        n->mem[a - RAM0] = (unsigned char)v;
    if (w && a + 1 >= RAM0 && a + 1 < RAM0 + RAMN)
        n->mem[a + 1 - RAM0] = (unsigned char)(v >> 8);
    dma_step(n, w ? 2 : 1);
}

/* ---- Register -------------------------------------------------------- */

static unsigned reg_in(struct nic *n, unsigned r)
{
    unsigned pg = n->cr >> 6;
    if (r == 0)
        return n->cr;
    if (pg == 1) {
        if (r <= 6)
            return n->par[r - 1];
        if (r == 7)
            return n->curr;
        return n->mar[r - 8];
    }
    if (pg == 2) {
        switch (r) {
        case 1: return n->pstart;
        case 2: return n->pstop;
        case 4: return n->tpsr;
        case 0x0C: return n->rcr;
        case 0x0D: return n->tcr;
        case 0x0E: return n->dcr;
        case 0x0F: return n->imr;
        }
        return 0;
    }
    switch (r) {
    case 0x01: return (unsigned char)n->rsar;   /* CLDA ~ Remote-Adresse  */
    case 0x02: return n->rsar >> 8;
    case 0x03: return n->bnry;
    case 0x04: return n->tsr;
    case 0x07: return n->isr;
    case 0x08: return (unsigned char)n->rsar;   /* CRDA                   */
    case 0x09: return n->rsar >> 8;
    case 0x0C: return n->rsr;
    case 0x0D: case 0x0E: case 0x0F:
        return n->cnt[r - 0x0D];
    }
    return r == 0x0A || r == 0x0B ? 0xFF : 0;
}

static void reg_out(struct nic *n, unsigned r, unsigned v)
{
    unsigned pg = n->cr >> 6;
    if (r == 0) {                       /* Befehl                         */
        n->cr = (unsigned char)((v & 0xFB) | (n->cr & 0x04));
        if (v & 1) {
            n->isr |= I_RST;
            n->cr = (unsigned char)(n->cr & ~0x06);
        } else if (v & 2) {
            n->isr &= (unsigned char)~I_RST;
            if ((v & 0x18) && n->rbcr == 0)     /* Remote-DMA ohne Laenge */
                n->isr |= I_RDC;
            if ((v & 0x38) == 0x18 && n->bnry >= 0x40 && n->bnry < 0x80) {
                n->rsar = (unsigned)n->bnry << 8;   /* Send Packet: Ring  */
                n->rbcr = n->mem[n->rsar - RAM0 + 2] |  /* ab BNRY        */
                          (n->mem[n->rsar - RAM0 + 3] << 8);
            }
            if (v & 4) {
                n->cr |= 4;
                nic_tx(n);
            }
        }
        run_upd();
        return;
    }
    if (pg == 1) {
        if (r <= 6)
            n->par[r - 1] = (unsigned char)v;
        else if (r == 7)
            n->curr = (unsigned char)v;
        else
            n->mar[r - 8] = (unsigned char)v;
        return;
    }
    if (pg != 0)
        return;
    switch (r) {
    case 0x01: n->pstart = (unsigned char)v; break;
    case 0x02: n->pstop = (unsigned char)v; break;
    case 0x03: n->bnry = (unsigned char)v; break;
    case 0x04: n->tpsr = (unsigned char)v; break;
    case 0x05: n->tbcr = (n->tbcr & 0xFF00) | v; break;
    case 0x06: n->tbcr = (n->tbcr & 0xFF) | (v << 8); break;
    case 0x07: n->isr &= (unsigned char)~(v & 0x7F); break;     /* RST bleibt */
    case 0x08: n->rsar = (n->rsar & 0xFF00) | v; break;
    case 0x09: n->rsar = (n->rsar & 0xFF) | (v << 8); break;
    case 0x0A: n->rbcr = (n->rbcr & 0xFF00) | v; break;
    case 0x0B: n->rbcr = (n->rbcr & 0xFF) | (v << 8); break;
    case 0x0C: n->rcr = (unsigned char)v; break;
    case 0x0D: n->tcr = (unsigned char)v; break;
    case 0x0E: n->dcr = (unsigned char)v; break;
    case 0x0F: n->imr = (unsigned char)v;
    }
}

/* ---- Einspruenge des Monitors --------------------------------------- */

static unsigned io(void __far *a)
{
    struct vdd_call __far *c = a;
    struct nic *n;
    unsigned t = c->task, r = c->port - base, fn = c->fn, f, k, v = 0;
    if (t >= NT || c->port < base || r >= 0x20)
        return VDD_NOTMINE;             /* schnell: nicht unsere Ports    */
    if ((n = nic_of(t, 1)) == 0)
        return VDD_NOTMINE;
    f = save_cli();
    if (fn >= VDD_INSB && fn <= VDD_OUTSW) {        /* Block am Datenport */
        unsigned char __far *b = MK_FP(c->ds, c->si);
        unsigned w = fn == VDD_INSW || fn == VDD_OUTSW;
        if (r < 0x10 || r >= 0x18) {
            restore_fl(f);
            return VDD_NOTMINE;         /* einzeln weiter                 */
        }
        for (k = 0; k < c->val; k++)
            if (fn <= VDD_INSW) {
                v = dma_in(n);
                *b++ = (unsigned char)v;
                if (w)
                    *b++ = (unsigned char)(v >> 8);
            } else {
                v = *b++;
                if (w)
                    v |= *b++ << 8;
                dma_out(n, v);
            }
    } else if (r >= 0x10 && r < 0x18) {             /* Datenport          */
        if (fn == VDD_IN || fn == VDD_INW)
            v = dma_in(n) & (fn == VDD_INW ? 0xFFFF : 0xFF);
        else
            dma_out(n, c->val);
    } else if (r >= 0x18) {                         /* Reset              */
        if (fn == VDD_IN || fn == VDD_INW) {
            nic_reset(n);
            run_upd();
        }
    } else if (fn == VDD_IN)
        v = reg_in(n, r);
    else if (fn == VDD_INW)
        v = reg_in(n, r) | (r < 0x0F ? reg_in(n, r + 1) << 8 : 0xFF00);
    else if (fn == VDD_OUT)
        reg_out(n, r, c->val & 0xFF);
    else {
        reg_out(n, r, c->val & 0xFF);
        if (r < 0x0F)
            reg_out(n, r + 1, c->val >> 8);
    }
    if (fn == VDD_IN || fn == VDD_INW)
        c->val = v;
    irq_upd(n);
    restore_fl(f);
    return 0;
}

static unsigned tick(void __far *a)
{
    struct vdd_call __far *c = a;
    struct nic *n;
    unsigned f;
    if (c->task >= NT || (n = nic_of(c->task, 0)) == 0)
        return 0;
    f = save_cli();
    if (n->txp && (n->cr & 4))
        nic_tx(n);
    irq_upd(n);
    restore_fl(f);
    return 0;
}

static unsigned event(void __far *a)
{
    struct vdd_call __far *c = a;
    /* nicht beim Parken: die Box bleibt offen (wie NTVDM), ihre Treiber
       (NE2000.DOS aus NET INITIALIZE) bleiben geladen */
    if (c->task < NT && (c->fn == VDD_EV_CREATE || c->fn == VDD_EV_DESTROY))
        nic_free(c->task);
    return 0;
}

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

static unsigned num(const char __far *a, unsigned b)
{
    unsigned v = 0, d;
    for (;; a++) {
        d = *a >= '0' && *a <= '9' ? *a - '0' : (*a | 32) >= 'a' && (*a | 32) <= 'f' ?
            (*a | 32) - 'a' + 10 : 16;
        if (d >= b)
            return v;
        v = v * b + d;
    }
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    const char __far *a;
    char *p;
    unsigned i;
    if ((a = opt(r->args, "/P:")) != 0)
        base = num(a, 16) & 0x3E0;
    if ((a = opt(r->args, "/I:")) != 0)
        line = num(a, 10);
    if ((a = opt(r->args, "/N:")) != 0)
        ifc = num(a, 10);
    if (base < 0x200 || line < 2 || line > 7 || ifc >= NNETIF) {
        dputs("VNE2000.SYS: Schalter ung\x81ltig (/P:200-3E0 /I:2-7 /N:0-3)\n");
        r->status = DRV_ERR_NODEV;
        return;
    }
    reg.version = VDD_VERSION;
    reg.size = sizeof(reg);
    scat(reg.name, "VNE2000");
    reg.flags = VDDF_ANYPORT | VDDF_WORDIO;
    reg.io_off = fent(0, io);
    reg.ev_off = fent(1, event);
    reg.tick_off = fent(2, tick);
    if (devhlp(DH_VDDREG, 0, (unsigned)&reg, 0)) {
        dputs("VNE2000.SYS: Anmeldung beim Kernel gescheitert\n");
        r->status = DRV_ERR_NODEV;
        return;
    }
    mac_get();
    p = scat(lbuf, "  NE2000 der DOS-Boxen an ");
    p = hex(p, base, 3);
    p = scat(p, "h, IRQ ");
    p = udec(p, line);
    p = scat(p, have_mac ? ", Netz \x81" "ber Karte " : ", noch ohne Karte ");
    *p++ = (char)('0' + ifc);
    p = scat(p, ", MAC ");
    for (i = 0; i < 6; i++) {
        p = hex(p, mac0[i], 2);
        if (i < 5)
            *p++ = ':';
    }
    scat(p, "\n");
    dputs(lbuf);
    r->units = 0;
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;
    unsigned t;
    switch (r->cmd) {
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_INFO:
        drv_info_put(r, DRVC_NET, DRVB_OTHER, DRVF_DEINIT, "NE2000 der DOS-Boxen",
                     base, line, 0xFF, 0xFFFF);
        break;
    case DRV_SUSPEND:                   /* APM: keine eigene Hardware     */
    case DRV_RESUME:
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Boxen ohne Karte    */
        for (t = 0; t < NT; t++)
            nic_free(t);
        tap_on(0);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
