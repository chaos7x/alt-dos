/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - E100.SYS: Intel PRO/100 (8255x) - 82557, 82558, 82559,
 * 82559ER, 82550/82551 und die 82562-Netzteile der ICH-Chipsaetze
 * (PCI 8086h:1229h, 1209h, 1029h/1030h, 103xh, 105xh, 106xh, 109xh,
 * 2449h, 2459h, 245Dh, 27DCh).
 *
 * Register ueber den I/O-Bereich (BAR 1, 32 Byte). Basis von CU und RU
 * ist 0 - alle Verweise sind physische Adressen. Einfacher Betrieb
 * ("simplified"): Empfangsrahmen (RFD) und Sendebloecke (TCB) tragen die
 * Daten selbst hinter dem 16-Byte-Kopf. 16 RFD und 8 Befehlsbloecke zu je
 * 1.536 Byte in einem DH_DMABUF-Puffer, beide Ringe mit wanderndem
 * EL-Bit; geht CU oder RU vorher in den Leerlauf (Befehl schon geholt),
 * startet der Treiber sie am naechsten offenen Block neu (CNA/RNR).
 * Configure und Promiscuous laufen ueber denselben Befehlsring.
 * MAC aus dem seriellen EEPROM (Wort 0-2, Adressbreite wird erkannt),
 * Verbindung ueber das MDI (PHY-Adresse aus EEPROM-Wort 6).
 * Mehrfachempfang: alle (Configure Byte 21, NF_ALLMULTI).
 * Nachschlagewerk: Intel "8255x 10/100 Mbps Ethernet Controller Family
 * Open Source Software Developer Manual"; Nachbildung in 86Box/QEMU nur
 * gelesen.
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC.
 */
#include "drvlib.h"
#include "netlib.h"
#include "drvinfo.h"

/* 32-Bit-Ports (386, PCI) */
unsigned long inl(unsigned port);
#pragma aux inl = "in eax,dx" "mov edx,eax" "shr edx,16" \
    __parm [__dx] __value [__dx __ax] __modify __exact [__ax __dx];
void outl(unsigned port, unsigned lo, unsigned hi);
#pragma aux outl = "push ebx" "shl ebx,16" "mov bx,ax" "xchg eax,ebx" \
    "out dx,eax" "xchg eax,ebx" "pop ebx" \
    __parm [__dx] [__ax] [__bx] __modify __exact [];
unsigned irq_save(void);
#pragma aux irq_save = "pushf" "pop ax" "cli" __value [__ax];
void irq_rest(unsigned f);
#pragma aux irq_rest = "push ax" "popf" __parm [__ax];

/* SCB (System Control Block) */
#define SCB_ST   0x00                   /* Byte: CU (Bit 7-6), RU (5-2)    */
#define SCB_ACK  0x01                   /* STAT/ACK, 1 schreiben quittiert */
#define SCB_CMD  0x02                   /* Befehl: CUC (7-4), RUC (2-0)    */
#define SCB_MASK 0x03                   /* Bit 0: alle Interrupts aus      */
#define SCB_PTR  0x04                   /* allgemeiner Zeiger              */
#define PORT     0x08
#define EECTL    0x0E
#define MDICTL   0x10

#define A_CX     0x80                   /* Befehl fertig (I-Bit)           */
#define A_FR     0x40                   /* Rahmen empfangen                */
#define A_CNA    0x20                   /* CU nicht mehr aktiv             */
#define A_RNR    0x10                   /* RU nicht mehr bereit            */
#define A_ALL    0xFC

#define CUC_START 0x10
#define CUC_BASE  0x60
#define RUC_START 0x01
#define RUC_BASE  0x06

#define CU_STATE() ((inp(io + SCB_ST) >> 6) & 3)        /* 0 Leerlauf     */
#define RU_STATE() ((inp(io + SCB_ST) >> 2) & 15)       /* 4 bereit       */

#define C_EL     0x8000                 /* letzter Block                   */
#define S_C      0x8000                 /* fertig                          */
#define S_OK     0x2000

#define CMD_IA   1
#define CMD_CFG  2
#define CMD_TX   4

#define EE_SK    1
#define EE_CS    2
#define EE_DI    4
#define EE_DO    8

#define NRX      16
#define NTX      8
#define BSZ      1536
#define RSZ      1520                   /* Datenplatz je RFD               */
#define BUFSZ    ((NRX + NTX) * BSZ)    /* 36.864 Byte                     */

struct blk {                            /* RFD bzw. Befehlsblock (CB)      */
    unsigned status, cmd;
    unsigned long link;
    unsigned long p8;                   /* RBD/TBD-Adresse, FFFFFFFFh      */
    unsigned cnt;                       /* Laenge (RFD: Bit 13-0, EOF 15)  */
    unsigned size;                      /* RFD: Platz; TCB: Schwelle       */
    unsigned char d[BSZ - 16];
};

static unsigned io, irq, ploc, phy, dev;
static unsigned bsel;
static unsigned long bphys;
static unsigned rxcur;                  /* naechster erwarteter RFD        */
static unsigned txhead, txtail, txn;    /* Befehlsring: aelteste, frei, Zahl */
static int ifc = -1;
static unsigned irq_on;
static unsigned char promisc;
static struct net_reg reg;
static struct net_pkt rp;               /* DS, nicht Stapel (SS != DS)     */
static struct net_stats st;
static char line[100];

/* Configure: 22 Byte, Werte nach dem Handbuch (82557-kompatibel: Standard-
   TCB, einfache Zaehler, MII, Polsterung beim Senden, alle Mehrfachen) */
static unsigned char cfg[22] = {
    0x16, 0x08, 0x00, 0x00, 0x00, 0x00, 0x32, 0x02,
    0x01, 0x00, 0x2E, 0x00, 0x60, 0x00, 0xF2, 0x48,
    0x00, 0x40, 0xF2, 0x80, 0x3F, 0x0D
};

static struct blk __far *B(unsigned i) { return MK_FP(bsel, i * BSZ); }
static unsigned long phys(unsigned i) { return bphys + (unsigned)(i * BSZ); }

static void scb_cmd(unsigned char c, unsigned long p)
{
    unsigned k;
    for (k = 0; k < 30000 && inp(io + SCB_CMD); k++)
        ;                               /* voriger Befehl angenommen       */
    outl(io + SCB_PTR, (unsigned)p, (unsigned)(p >> 16));
    outp(io + SCB_CMD, c);
}

/* Empfang: alle fertigen RFD an den Stapel, EL wandert mit */
static void rx(void)
{
    struct blk __far *r;
    unsigned k, len;

    for (k = 0; k < NRX; k++) {
        r = B(rxcur);
        if (!(r->status & S_C))
            break;
        len = r->cnt & 0x3FFF;
        if ((r->status & S_OK) && len >= 14 && len <= 1514) {
            rp.ifc = ifc;
            rp.len = len;
            if (devhlp(DH_NETRX, 0, (unsigned)&rp, 0) == 0) {
                fmove(MK_FP(rp.sel, rp.off), r->d, len);
                devhlp(DH_NETRXDONE, 0, (unsigned)&rp, 0);
                st.rx_ok++;
            } else
                st.rx_drop++;
        } else
            st.rx_err++;
        r->status = 0;
        r->cnt = 0;
        r->cmd = C_EL;                  /* neues Ende, altes Ende frei     */
        B((rxcur + NRX - 1) % NRX)->cmd = 0;
        rxcur = (rxcur + 1) % NRX;
    }
    if (RU_STATE() != 4)                /* RU stand am Ende: neu starten   */
        scb_cmd(RUC_START, phys(rxcur));
}

/* fertige Befehlsbloecke freigeben */
static void reap(void)
{
    struct blk __far *c;
    while (txn) {
        c = B(NRX + txhead);
        if (!(c->status & S_C))
            break;
        if ((c->cmd & 7) == CMD_TX) {
            if (c->status & S_OK)
                st.tx_ok++;
            else
                st.tx_err++;
        }
        txhead = (txhead + 1) % NTX;
        txn--;
    }
}

/* CU im Leerlauf, aber noch offene Bloecke: am aeltesten weitermachen */
static void kick(void)
{
    unsigned k;
    for (k = 0; k < 30000 && inp(io + SCB_CMD); k++)
        ;
    if (txn && CU_STATE() == 0)
        scb_cmd(CUC_START, phys(NRX + txhead));
}

/* naechsten freien Befehlsblock holen (mit CLI rufen), -1 = Ring voll */
static int q_get(void)
{
    if (txn >= NTX) {
        reap();
        if (txn >= NTX)
            return -1;
    }
    return NRX + txtail;
}

/* Block anhaengen: EL auf den neuen, beim vorigen weg, ggf. CU starten */
static void q_go(unsigned cmd)
{
    struct blk __far *c = B(NRX + txtail);
    c->status = 0;
    c->link = phys(NRX + (txtail + 1) % NTX);
    c->cmd = cmd | C_EL;
    B(NRX + (txtail + NTX - 1) % NTX)->cmd &= ~C_EL;
    txtail = (txtail + 1) % NTX;
    txn++;
    kick();
}

static int q_cfg(void)                  /* Configure in den Ring           */
{
    unsigned f = irq_save(), i;
    int b = q_get();
    unsigned char __far *d;
    if (b < 0) {
        irq_rest(f);
        return -1;
    }
    d = (unsigned char __far *)B(b) + 8;
    cfg[15] = (unsigned char)((cfg[15] & ~1) | promisc);
    for (i = 0; i < 22; i++)
        d[i] = cfg[i];
    q_go(CMD_CFG);
    irq_rest(f);
    return b;
}

static void e_irq(unsigned n)
{
    unsigned s, k;
    (void)n;
    for (k = 0; k < 16 && ((s = inp(io + SCB_ACK)) & A_ALL); k++) {
        outp(io + SCB_ACK, (unsigned char)s);
        if (s & (A_FR | A_RNR))
            rx();
        if (s & (A_CX | A_CNA)) {
            reap();
            kick();
        }
    }
}

/* Stapel -> Karte */
static unsigned e_send(void __far *v)
{
    struct net_pkt __far *p = v;
    struct blk __far *c;
    unsigned len = p->len, f;
    int b;

    if (len > 1514)
        return NS_ERR;
    f = irq_save();
    b = q_get();
    if (b < 0) {
        irq_rest(f);
        return NS_FULL;
    }
    c = B(b);
    fmove(c->d, MK_FP(p->sel, p->off), len);
    while (len < 60)
        c->d[len++] = 0;
    c->p8 = 0xFFFFFFFFUL;               /* kein TBD: Daten im Block        */
    c->cnt = len | 0x8000;              /* EOF                             */
    c->size = 0x00E0;                   /* Sendeschwelle, 0 TBD            */
    q_go(CMD_TX);
    irq_rest(f);
    return NS_OK;
}

/* PHY-Register lesen */
static unsigned mdi(unsigned r)
{
    unsigned long v;
    unsigned k;
    outl(io + MDICTL, 0, 0x0800 | (phy << 5) | r);      /* Lesen           */
    for (k = 0; k < 5000; k++) {
        v = inl(io + MDICTL);
        if (v & 0x10000000UL)
            return (unsigned)v;
    }
    return 0xFFFF;
}

/* Bit 0 Verbindung, Bit 1 Vollduplex, ab Bit 8 Tempo in 10 Mbit */
static unsigned link_state(void)
{
    unsigned s, a, c;
    (void)mdi(1);                       /* Verbindungsbit haelt Abbrueche  */
    s = mdi(1);
    if (s == 0xFFFF)
        return 1 | 10 << 8;             /* kein PHY lesbar: annehmen       */
    c = mdi(0);
    a = mdi(4) & mdi(5);
    if ((c & 0x1000) && (s & 0x20) && (a & 0x1E0))      /* ausgehandelt   */
        return (s & 4 ? 1 : 0) | (a & 0x140 ? 2 : 0) | (a & 0x180 ? 10 : 1) << 8;
    return (s & 4 ? 1 : 0) | (c & 0x100 ? 2 : 0) | (c & 0x2000 ? 10 : 1) << 8;
}

static unsigned e_ctl(void __far *v)
{
    struct net_ctl __far *c = v;
    switch (c->cmd) {
    case NC_LINK:
        c->result = link_state();
        return 0;
    case NC_MCAST:                      /* alle Mehrfachen kommen durch    */
        return 0;
    case NC_PROMISC:
        promisc = c->arg ? 1 : 0;
        return q_cfg() < 0;
    case NC_POLL:
        if (!irq_on)
            e_irq(0);
        return 0;
    case NC_STATS:
        fmove(MK_FP(c->sel, c->off), &st, sizeof(st));
        return 0;
    }
    return 1;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const unsigned ids[] = {
    0x1229, 0x1209, 0x1029, 0x1030, 0x1031, 0x1032, 0x1033, 0x1034,
    0x1038, 0x1039, 0x103A, 0x103B, 0x103C, 0x103D, 0x103E, 0x1050,
    0x1051, 0x1059, 0x1064, 0x1065, 0x1066, 0x1067, 0x1068, 0x1069,
    0x106A, 0x106B, 0x1091, 0x1092, 0x1093, 0x1094, 0x1095, 0x2449,
    0x2459, 0x245D, 0x27DC, 0
};

static void ee_out(unsigned v)
{
    outp(io + EECTL, (unsigned char)v);
    (void)inp(io + EECTL);              /* je Flanke etwas warten (> 1 us) */
    (void)inp(io + EECTL);
    (void)inp(io + EECTL);
}

static unsigned ee_clk(unsigned b)      /* ein Bit hinaus, DO zurueck      */
{
    unsigned d;
    ee_out(EE_CS | b);
    ee_out(EE_CS | b | EE_SK);
    d = inp(io + EECTL) & EE_DO;
    ee_out(EE_CS | b);
    return d;
}

static unsigned abits;

static unsigned ee_word(unsigned a)
{
    unsigned i, v = 0, x = 6 << abits | a;
    ee_out(EE_CS);
    for (i = 3 + abits; i--; )
        (void)ee_clk(x >> i & 1 ? EE_DI : 0);
    for (i = 0; i < 16; i++)
        v = v << 1 | (ee_clk(0) ? 1 : 0);
    ee_out(0);
    return v;
}

/* Adressbreite: Lesebefehl, Adressbits 0 bis das EEPROM DO auf 0 zieht */
static void ee_width(void)
{
    unsigned i;
    ee_out(EE_CS);
    (void)ee_clk(EE_DI);
    (void)ee_clk(EE_DI);
    (void)ee_clk(0);
    for (abits = 1; abits <= 8; abits++)
        if (!ee_clk(0))
            break;
    if (abits > 8)
        abits = 6;
    for (i = 0; i < 16; i++)
        (void)ee_clk(0);
    ee_out(0);
}

static unsigned wait_done(int b)        /* 0 = Block fertig und gut        */
{
    unsigned k;
    for (k = ticks(); !(B(b)->status & S_C); ) {
        reap();
        kick();
        if ((unsigned)(ticks() - k) > 50)
            return 1;
    }
    return !(B(b)->status & S_OK);
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    struct blk __far *c;
    unsigned long v;
    unsigned i, k, rev;
    int b;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    for (i = 0; ids[i]; i++)
        if ((ploc = pci_find(0x8086, ids[i], 0)) != 0xFFFF)
            break;
    if (!ids[i]) {
        dputs("  E100.SYS: keine Intel PRO/100 (8255x) gefunden\n");
        return;
    }
    dev = ids[i];
    rev = (unsigned)pci_rd(ploc, 0x08) & 0xFF;
    v = pci_rd(ploc, 0x14);             /* BAR 1: I/O                      */
    if (!(v & 1)) {
        dputs("  E100.SYS: BAR 1 ist kein I/O-Bereich\n");
        return;
    }
    io = (unsigned)v & 0xFFFC;
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    if (claim(RES_IO, io, 0x20)) {
        dputs("  E100.SYS: Ports geh\x94ren schon einem anderen Treiber\n");
        return;
    }
    v = pci_rd(ploc, 0x04);
    pci_wr(ploc, 0x04, (unsigned)v | 0x0005, 2);        /* I/O + Busmaster */
    bsel = devhlp(DH_DMABUF, 0, BUFSZ, (unsigned)&bphys);
    if (!bsel) {
        dputs("  E100.SYS: kein Speicher f\x81r die Puffer\n");
        return;
    }
    promisc = has_opt(r->args, "/PROMISC") ? 1 : 0;

    outl(io + PORT, 0, 0);              /* Software-Reset                  */
    for (k = ticks(); (unsigned)(ticks() - k) < 2; )
        ;
    outp(io + SCB_MASK, 1);
    outp(io + SCB_ACK, A_ALL);
    scb_cmd(CUC_BASE, 0);               /* Basis 0: physische Adressen     */
    scb_cmd(RUC_BASE, 0);

    ee_width();
    for (i = 0; i < 3; i++) {
        k = ee_word(i);
        reg.mac[2 * i] = (unsigned char)k;
        reg.mac[2 * i + 1] = (unsigned char)(k >> 8);
    }
    if ((reg.mac[0] & 1) || !(reg.mac[0] | reg.mac[1] | reg.mac[2] |
                              reg.mac[3] | reg.mac[4] | reg.mac[5])) {
        dputs("  E100.SYS: keine g\x81ltige MAC im EEPROM\n");
        return;
    }
    k = ee_word(6);
    phy = k == 0xFFFF ? 1 : k & 31;

    for (i = 0; i < NRX; i++) {         /* Empfangsring                    */
        c = B(i);
        c->status = 0;
        c->cmd = i == NRX - 1 ? C_EL : 0;
        c->link = phys((i + 1) % NRX);
        c->p8 = 0xFFFFFFFFUL;
        c->cnt = 0;
        c->size = RSZ;
    }
    for (i = 0; i < NTX; i++) {
        c = B(NRX + i);
        c->status = S_C;
        c->cmd = C_EL;
    }
    txhead = txtail = txn = 0;
    rxcur = 0;

    b = q_cfg();
    if (b < 0 || wait_done(b)) {
        dputs("  E100.SYS: Karte nimmt die Einstellungen nicht an\n");
        return;
    }
    b = q_get();                        /* eigene Adresse                  */
    for (i = 0; i < 6; i++)
        ((unsigned char __far *)B(b))[8 + i] = reg.mac[i];
    q_go(CMD_IA);
    if (wait_done(b)) {
        dputs("  E100.SYS: Karte nimmt die MAC nicht an\n");
        return;
    }
    scb_cmd(RUC_START, phys(0));

    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 : set_irq(irq | IRQ_SHARE, e_irq) ? 1 : 0) : 3;
    irq_on = k == 0;
    outp(io + SCB_ACK, A_ALL);
    outp(io + SCB_MASK, irq_on ? 0 : 1);

    reg.version = 1;
    reg.size = sizeof(reg);
    reg.mtu = 1500;
    reg.features = NF_ALLMULTI;
    reg.send_off = fent(0, e_send);
    reg.ctl_off = fent(1, e_ctl);
    scat(reg.name, "E100");
    reg.irq = irq_on ? irq : 0;
    reg.io = io;
    ifc = (int)devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc < 0 || ifc >= NNETIF) {
        outp(io + SCB_MASK, 1);
        outl(io + PORT, 2, 0);          /* selektiver Reset: CU/RU halten  */
        if (irq_on)
            unset_irq(irq);
        dputs("  E100.SYS: kein Platz f\x81r eine weitere Netzwerkkarte\n");
        return;
    }

    p = scat(line, "  i");
    p = scat(p, dev == 0x1209 ? "82559ER" : dev != 0x1229 ? "82562 (ICH)" :
                rev < 4 ? "82557" : rev < 6 ? "82558" : rev < 12 ? "82559" :
                "82550/82551");
    p = scat(p, " (");
    p = hex(p, ploc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (ploc >> 3) & 31, 2);
    p = scat(p, ") an ");
    p = hex(p, io, 4);
    p = scat(p, "h, IRQ ");
    p = udec(p, irq);
    p = scat(p, k == 1 ? " belegt" : k == 2 ? " nicht benutzt" : k == 3 ? " ung\x81ltig" : "");
    p = scat(p, ", MAC ");
    for (i = 0; i < 6; i++) {
        p = hex(p, reg.mac[i], 2);
        if (i < 5)
            *p++ = ':';
    }
    k = link_state();
    p = scat(p, !(k & 1) ? ", kein Kabel" : k >> 8 == 10 ? ", 100 Mbit" : ", 10 Mbit");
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
        NET_INFO(r, DRVB_PCI, DRVF_DMA, ploc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Karte anhalten      */
        outp(io + SCB_MASK, 1);
        outl(io + PORT, 2, 0);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
