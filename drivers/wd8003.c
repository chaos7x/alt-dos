/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - DP8390-Karten mit gemeinsamem Speicher (ISA)
 *
 * WD8003.SYS: Western Digital/SMC WD8003E/EB/W, WD8013EBT/EP/W ("SMC
 * Elite", 8 und 16 Bit). 3C503.SYS (dieselbe Quelle mit -DEL2): 3Com
 * EtherLink II. Nur 286-Befehle: die Treiber sollen auch unter 5.x laufen.
 *
 * Anders als die NE2000 (Remote-DMA ueber einen Datenport) blenden diese
 * Karten ihren Puffer (8 oder 16 KB) in den oberen Speicher ein (C800h-
 * DC00h); der Treiber greift ueber DH_PHYSMAP darauf zu. Seiten: die
 * ersten sechs (1,5 KB) Sendepuffer, der Rest Empfangsring. Der WD8013
 * schaltet den 16-Bit-Zugriff (LAAR MEM16) nur waehrend des Kopierens
 * ein, damit andere 8-Bit-Karten im selben 128-KB-Block nicht stoeren
 * (wie Linux wd.c).
 *
 * Suche (erst lesen):
 *   WD: 280h, 300h, 240h, 260h, 2A0h, 2C0h, 340h, 380h, 200h, 220h. Ein
 *       Port gilt, wenn die Bytes 8-Fh (Adresse, Kartentyp, Pruefbyte)
 *       zusammen FFh ergeben und Typ und Adresse plausibel sind. Speicher:
 *       Karten mit Schnittstellenchip (Typ 2xh) melden ihn selbst, sonst
 *       /M:D000 (Vorgabe D000h); vorher muss der Bereich leer sein (FFh).
 *   3C503: 300h, 310h, 330h, 350h, 250h, 280h, 2A0h, 2E0h. Das Register
 *       BCFR (Basis + 403h) muss genau den Port melden, PCFR (404h) den
 *       Speicher (DC00h, D800h, CC00h, C800h), die Adresse mit der Kennung
 *       von 3Com beginnen. Ohne gemeinsamen Speicher (Steckbruecke) lehnt
 *       der Treiber ab.
 * Den IRQ sucht der Treiber wie NE2000.SYS (Remote-DMA mit 0 Byte, IRR
 * der PICs); der 3C503 waehlt ihn in Software (IDCFR: 3, 4, 5, 2/9).
 * Schalter: /P:280 /I:3 /M:D000 /NOIRQ /PROMISC, beim 3C503 /AUI (aeus-
 * serer Transceiver statt BNC). Nachschlagewerke: Datenblatt DP8390D,
 * Linux wd.c/3c503.c und 86Box net_wd8003.c/net_3c503.c nur gelesen.
 */
#include "drvlib.h"
#ifdef EL2
#define NET_WATCH "3C503"
#else
#define NET_WATCH "WD8003"
#endif
#include "netlib.h"
#include "drvinfo.h"

#define CR      0x00
#define PSTART  0x01
#define PSTOP   0x02
#define BNRY    0x03
#define TPSR    0x04
#define TBCR0   0x05
#define TBCR1   0x06
#define ISR     0x07
#define RBCR0   0x0A
#define RBCR1   0x0B
#define RCR     0x0C
#define TCR     0x0D
#define DCR     0x0E
#define IMR     0x0F
#define CNTR0   0x0D                    /* lesen, Seite 0                  */
#define CURR    0x07                    /* Seite 1                         */

#define C_STOP  0x01
#define C_START 0x02
#define C_TXP   0x04
#define C_RREAD 0x08
#define C_NODMA 0x20
#define C_PAGE1 0x40

#define I_PRX   0x01
#define I_PTX   0x02
#define I_RXE   0x04
#define I_TXE   0x08
#define I_OVW   0x10
#define I_CNT   0x20
#define I_RDC   0x40
#define I_RST   0x80

#ifdef EL2
#define DRVNAME "3C503.SYS"
#define NIC     0x000                   /* DP8390 an Basis + 0..0Fh        */
#define GA_PSTR 0x400                   /* Gate-Array                      */
#define GA_PSPR 0x401
#define GA_BCFR 0x403
#define GA_PCFR 0x404
#define GA_GACFR 0x405
#define GA_CTRL 0x406
#define GA_IDCFR 0x408
#define CT_RST  0x01
#define CT_XSEL 0x02                    /* eingebauter Transceiver (BNC)   */
#define CT_EALO 0x04                    /* Adress-PROM an Basis + 0..0Fh   */
#define GAC_RAM 0x49                    /* TCM, RSEL, MBS0: Speicher an    */
#define GAC_NIM 0x80                    /* Interrupt der Karte gesperrt    */
#define MPAGE0  0x20                    /* Kartenseite am Fensteranfang    */
#else
#define DRVNAME "WD8003.SYS"
#define NIC     0x010                   /* DP8390 an Basis + 10h..1Fh      */
#define W_MSR   0x00                    /* Steuerung: A13-A18, MENB, RST   */
#define W_ICR   0x01                    /* Bit 0: 16-Bit-Steckplatz        */
#define W_IRR   0x04                    /* Bit 7: Interrupt ein            */
#define W_LAAR  0x05                    /* A19-A23, LAN16, MEM16           */
#define MSR_RST 0x80
#define MSR_MENB 0x40
#define LA_LAN16 0x40
#define LA_MEM16 0x80
#define MPAGE0  0x00
#endif

static unsigned base, io, irq, w16, txpage, rxs, pstop, msize, msel;
static unsigned irq_on, rcr = 0x0C;     /* Rundruf + Mehrfach              */
static unsigned long mphys;
static unsigned char txbusy;
static int ifc = -1;
static struct net_reg reg;
static struct net_pkt rp;
static struct net_stats st;
static unsigned char hdr[4];
static char line[110];
static const char *kind;
#ifdef EL2
static unsigned ctrl = CT_XSEL;
#else
static unsigned laar;                   /* LAAR ohne MEM16                 */
#endif

static unsigned char rd(unsigned r) { return inp(io + r); }
static void wr(unsigned r, unsigned v) { outp(io + r, (unsigned char)v); }

/* Kartenspeicher ab Seite pg (im Fenster) */
static unsigned char __far *win(unsigned pg)
{
    return MK_FP(msel, (pg - MPAGE0) << 8);
}

#ifdef EL2
#define mem16_on()
#define mem16_off()
#else
static void mem16_on(void)
{
    if (w16)
        outp(base + W_LAAR, (unsigned char)(laar | LA_MEM16));
}
static void mem16_off(void)
{
    if (w16)
        outp(base + W_LAAR, (unsigned char)laar);
}
#endif

/* ---- Empfang --------------------------------------------------------- */
static void rx(void)
{
    unsigned nxt, cur, len, first, k;
    unsigned char __far *d;
    unsigned char __far *s;

    mem16_on();
    for (k = 0; k < 32; k++) {
        wr(CR, C_NODMA | C_PAGE1 | C_START);
        cur = rd(CURR);
        wr(CR, C_NODMA | C_START);
        nxt = rd(BNRY) + 1;
        if (nxt >= pstop)
            nxt = rxs;
        if (nxt == cur)
            break;
        s = win(nxt);
        hdr[0] = s[0];
        hdr[1] = s[1];
        hdr[2] = s[2];
        hdr[3] = s[3];
        len = (hdr[2] | (unsigned)hdr[3] << 8) - 4;
        if (len < 14 || len > 1522 || hdr[1] < rxs || hdr[1] >= pstop) {
            st.rx_err++;                /* Kopf kaputt: Ring leeren        */
            wr(BNRY, cur == rxs ? pstop - 1 : cur - 1);
            break;
        }
        if (len > 1518)
            len = 1518;
        if (hdr[0] & 1) {               /* fehlerfrei empfangen            */
            rp.ifc = ifc;
            rp.len = len;
            if (devhlp(DH_NETRX, 0, (unsigned)&rp, 0) == 0) {
                d = MK_FP(rp.sel, rp.off);
                first = (pstop - nxt) * 256 - 4;    /* bis zum Ringende    */
                if (len > first) {
                    fmove(d, s + 4, first);
                    fmove(d + first, win(rxs), len - first);
                } else
                    fmove(d, s + 4, len);
                devhlp(DH_NETRXDONE, 0, (unsigned)&rp, 0);
                st.rx_ok++;
            } else
                st.rx_drop++;
        } else
            st.rx_err++;
        nxt = hdr[1];
        wr(BNRY, nxt == rxs ? pstop - 1 : nxt - 1);
    }
    mem16_off();
}

/* Ring uebergelaufen: wie im Datenblatt anhalten, leeren, weiter */
static void overrun(void)
{
    unsigned k, tx = rd(CR) & C_TXP, resend;
    wr(CR, C_NODMA | C_STOP);
    for (k = 0; k < 5000; k++)          /* ~2 ms warten                    */
        rd(ISR);
    wr(RBCR0, 0);
    wr(RBCR1, 0);
    resend = tx && !(rd(ISR) & (I_PTX | I_TXE));
    wr(TCR, 0x02);                      /* Schleife intern                 */
    wr(CR, C_NODMA | C_START);
    rx();
    wr(ISR, I_OVW);
    wr(TCR, 0x00);
    if (resend)
        wr(CR, C_NODMA | C_START | C_TXP);
    st.rx_err++;
}

static void service(void)
{
    unsigned s, k;
    for (k = 0; k < 8 && ((s = rd(ISR)) & (I_PRX | I_PTX | I_RXE | I_TXE | I_OVW | I_CNT)); k++) {
        if (s & I_OVW) {
            overrun();
            continue;
        }
        wr(ISR, s & (I_PRX | I_PTX | I_RXE | I_TXE | I_CNT));
        if (s & (I_PRX | I_RXE))
            rx();
        if (s & (I_PTX | I_TXE)) {
            txbusy = 0;
            if (s & I_PTX)
                st.tx_ok++;
            else
                st.tx_err++;
        }
        if (s & I_CNT) {                /* Fehlerzaehler lesen = loeschen  */
            rd(CNTR0);
            rd(CNTR0 + 1);
            rd(CNTR0 + 2);
        }
    }
}

static void card_irq(unsigned n)
{
    (void)n;
    service();
}

/* ---- Senden ---------------------------------------------------------- */
static unsigned card_send(void __far *v)
{
    struct net_pkt __far *p = v;
    unsigned len = p->len, n;
    unsigned char __far *t;

    if (len > 1514)
        return NS_ERR;
    if (!irq_on)
        service();                      /* ohne IRQ: hier nachsehen        */
    if (txbusy) {
        if (rd(CR) & C_TXP) {
            if (tx_stuck(1)) {          /* Sender steht: Karte anhalten,  */
                wr(CR, C_NODMA | C_STOP);       /* Empfangsring bleibt    */
                for (n = 0; n < 5000; n++)
                    (void)rd(ISR);
                txbusy = 0;
                wr(CR, C_NODMA | C_START);
            }
            return NS_FULL;
        }
        txbusy = 0;                     /* fertig, IRQ kam nicht           */
    }
    (void)tx_stuck(0);
    t = win(txpage);
    mem16_on();
    fmove(t, MK_FP(p->sel, p->off), len);
    for (n = len; n < 60; n++)
        t[n] = 0;
    mem16_off();
    txbusy = 1;
    wr(TPSR, txpage);
    wr(TBCR0, n);
    wr(TBCR1, n >> 8);
    wr(CR, C_NODMA | C_START | C_TXP);
    return NS_OK;
}

static unsigned mc_bit(const unsigned char __far *a)
{
    unsigned long c = 0xFFFFFFFFUL;
    unsigned i, k;
    unsigned char b;
    for (i = 0; i < 6; i++)
        for (b = a[i], k = 0; k < 8; k++, b >>= 1)
            c = (c << 1) ^ (((unsigned)(c >> 31) ^ b) & 1 ? 0x04C11DB7UL : 0);
    return (unsigned)(c >> 26);
}

static unsigned card_ctl(void __far *v)
{
    struct net_ctl __far *c = v;
    unsigned char m[8];
    unsigned i, b;
    switch (c->cmd) {
    case NC_LINK:                       /* DP8390 kennt keinen Status     */
        c->result = 1 | (1 << 8);       /* "verbunden, 10 Mbit"           */
        return 0;
    case NC_MCAST:
        for (i = 0; i < 8; i++)
            m[i] = 0;
        for (i = 0; i + 6 <= c->len; i += 6) {
            b = mc_bit((unsigned char __far *)MK_FP(c->sel, c->off) + i);
            m[b >> 3] |= (unsigned char)(1 << (b & 7));
        }
        wr(CR, C_NODMA | C_PAGE1 | C_START);
        for (i = 0; i < 8; i++)
            wr(8 + i, m[i]);
        wr(CR, C_NODMA | C_START);
        return 0;
    case NC_PROMISC:
        rcr = c->arg ? 0x1C : 0x0C;
        wr(RCR, rcr);
        return 0;
    case NC_POLL:
        if (!irq_on)
            service();
        return 0;
    case NC_STATS:
        if (!irq_on)
            service();
        fmove(MK_FP(c->sel, c->off), (void __far *)&st, sizeof(st));
        return 0;
    }
    return 1;
}

static void card_stop(void)
{
    wr(IMR, 0);
    wr(CR, C_NODMA | C_STOP);
#ifdef EL2
    outp(base + GA_GACFR, GAC_RAM | GAC_NIM);
#else
    outp(base + W_MSR, (unsigned char)((mphys >> 13) & 0x3F));  /* Speicher aus */
    mem16_off();
#endif
}

/* ---- Suche (nur beim INIT) ------------------------------------------- */
#pragma code_seg("ITEXT", "ICODE")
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

/* Karte einen Interrupt ausloesen lassen (Remote-DMA mit 0 Bytes, wie
   NE2000.SYS) -> IRQ, 0 = keiner oder mehrdeutig */
static unsigned find_irq(void)
{
    static const unsigned char cand[] = { 3, 5, 9, 10, 11, 12, 15, 7, 4 };
    unsigned off, on = 0, i, k, n = 0, found = 0;
    cli();
#ifdef EL2
    outp(base + GA_GACFR, GAC_RAM | GAC_NIM);   /* gesperrt (86Box: Leitung aus) */
#endif
    off = irr_now();
    for (i = 0; i < 200; i++)
        off |= irr_now();
    wr(ISR, 0xFF);
    wr(IMR, 0);
    wr(RBCR0, 0);
    wr(RBCR1, 0);
    wr(CR, C_RREAD | C_START);
    for (i = 0; i < 1000 && !(rd(ISR) & I_RDC); i++)
        ;
    wr(IMR, I_RDC);
#ifdef EL2
    outp(base + GA_GACFR, GAC_RAM);             /* jetzt freigeben         */
#endif
    for (i = 0; i < 20000; i++) {
        on = irr_now() & ~off & ~0x0107u;       /* Takt, Tastatur, Kaskade */
        if (on)
            break;
    }
    wr(IMR, 0);
    wr(ISR, 0xFF);
#ifdef EL2
    outp(base + GA_GACFR, GAC_RAM | GAC_NIM);
#endif
    wr(CR, C_NODMA | C_STOP);
    sti();
    for (k = 0; k < sizeof(cand); k++)
        if (on & (1u << cand[k])) {
            found = cand[k];
            n++;
        }
    return n == 1 ? found : 0;
}

/* Speicherfenster einblenden; leer = vor dem Einschalten nur FFh */
static int map_mem(void)
{
    msel = devhlp(DH_PHYSMAP, (unsigned)(mphys >> 16), msize, (unsigned)mphys);
    return msel != 0;
}

#ifndef EL2
static int mem_empty(void)
{
    unsigned char __far *m = MK_FP(msel, 0);
    unsigned i;
    for (i = 0; i < 256; i++)
        if (m[i] != 0xFF)
            return 0;
    return 1;
}
#endif

/* Muster in den Sendepuffer schreiben und zuruecklesen */
static int mem_test(void)
{
    unsigned char __far *m = MK_FP(msel, 0);
    unsigned i, ok = 1;
    mem16_on();
    for (i = 0; i < 64; i++)
        m[i] = (unsigned char)(i * 37 + 0x5A);
    for (i = 0; i < 64; i++)
        if (m[i] != (unsigned char)(i * 37 + 0x5A))
            ok = 0;
    mem16_off();
    return ok;
}

#ifdef EL2
static const unsigned ports[] = { 0x300, 0x310, 0x330, 0x350, 0x250, 0x280, 0x2A0, 0x2E0 };

static unsigned bcfr_bit(unsigned b)
{
    unsigned i;
    for (i = 0; i < 8; i++)
        if (ports[i] == b)
            return 0x80 >> i;
    return 0;
}

/* Gate-Array lesen: passt es zum Port und zu einem Speicherfenster? */
static int probe(unsigned b)
{
    unsigned c, m, i;
    unsigned char mac[6];
    if (!bcfr_bit(b) || inp(b + GA_BCFR) != bcfr_bit(b))
        return 0;
    c = inp(b + GA_PCFR);
    if (c != 0 && c != 0x80 && c != 0x40 && c != 0x20 && c != 0x10)
        return 0;
    if (claim(RES_IO, b, 0x10) || claim(RES_IO, b + 0x400, 0x10))
        return 0;
    base = io = b;
    outp(b + GA_CTRL, CT_RST | ctrl);   /* Karte zuruecksetzen             */
    delay(1);
    outp(b + GA_CTRL, ctrl);
    outp(b + GA_CTRL, CT_EALO | ctrl);  /* Adress-PROM einblenden          */
    for (i = 0; i < 6; i++)
        mac[i] = inp(b + i);
    outp(b + GA_CTRL, ctrl);
    m = (mac[0] == 0x02 && mac[1] == 0x60 && mac[2] == 0x8C) ||
        (mac[0] == 0x00 && mac[1] == 0x20 && mac[2] == 0xAF) ||
        (mac[0] == 0x00 && mac[1] == 0x00 && mac[2] == 0x62);
    if (!m)
        return 0;
    for (i = 0; i < 6; i++)
        reg.mac[i] = mac[i];
    mphys = c == 0x80 ? 0xDC000UL : c == 0x40 ? 0xD8000UL : c == 0x20 ? 0xCC000UL :
            c == 0x10 ? 0xC8000UL : 0;
    return 1;
}
#else
static const unsigned ports[] = { 0x280, 0x300, 0x240, 0x260, 0x2A0, 0x2C0, 0x340, 0x380,
                                  0x200, 0x220 };
static unsigned type;

/* Adress-PROM lesen: Summe der Bytes 8-Fh = FFh, Typ und Adresse plausibel */
static int probe(unsigned b)
{
    unsigned i, sum = 0, c;
    unsigned char p[8];
    for (i = 0; i < 8; i++) {
        p[i] = inp(b + 8 + i);
        sum += p[i];
    }
    if ((sum & 0xFF) != 0xFF || p[6] == 0 || p[6] == 0xFF || (p[0] & 1) ||
        (p[0] == 0 && p[1] == 0 && p[2] == 0))
        return 0;
    c = inp(b + NIC + CR);              /* dahinter ein DP8390?            */
    if (c == 0xFF || (c & 3) == 3)
        return 0;
    if (claim(RES_IO, b, 0x20))
        return 0;
    base = b;
    io = b + NIC;
    type = p[6];
    for (i = 0; i < 6; i++)
        reg.mac[i] = p[i];
    return 1;
}

static const char *wd_name(unsigned t)
{
    switch (t & 0x3F) {
    case 0x01: return "WD8003";
    case 0x02: return "WD8003S";
    case 0x03: return "WD8003E";
    case 0x05: return "WD8013EBT";
    case 0x24: return "WD8003W";
    case 0x25: return "WD8003EB";
    case 0x26: return "WD8013W";
    case 0x27: return "WD8013EP";
    case 0x28: return "WD8013WC";
    case 0x29: return "WD8013EPC";
    case 0x2A: return "SMC8216T";
    case 0x2B: return "SMC8216C";
    case 0x2C: return "WD8013EBP";
    }
    return "WD80x3";
}
#endif

static void init(void)
{
    struct drv_req __far *r = REQ;
    const char __far *a;
    unsigned i, k, want_irq = 0, found = 0;
    char *p;
#ifdef EL2
    unsigned idc = 0;
#else
    unsigned mforce = 0;
#endif

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if ((a = opt(r->args, "/I:")) != 0)
        for (; *a >= '0' && *a <= '9'; a++)
            want_irq = want_irq * 10 + (*a - '0');
    if (want_irq == 2)
        want_irq = 9;
#ifdef EL2
    if (has_opt(r->args, "/AUI"))
        ctrl = 0;
#endif
    if ((a = opt(r->args, "/P:")) != 0)
        found = probe(hexval(a));
    else
        for (i = 0; i < sizeof(ports) / sizeof(ports[0]) && !found; i++)
            found = probe(ports[i]);
    if (!found) {
#ifdef EL2
        dputs("  3C503.SYS: keine 3Com EtherLink II (3C503) gefunden\n");
#else
        dputs("  WD8003.SYS: keine WD8003/WD8013 (SMC) gefunden\n");
#endif
        return;
    }

#ifdef EL2
    kind = "3C503";
    w16 = 0;
    msize = 0x2000;
    if (!mphys) {
        dputs("  3C503.SYS: gemeinsamer Speicher der Karte ist ausgeschaltet (Steckbr\x81" "cke)\n");
        return;
    }
    if (!map_mem()) {
        dputs("  3C503.SYS: kein Platz f\x81r das Speicherfenster\n");
        return;
    }
    outp(base + GA_PSTR, 0x20);         /* Seiten der Karte (nur fuer DMA)  */
    outp(base + GA_PSPR, 0x40);
    outp(base + GA_IDCFR, 0);
    outp(base + GA_GACFR, GAC_RAM | GAC_NIM);
#else
    kind = wd_name(type);
    k = type & 0x3F;
    w16 = (k == 0x05 || (k >= 0x26 && k <= 0x2C)) && (inp(base + W_ICR) & 1) &&
          !has_opt(r->args, "/8");
    msize = w16 ? 0x4000 : 0x2000;
    if ((a = opt(r->args, "/M:")) != 0) {
        mphys = (unsigned long)hexval(a) << 4;
        mforce = 1;
    } else if (type & 0x20)             /* Schnittstellenchip: MSR meldet  */
        mphys = 0x80000UL | ((unsigned long)(inp(base + W_MSR) & 0x3F) << 13);
    else
        mphys = 0xD0000UL;
    if (mphys < 0xA0000UL || mphys + msize > 0x100000UL || (mphys & 0x1FFF)) {
        dputs("  WD8003.SYS: Speicheradresse ung\x81ltig (/M:C800 bis /M:DC00)\n");
        return;
    }
    outp(base + W_MSR, MSR_RST);        /* Karte zuruecksetzen              */
    delay(1);
    outp(base + W_MSR, (unsigned char)((mphys >> 13) & 0x3F));  /* Speicher noch aus */
    laar = w16 ? (unsigned)(LA_LAN16 | ((mphys >> 19) & 0x1F)) : 0;
    mem16_off();
    if (!map_mem()) {
        dputs("  WD8003.SYS: kein Platz f\x81r das Speicherfenster\n");
        return;
    }
    if (!mforce && !mem_empty()) {
        dputs("  WD8003.SYS: Speicherbereich der Karte ist belegt (/M:xxxx angeben)\n");
        return;
    }
    outp(base + W_MSR, (unsigned char)(MSR_MENB | ((mphys >> 13) & 0x3F)));
    if (k >= 0x20 || k == 0x05)         /* nicht beim alten WD8003E: IEN    */
        outp(base + W_IRR, (unsigned char)(inp(base + W_IRR) | 0x80));
#endif

    txpage = MPAGE0;
    rxs = MPAGE0 + 6;
    pstop = MPAGE0 + (msize >> 8);

    wr(CR, C_NODMA | C_STOP);
    for (k = 0; k < 2000 && !(rd(ISR) & I_RST); k++)
        ;
    wr(DCR, w16 ? 0x49 : 0x48);
    wr(RBCR0, 0);
    wr(RBCR1, 0);
    wr(RCR, 0x20);
    wr(TCR, 0x02);
    wr(PSTART, rxs);
    wr(PSTOP, pstop);
    wr(BNRY, rxs);
    wr(TPSR, txpage);
    wr(ISR, 0xFF);
    wr(IMR, 0);
#ifdef EL2
    outp(base + GA_GACFR, GAC_RAM | GAC_NIM);
#endif

    if (!mem_test()) {
        card_stop();
#ifdef EL2
        dputs("  3C503.SYS: Speicher der Karte antwortet nicht\n");
#else
        dputs("  WD8003.SYS: Speicher der Karte antwortet nicht (/M:xxxx?)\n");
#endif
        return;
    }

    k = 0;                              /* IRQ: 0 ok, 1 belegt, 2 /NOIRQ, 3 keiner */
    if (has_opt(r->args, "/NOIRQ"))
        k = 2;
    else {
#ifdef EL2
        /* IRQ in Software: 3, 4, 5, 2/9 der Reihe nach probieren */
        static const unsigned char el2irq[4] = { 3, 4, 5, 9 };
        static const unsigned char el2bit[4] = { 0x20, 0x40, 0x80, 0x10 };
        k = 3;
        for (i = 0; i < 4 && k; i++) {
            if (want_irq && el2irq[i] != want_irq)
                continue;
            outp(base + GA_IDCFR, el2bit[i]);
            irq = find_irq();
            if (want_irq && !irq)
                irq = want_irq;
            if (!irq)
                continue;
            for (idc = 0; idc < 4 && el2irq[idc] != irq; idc++)
                ;
            if (idc == 4)
                continue;
            outp(base + GA_IDCFR, el2bit[idc]);
            k = set_irq(irq, card_irq) ? 1 : 0;
        }
        if (want_irq && k == 3)
            dputs("  3C503.SYS: /I: nur 2, 3, 4 oder 5\n");
#else
        irq = want_irq ? want_irq : find_irq();
        if (!irq || irq > 15)
            k = 3;
        else if (set_irq(irq, card_irq))
            k = 1;
#endif
    }
    irq_on = k == 0;

    wr(CR, C_NODMA | C_PAGE1 | C_STOP);
    for (i = 0; i < 6; i++)
        wr(1 + i, reg.mac[i]);
    for (i = 0; i < 8; i++)
        wr(8 + i, 0xFF);
    wr(CURR, rxs + 1);
    wr(CR, C_NODMA | C_START);
    wr(ISR, 0xFF);
    wr(IMR, irq_on ? (I_PRX | I_PTX | I_RXE | I_TXE | I_OVW | I_CNT) : 0);
    wr(TCR, 0x00);
    if (has_opt(r->args, "/PROMISC"))
        rcr = 0x1C;
    wr(RCR, rcr);
#ifdef EL2
    outp(base + GA_GACFR, irq_on ? GAC_RAM : GAC_RAM | GAC_NIM);
#endif

    reg.version = 1;
    reg.size = sizeof(reg);
    reg.mtu = 1500;
    reg.features = NF_MCAST;
    reg.send_off = fent(0, card_send);
    reg.ctl_off = fent(1, card_ctl);
    scat(reg.name, kind);
    reg.irq = irq_on ? irq : 0;
    reg.io = base;
    ifc = (int)devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc < 0 || ifc >= NNETIF) {
        card_stop();
        if (irq_on)
            unset_irq(irq);
        dputs("  " DRVNAME ": kein Platz f\x81r eine weitere Netzwerkkarte (oder Kernel ohne Netz)\n");
        return;
    }

    p = scat(line, "  ");
    p = scat(p, kind);
    p = scat(p, " an ");
    p = hex(p, base, 3);
    p = scat(p, "h, IRQ ");
    if (k == 0)
        p = udec(p, irq);
    else
        p = scat(p, k == 1 ? "belegt" : k == 2 ? "nicht benutzt" : "nicht gefunden (/I:n)");
    p = scat(p, ", Speicher ");
    p = hex(p, mphys >> 4, 4);
    p = scat(p, "h ");
    p = udec(p, msize >> 10);
    p = scat(p, w16 ? " KB 16 Bit, MAC " : " KB, MAC ");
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
        NET_INFO(r, DRVB_ISA, 0, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Karte anhalten      */
        card_stop();
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
