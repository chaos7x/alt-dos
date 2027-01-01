/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern VMware VMXNET3 (15AD:07B0), die Netzkarte, die es nur in
 * VMs gibt: VMware Fusion, Workstation, ESXi, auch QEMU ("vmxnet3"). Gemeinsam
 * fuer 6.x und 7.x. Regeln und Zugriffsnamen: hw.h, Aufrufe wie in netring.h
 * beschrieben.
 *
 * Statt Registern einer echten Karte gibt es einen gemeinsamen Speicherblock
 * ("driver shared"), je eine Beschreibung der Sende- und der Empfangsschlange
 * und vier Ringe zu 16 Byte je Platz: Auftraege und Fertigmeldungen getrennt. Wem
 * ein Platz gehoert, sagt sein Umlaufbit (GEN), das bei jedem Umlauf wechselt.
 * Es steht immer in einem Wort mit Werten, die sich nicht aendern: so gilt der
 * Platz mit einem einzigen Schreibzugriff. Im Betrieb bleiben je Interrupt zwei
 * Registerzugriffe (ICR, IMR) und je gesammeltem Senden hoechstens einer.
 *
 * Register: BAR 0 (pt: Interruptmaske, Ringstaende) und BAR 1 (vd: Befehle), je
 * VMX_REGS Byte, immer 32 Bit. Puffer: VMX_BUFSZ Byte am Stueck, auf 512 Byte
 * ausgerichtet, mit 20 Empfangs- und 8 Sendepuffern zu 1.536 Byte; dazu nx Stuecke
 * memx[i]/physx[i] (VMX_BUFSZ2 Byte, je 40 Empfangspuffer) und mit tx = 1 VMX_NT
 * Stuecke memt[i]/physt[i] (VMX_BUFSZT Byte, zusammen 64 statt der 8 Sendepuffer).
 * Die Ringe sind immer gleich gross, die Puffer wandern darin.
 * Senden gesammelt (cork, vmx_push) wie in e1000.h.
 *
 * Start: pt, vd setzen; vmx_stop (setzt auch zurueck, ohne Wartezeit); einmal
 * vmx_probe -> 0 = Fassung unbekannt; vmx_getmac; vmx_start -> 0 laeuft.
 * Nachgelesen: Aufbau der Strukturen im VMXNET3-Treiber von iPXE
 * (src/drivers/net/vmxnet3.h, GPL-2.0-or-later oder UBDL), Bedeutung von
 * txThreshold, updateRxProd und der Interruptmaske im Linux-Treiber; eigener Code.
 */
#ifndef VMXNET3_H
#define VMXNET3_H
#include "netring.h"

#define VMX_REGS    0x1000u
#define VMX_BSZ     1536u
#define VMX_NR      20                  /* Empfangspuffer im ersten Stueck */
#define VMX_NR2     40                  /* je weiterem                    */
#define VMX_NX      12                  /* zusammen unter VMX_RN          */
#define VMX_BUFSZ2  (VMX_NR2 * VMX_BSZ)
#define VMX_N       8                   /* Sendepuffer im ersten Stueck   */
#define VMX_NT      2
#define VMX_NTB     32
#define VMX_BUFSZT  (VMX_NTB * VMX_BSZ)
#define VMX_TN      64                  /* Sendering                      */
#define VMX_TB      16                  /* so viele melden wir zusammen   */
#define VMX_RN      512                 /* Empfangsring, Zweierpotenz     */

#define VMX_OSH     0                   /* gemeinsamer Block, 720 Byte    */
#define VMX_OTQ     768                 /* Beschreibung Senden            */
#define VMX_ORQ     1024                /* Beschreibung Empfang           */
#define VMX_OTX     1536                /* Ringe: Senden, ...             */
#define VMX_OTC     2560                /* ... gesendet,                  */
#define VMX_ORX     3584                /* ... Empfang,                   */
#define VMX_ORC     11776               /* ... empfangen                  */
#define VMX_OTB     19968
#define VMX_ORB     (VMX_OTB + VMX_N * VMX_BSZ)
#define VMX_BUFSZ   (VMX_ORB + VMX_NR * VMX_BSZ)        /* 62.976 Byte    */

struct vmx {
    struct netring r;                   /* txd: Fertigmeldungen           */
    HWREGS   pt;                        /* Fenster auf BAR 0 ...          */
    HWREGS   vd;                        /* ... und BAR 1                  */
    uint8_t  promisc;
    HWMEM    memx[VMX_NX];              /* weitere Stuecke                */
    uint32_t physx[VMX_NX];
    uint8_t  nx;
    HWMEM    memt[VMX_NT];
    uint32_t physt[VMX_NT];
    uint8_t  tx, cork, held;            /* vorhanden; sammeln; ungemeldet */
    uint16_t nb, rb;                    /* Empfangspuffer; der aelteste   */
    uint16_t slot, prod;                /* sein Platz; naechster freier   */
    uint16_t rci;                       /* naechste Fertigmeldung         */
    uint8_t  rg, rcg, tg, tcg;          /* Umlaufbits: 1 oder 0           */
    uint8_t  on, mask;                  /* Interrupts frei; Art der Maske */
    uint8_t  run;                       /* Ringe sind angemeldet          */
    uint8_t  err;                       /* Schlange steht: neu starten    */
    uint32_t miss0, terr0;              /* Zaehler vor dem letzten Start  */
    uint8_t  mac[6];
};

/* BAR 0 */
#define VMX_IMR     0x000
#define VMX_TXPROD  0x600
#define VMX_RXPROD  0x800
/* BAR 1 */
#define VMX_VRRS    0x00                /* Fassung der Karte ...          */
#define VMX_UVRS    0x08                /* ... und der Schnittstelle      */
#define VMX_DSAL    0x10
#define VMX_DSAH    0x18
#define VMX_CMD     0x20
#define VMX_MACL    0x28
#define VMX_MACH    0x30
#define VMX_ICR     0x38
#define VMX_ECR     0x40

#define VMXC_ACTIVATE   0xCAFE0000UL
#define VMXC_QUIESCE    0xCAFE0001UL
#define VMXC_RESET      0xCAFE0002UL
#define VMXC_RXMODE     0xCAFE0003UL
#define VMXC_QSTATUS    0xF00D0000UL
#define VMXC_STATS      0xF00D0001UL
#define VMXC_LINK       0xF00D0002UL
#define VMXC_MACLO      0xF00D0003UL
#define VMXC_MACHI      0xF00D0004UL
#define VMXC_INTR       0xF00D0008UL

/* gemeinsamer Block (Byteversatz) */
#define VMXS_MAGIC      0
#define VMXS_VERSION    8
#define VMXS_REVSPT     16
#define VMXS_UPTSPT     20
#define VMXS_QDPA       40
#define VMXS_QDLEN      52
#define VMXS_MTU        56
#define VMXS_NTXQ       62
#define VMXS_NRXQ       63
#define VMXS_AUTOMASK   80
#define VMXS_NINTR      81
#define VMXS_MODLEV     83
#define VMXS_ICTRL      108             /* Bit 0: alle Interrupts aus     */
#define VMXS_RXMODE     120
#define VMXS_VLAN       136
#define VMXS_ECR        696
/* Beschreibung einer Schlange */
#define VMXQ_DEFER      0               /* Senden: noch nicht gemeldet    */
#define VMXQ_THRESH     4               /* Senden: so viele darf es geben */
#define VMXQ_UPDRX      0               /* Empfang: Karte will RXPROD     */
#define VMXQ_RING       16
#define VMXQ_TXCOMP     32
#define VMXQ_RXCOMP     32
#define VMXQ_NRING      56
#define VMXQ_NTXCOMP    64
#define VMXQ_NRXCOMP    64
#define VMXQ_ERR1       152             /* Empfang: kein Puffer frei      */
#define VMXQ_ERR2       160

#pragma pack(1)
struct vmx_rd {                         /* Empfang: Auftrag               */
    uint32_t addr, addr_hi;
    uint16_t len, gen;                  /* gen: Bit 15                    */
    uint32_t res;
};
struct vmx_td {                         /* Senden: Auftrag                */
    uint32_t addr, addr_hi;
    uint16_t len, mss;                  /* len: Bit 14 = GEN              */
    uint16_t flags, tag;
};
struct vmx_cd {                         /* Fertigmeldung                  */
    uint16_t idx, res0;                 /* Empfang: Bit 14 Ende, 15 Anfang */
    uint32_t res1;
    uint16_t len, tag;                  /* Empfang: len Bit 14 = Fehler   */
    uint16_t csum, gen;                 /* gen: Bit 15                    */
};
#pragma pack()

#define VMX_RD(c, i)    ((volatile struct vmx_rd HWPTR)((c)->r.mem + VMX_ORX + ((uint16_t)(i) << 4)))
#define VMX_TD(c, i)    ((volatile struct vmx_td HWPTR)((c)->r.mem + VMX_OTX + ((uint16_t)(i) << 4)))
#define VMX_RC(c)       ((volatile struct vmx_cd HWPTR)((c)->r.mem + VMX_ORC + ((c)->rci << 4)))
#define VMX_TC(c)       ((volatile struct vmx_cd HWPTR)((c)->r.mem + VMX_OTC + ((uint16_t)(c)->r.txd << 4)))
#define VMX_M8(c, o)    (*(volatile uint8_t HWPTR)((c)->r.mem + (o)))
#define VMX_M16(c, o)   (*(volatile uint16_t HWPTR)((c)->r.mem + (o)))
#define VMX_M32(c, o)   (*(volatile uint32_t HWPTR)((c)->r.mem + (o)))

static uint32_t vmx_ask(struct vmx *c, uint32_t cmd)
{
    hm_wr32(c->vd, VMX_CMD, cmd);
    return hm_rd32(c->vd, VMX_CMD);
}

/* Empfangspuffer i */
static HWMEM vmx_rb(struct vmx *c, uint16_t i)
{
    if (i < VMX_NR)
        return c->r.mem + VMX_ORB + i * VMX_BSZ;
    i -= VMX_NR;
    return c->memx[i / VMX_NR2] + i % VMX_NR2 * VMX_BSZ;
}

static uint32_t vmx_rp(struct vmx *c, uint16_t i)
{
    if (i < VMX_NR)
        return c->r.phys + VMX_ORB + i * VMX_BSZ;
    i -= VMX_NR;
    return c->physx[i / VMX_NR2] + i % VMX_NR2 * VMX_BSZ;
}

static HWMEM vmx_tb(struct vmx *c)      /* naechster Sendepuffer          */
{
    return c->tx ? c->memt[c->r.txi / VMX_NTB] + c->r.txi % VMX_NTB * VMX_BSZ :
                   c->r.mem + VMX_OTB + c->r.txi % VMX_N * VMX_BSZ;
}

/* --- Anhalten, Zuruecksetzen -------------------------------------------- */

static void vmx_stop(struct vmx *c)
{
    hm_wr32(c->pt, VMX_IMR, 1);
    c->on = 0;
    if (c->run)
        hm_wr32(c->vd, VMX_CMD, VMXC_QUIESCE);
    c->run = 0;
    hm_wr32(c->vd, VMX_CMD, VMXC_RESET);
}

static uint8_t vmx_probe(struct vmx *c) /* Fassung 1 waehlen              */
{
    if (!(hm_rd32(c->vd, VMX_VRRS) & 1) || !(hm_rd32(c->vd, VMX_UVRS) & 1))
        return 0;
    hm_wr32(c->vd, VMX_VRRS, 1);
    hm_wr32(c->vd, VMX_UVRS, 1);
    return 1;
}

static void vmx_getmac(struct vmx *c)
{
    uint32_t v = vmx_ask(c, VMXC_MACLO);
    uint8_t i;
    for (i = 0; i < 6; i++) {
        if (i == 4)
            v = vmx_ask(c, VMXC_MACHI);
        c->mac[i] = (uint8_t)v;
        v >>= 8;
    }
}

/* --- Betrieb ------------------------------------------------------------ */

static void vmx_rxmode(struct vmx *c)
{
    /* eigene Adresse, Rundruf, alle Mehrfachadressen; alles */
    VMX_M8(c, VMXS_RXMODE) = c->promisc ? 0x1D : 0x0D;
}

static void vmx_mode(struct vmx *c)
{
    vmx_rxmode(c);
    hm_wr32(c->vd, VMX_CMD, VMXC_RXMODE);
}

/* den aeltesten Empfangspuffer an den naechsten freien Platz */
static void vmx_post(struct vmx *c)
{
    volatile struct vmx_rd HWPTR d = VMX_RD(c, c->prod);
    d->addr = vmx_rp(c, c->rb);
    d->addr_hi = 0;
    d->len = VMX_BSZ;
    d->gen = c->rg ? 0x8000u : 0;       /* zuletzt: ab jetzt der Karte    */
    if (++c->rb == c->nb)
        c->rb = 0;
    if (++c->prod == VMX_RN) {
        c->prod = 0;
        c->rg ^= 1;
    }
}

static void vmx_give(struct vmx *c)
{
    c->slot = (c->slot + 1) & (VMX_RN - 1);
    vmx_post(c);
}

static uint8_t vmx_start(struct vmx *c)
{
    uint32_t p = c->r.phys;
    uint16_t i;

    for (i = 0; i < VMX_OTB; i += 2)
        VMX_M16(c, i) = 0;

    VMX_M32(c, VMXS_MAGIC) = 0xBABEFEE1UL;
    VMX_M32(c, VMXS_VERSION) = 0x00060A00UL;
    VMX_M8(c, VMXS_REVSPT) = 1;
    VMX_M8(c, VMXS_UPTSPT) = 1;
    VMX_M32(c, VMXS_QDPA) = p + VMX_OTQ;
    VMX_M16(c, VMXS_QDLEN) = 512;
    VMX_M16(c, VMXS_MTU) = 1500;
    VMX_M8(c, VMXS_NTXQ) = 1;
    VMX_M8(c, VMXS_NRXQ) = 1;
    c->mask = (uint8_t)vmx_ask(c, VMXC_INTR) >> 2 & 3;
    VMX_M8(c, VMXS_AUTOMASK) = c->mask ? 0 : 1;
    VMX_M8(c, VMXS_NINTR) = 1;
    VMX_M8(c, VMXS_MODLEV) = 8;         /* Interruptrate regelt die Karte */
    VMX_M8(c, VMXS_ICTRL) = 1;
    VMX_M8(c, VMXS_VLAN) = 1;           /* Rahmen ohne VLAN               */
    vmx_rxmode(c);

    VMX_M32(c, VMX_OTQ + VMXQ_RING) = p + VMX_OTX;
    VMX_M32(c, VMX_OTQ + VMXQ_TXCOMP) = p + VMX_OTC;
    VMX_M16(c, VMX_OTQ + VMXQ_NRING) = VMX_TN;
    VMX_M16(c, VMX_OTQ + VMXQ_NTXCOMP) = VMX_TN;
    VMX_M32(c, VMX_ORQ + VMXQ_RING) = p + VMX_ORX;
    VMX_M32(c, VMX_ORQ + VMXQ_RXCOMP) = p + VMX_ORC;
    VMX_M16(c, VMX_ORQ + VMXQ_NRING) = VMX_RN;
    VMX_M16(c, VMX_ORQ + VMXQ_NRXCOMP) = VMX_RN;

    c->miss0 = c->r.rx_miss;
    c->terr0 = c->r.tx_err;
    c->rci = c->r.txi = c->r.txd = c->r.txn = 0;
    c->held = c->err = c->slot = c->prod = c->rb = 0;
    c->rg = c->rcg = c->tg = c->tcg = 1;
    c->nb = VMX_NR + c->nx * VMX_NR2;
    for (i = 0; i < c->nb; i++)
        vmx_post(c);

    hm_wr32(c->vd, VMX_MACL, c->mac[0] | (uint16_t)c->mac[1] << 8 |
            (uint32_t)(c->mac[2] | (uint16_t)c->mac[3] << 8) << 16);
    hm_wr32(c->vd, VMX_MACH, c->mac[4] | (uint16_t)c->mac[5] << 8);
    hm_wr32(c->vd, VMX_DSAL, p);
    hm_wr32(c->vd, VMX_DSAH, 0);
    if (vmx_ask(c, VMXC_ACTIVATE))
        return 1;
    c->run = 1;
    hm_wr32(c->pt, VMX_RXPROD, c->prod);
    hm_wr32(c->vd, VMX_CMD, VMXC_RXMODE);
    return 0;
}

static void vmx_reap(struct vmx *c)     /* fertige Sendeplaetze           */
{
    while (c->r.txn && VMX_TC(c)->gen >> 15 == c->tcg) {
        c->r.tx_ok++;
        c->r.txn--;
        if (++c->r.txd == VMX_TN) {
            c->r.txd = 0;
            c->tcg ^= 1;
        }
    }
}

static uint8_t vmx_irq(struct vmx *c)
{
    uint32_t e;
    if (c->on) {                        /* sonst Abfragebetrieb           */
        if (!hm_rd32(c->vd, VMX_ICR))   /* Lesen quittiert                */
            return 0;
        if (c->mask == 1)
            hm_wr32(c->pt, VMX_IMR, 1);
    }
    e = VMX_M32(c, VMXS_ECR);
    if (e) {
        hm_wr32(c->vd, VMX_ECR, e);
        if (e & 3) {                    /* eine Schlange steht            */
            hm_wr32(c->vd, VMX_CMD, VMXC_QSTATUS);
            c->err = 1;
        }
    }
    vmx_reap(c);
    return 1;
}

static void vmx_unmask(struct vmx *c, uint8_t txwait)
{
    (void)txwait;
    if (!c->on)
        VMX_M8(c, VMXS_ICTRL) = 0;
    c->on = 1;
    hm_wr32(c->pt, VMX_IMR, 0);
}

static HWMEM vmx_rx(struct vmx *c)
{
    volatile struct vmx_cd HWPTR d;
    uint16_t s, i, n;
    for (;;) {
        d = VMX_RC(c);
        if (d->gen >> 15 != c->rcg)
            return 0;
        s = d->idx;
        i = s & 0x0FFF;
        /* die Karte darf Plaetze auslassen */
        for (n = c->nb; c->slot != i && n; n--)
            vmx_give(c);
        if (c->slot != i)
            c->err = 1;                 /* unmoeglicher Platz             */
        c->r.len = d->len & 0x3FFF;
        if (++c->rci == VMX_RN) {
            c->rci = 0;
            c->rcg ^= 1;
        }
        /* Anfang und Ende in einem Puffer, kein Fehler */
        if (!c->err && s >> 14 == 3 && !(d->len & 0x4000) && c->r.len >= 14 && c->r.len <= 1518)
            return vmx_rb(c, c->rb);
        if (c->r.len || !(s & 0x4000))  /* leer: nur Platz zurueck        */
            c->r.rx_err++;
        vmx_give(c);
    }
}

static void vmx_rxdone(struct vmx *c)
{
    c->r.rx_ok++;
    vmx_give(c);
}

static void vmx_more(struct vmx *c)     /* meist sieht die Karte selbst nach */
{
    if (VMX_M8(c, VMX_ORQ + VMXQ_UPDRX))
        hm_wr32(c->pt, VMX_RXPROD, c->prod);
}

static void vmx_tell(struct vmx *c)
{
    VMX_M16(c, VMX_OTQ + VMXQ_DEFER) = 0;
    hm_wr32(c->pt, VMX_TXPROD, c->r.txi);
}

/* gesammelte Rahmen melden; solange die Karte ohnehin nachsieht, setzt sie
   txThreshold hoch und braucht es nicht */
static void vmx_push(struct vmx *c)
{
    uint16_t n;
    if (c->held) {
        n = VMX_M16(c, VMX_OTQ + VMXQ_DEFER) + c->held;
        VMX_M16(c, VMX_OTQ + VMXQ_DEFER) = n;
        if (n >= VMX_M32(c, VMX_OTQ + VMXQ_THRESH))
            vmx_tell(c);
    }
    c->held = 0;
}

static HWMEM vmx_txbuf(struct vmx *c)
{
    vmx_reap(c);
    if (c->err)
        return 0;                       /* die Huelle startet dann neu    */
    if (c->r.txn >= (c->tx ? VMX_TN - 1 : VMX_N)) {
        if (c->held || VMX_M16(c, VMX_OTQ + VMXQ_DEFER))
            vmx_tell(c);
        c->held = 0;
        return 0;
    }
    return vmx_tb(c);
}

static void vmx_send(struct vmx *c, uint16_t len)
{
    volatile struct vmx_td HWPTR d = VMX_TD(c, c->r.txi);
    HWMEM t = vmx_tb(c);
    while (len < 60)
        t[len++] = 0;
    d->addr = c->tx ? c->physt[c->r.txi / VMX_NTB] + c->r.txi % VMX_NTB * VMX_BSZ :
                      c->r.phys + VMX_OTB + c->r.txi % VMX_N * VMX_BSZ;
    d->addr_hi = 0;
    d->mss = d->tag = 0;
    d->flags = 0x3000;                  /* EOP, Fertigmeldung             */
    d->len = len | (c->tg ? 0x4000 : 0);        /* zuletzt                */
    if (++c->r.txi == VMX_TN) {
        c->r.txi = 0;
        c->tg ^= 1;
    }
    c->r.txn++;
    if (++c->held >= VMX_TB || !c->cork)
        vmx_push(c);
}

static uint16_t vmx_link(struct vmx *c)
{
    uint32_t v = vmx_ask(c, VMXC_LINK);
    uint16_t s = (uint16_t)(v >> 16);   /* Mbit                           */
    if (!(v & 1))
        return 0;
    return 3 | (s >= 2550 ? 255 : s / 10) << 8;
}

static void vmx_count(struct vmx *c)
{
    vmx_reap(c);
    hm_wr32(c->vd, VMX_CMD, VMXC_STATS);
    c->r.rx_miss = c->miss0 + VMX_M32(c, VMX_ORQ + VMXQ_ERR1);
    c->r.tx_err = c->terr0 + VMX_M32(c, VMX_OTQ + VMXQ_ERR1) +
                  VMX_M32(c, VMX_OTQ + VMXQ_ERR2);
}

#endif
