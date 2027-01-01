/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - 3C509.SYS: 3Com EtherLink III ISA (3C509, 3C509B)
 *
 * Nur 286-Befehle: der Treiber soll auch unter 5.x laufen.
 *
 * Die Karte hat keinen Speicher im Adressraum: Senden und Empfangen laufen
 * ueber zwei FIFOs am Datenport (Fenster 1, Basis + 0), Rahmen fuer Rahmen
 * (Empfangsstatus Basis + 8, freier Sendeplatz Basis + 0Ch, Befehle und
 * Status Basis + 0Eh, Befehl = Nummer << 11 | Argument). Im IRQ liest der
 * Treiber den Rahmen direkt in den Platz, den der Stapel ueber DH_NETRX
 * vergibt. Mehrfachempfang kennt die Karte nur ganz oder gar nicht
 * (NF_ALLMULTI).
 *
 * Suche: Die 3C509 meldet sich erst, wenn man sie ueber ihren ID-Port
 * (110h, 120h ... 1F0h - einer, an dem nichts antwortet) mit der Folge
 * aus 255 Bytes weckt (Isolation wie spaeter ISA-PnP, nur ein Port). Der
 * Treiber liest dann das EEPROM (Wort 7 = 6D50h, Kennung von 3Com),
 * Adresse, I/O-Basis und Transceiver, markiert die Karte (Tag 1) und
 * schaltet sie an der Basis aus dem EEPROM ein (/P:300 legt eine andere
 * fest). Vorher muss die Basis frei sein (alles FFh) oder schon die Karte
 * zeigen (eine 3C509B im PnP-Betrieb hat pnp.c evtl. schon eingeschaltet).
 * Den IRQ nennt das Ressourcenregister (auch nach PnP); der Treiber prueft
 * ihn mit einem angeforderten Interrupt (IRR der PICs), /I:n stellt ihn um.
 * Schalter: /P:300 /I:10 /NOIRQ /PROMISC.
 * Nachschlagewerke: 3Com EtherLink III Technical Reference, Linux
 * 3c509.c und 86Box net_3c509b.c nur gelesen.
 */
#include "drvlib.h"
#define NET_WATCH "3C509"
#include "netlib.h"
#include "drvinfo.h"

#define R_DATA      0x00                /* Fenster 1: FIFO                 */
#define R_RXSTAT    0x08
#define R_TXSTAT    0x0B
#define R_TXFREE    0x0C
#define R_CMD       0x0E                /* schreiben: Befehl, lesen: Status */
#define W0_MFG      0x00
#define W0_CC       0x04                /* Konfigurationssteuerung         */
#define W0_ADDR     0x06
#define W0_RES      0x08                /* Bits 15-12: IRQ                 */
#define W4_MEDIA    0x0A

#define C_RESET     (0u << 11)
#define C_WINDOW    (1u << 11)
#define C_COAX      (2u << 11)
#define C_RXDIS     (3u << 11)
#define C_RXEN      (4u << 11)
#define C_RXRESET   (5u << 11)
#define C_RXDISCARD (8u << 11)
#define C_TXEN      (9u << 11)
#define C_TXDIS     (10u << 11)
#define C_TXRESET   (11u << 11)
#define C_REQINT    (12u << 11)
#define C_ACK       (13u << 11)
#define C_INTMASK   (14u << 11)
#define C_STATMASK  (15u << 11)
#define C_FILTER    (16u << 11)
#define C_STATSOFF  (22u << 11)
#define C_COAXSTOP  (23u << 11)

#define S_LATCH     0x0001
#define S_FAIL      0x0002
#define S_TXDONE    0x0004
#define S_TXAVAIL   0x0008
#define S_RXDONE    0x0010
#define S_RXEARLY   0x0020
#define S_REQ       0x0040
#define S_STATS     0x0080
#define S_BUSY      0x1000              /* Befehl laeuft                   */

#define F_STATION   0x01
#define F_MULTI     0x02
#define F_BCAST     0x04
#define F_ALL       0x08

#define INTS        (S_LATCH | S_FAIL | S_TXDONE | S_RXDONE)

static unsigned io, irq, idport, xcvr, filter = F_STATION | F_BCAST;
static unsigned irq_on;
static int ifc = -1;
static struct net_reg reg;
static struct net_pkt rp;
static struct net_stats st;
static unsigned char txb[1520];
static unsigned short tail;             /* letztes Wort eines ungeraden Rahmens */
static char line[160];

static void cmd(unsigned c)
{
    outw(io + R_CMD, c);
}

static void cmd_wait(unsigned c)
{
    unsigned k;
    outw(io + R_CMD, c);
    for (k = 0; k < 20000 && (inw(io + R_CMD) & S_BUSY); k++)
        ;
}

/* ---- Empfang --------------------------------------------------------- */
static void rx(void)
{
    unsigned s, len, k;
    unsigned char __far *d;

    for (k = 0; k < 16; k++) {
        s = inw(io + R_RXSTAT);
        if (s & 0x8000)                 /* kein vollstaendiger Rahmen      */
            break;
        len = s & 0x07FF;
        if ((s & 0x4000) || len < 14 || len > 1518) {
            st.rx_err++;
        } else {
            rp.ifc = ifc;
            rp.len = len;
            if (devhlp(DH_NETRX, 0, (unsigned)&rp, 0) == 0) {
                d = MK_FP(rp.sel, rp.off);
                insw_far(io + R_DATA, d, len >> 1);
                if (len & 1) {          /* letztes Byte ueber ein Wort      */
                    insw_far(io + R_DATA, (void __far *)&tail, 1);
                    d[len - 1] = (unsigned char)tail;
                }
                devhlp(DH_NETRXDONE, 0, (unsigned)&rp, 0);
                st.rx_ok++;
            } else
                st.rx_drop++;
        }
        cmd_wait(C_RXDISCARD);          /* Rest des Rahmens verwerfen      */
    }
}

/* Sendestatus abholen (Stapel von bis zu 31 Eintraegen) */
static void tx_status(void)
{
    unsigned s, k;
    for (k = 0; k < 32 && ((s = inp(io + R_TXSTAT)) & 0x80); k++) {
        if (s & 0x38) {                 /* Jabber, Unterlauf, Kollisionen  */
            st.tx_err++;
            if (s & 0x08)
                st.tx_coll++;
            if (s & 0x30)
                cmd_wait(C_TXRESET);
            cmd(C_TXEN);
        } else
            st.tx_ok++;
        outp(io + R_TXSTAT, 0);         /* naechsten Status nach vorn      */
    }
}

static void service(void)
{
    unsigned s, k;
    for (k = 0; k < 8 && ((s = inw(io + R_CMD)) & (S_LATCH | S_FAIL | S_TXDONE | S_RXDONE)); k++) {
        if (s & S_RXDONE)
            rx();
        if (s & S_TXDONE)
            tx_status();
        if (s & S_FAIL) {               /* Adapterfehler: Empfang neu      */
            cmd_wait(C_RXRESET);
            cmd(C_FILTER | filter);
            cmd(C_RXEN);
            st.rx_err++;
        }
        cmd(C_ACK | S_LATCH | S_FAIL | S_TXAVAIL | S_RXEARLY | S_REQ);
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
    unsigned len = p->len, n, k;

    if (len > 1514)
        return NS_ERR;
    if (!irq_on)
        service();
    else
        tx_status();
    n = len < 60 ? 60 : len;
    k = inw(io + R_TXFREE) < ((n + 3) & ~3u) + 4;
    if (tx_stuck(k)) {                  /* Sender steht: FIFO leeren      */
        cmd_wait(C_TXRESET);
        cmd(C_TXEN);
    }
    if (k)
        return NS_FULL;                 /* FIFO voll, spaeter nochmal      */
    fmove(txb, MK_FP(p->sel, p->off), len);
    while (len < n)
        txb[len++] = 0;
    while (len & 3)                     /* FIFO nimmt Doppelworte          */
        txb[len++] = 0;
    outw(io + R_DATA, n);               /* Vorspann: Laenge, reserviert    */
    outw(io + R_DATA, 0);
    outsw_far(io + R_DATA, getds(), (unsigned)txb, len >> 1);
    return NS_OK;
}

static unsigned card_ctl(void __far *v)
{
    struct net_ctl __far *c = v;
    unsigned m;
    switch (c->cmd) {
    case NC_LINK:
        m = 1;                          /* BNC/AUI: kein Status, "da"      */
        if (xcvr == 0) {                /* 10BASE-T: Verbindungsimpuls     */
            cli();
            cmd(C_WINDOW | 4);
            m = (inw(io + W4_MEDIA) & 0x0800) ? 1 : 0;
            cmd(C_WINDOW | 1);
            sti();
        }
        c->result = m | (1 << 8);       /* 10 Mbit                         */
        return 0;
    case NC_MCAST:
        filter = (filter & ~F_MULTI) | (c->len >= 6 ? F_MULTI : 0);
        cmd(C_FILTER | filter);
        return 0;
    case NC_PROMISC:
        filter = (filter & ~F_ALL) | (c->arg ? F_ALL : 0);
        cmd(C_FILTER | filter);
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
    cmd(C_INTMASK | 0);
    cmd(C_RXDIS);
    cmd(C_TXDIS);
    if (xcvr == 3)
        cmd(C_COAXSTOP);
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

static void pause_us(unsigned n)        /* ISA-Lesezugriff ~1 us           */
{
    while (n--)
        (void)inp(0x80);
}

/* Weckfolge an den ID-Port: zwei Nullen, dann 255 Bytes (LFSR ab FFh) */
static void id_sequence(void)
{
    unsigned i, v = 0xFF;
    outp(idport, 0);
    outp(idport, 0);
    for (i = 0; i < 255; i++) {
        outp(idport, (unsigned char)v);
        v <<= 1;
        if (v & 0x100)
            v ^= 0xCF;
    }
}

static unsigned id_eeprom(unsigned i)   /* Wort i ueber den ID-Port         */
{
    unsigned k, w = 0;
    outp(idport, (unsigned char)(0x80 + i));
    pause_us(400);                      /* mindestens 162 us               */
    for (k = 0; k < 16; k++)
        w = (w << 1) | (inp(idport) & 1);
    return w;
}

static int ports_free(unsigned b)       /* 16 Ports, alle FFh?             */
{
    unsigned i;
    for (i = 0; i < 16; i++)
        if (inp(b + i) != 0xFF)
            return 0;
    return 1;
}

static unsigned irr_now(void)
{
    outp(0x20, 0x0A);
    outp(0xA0, 0x0A);
    return inp(0x20) | ((unsigned)inp(0xA0) << 8);
}

/* angeforderten Interrupt der Karte suchen -> IRQ, 0 = keiner/mehrdeutig */
static unsigned find_irq(void)
{
    unsigned off, on = 0, i, n = 0, found = 0;
    cli();
    off = irr_now();
    for (i = 0; i < 200; i++)
        off |= irr_now();
    cmd(C_ACK | 0xFF);
    cmd(C_STATMASK | 0xFF);
    cmd(C_INTMASK | S_REQ);
    cmd(C_REQINT);
    for (i = 0; i < 20000; i++) {
        on = irr_now() & ~off & ~0x0107u;       /* Takt, Tastatur, Kaskade */
        if (on)
            break;
    }
    cmd(C_INTMASK | 0);
    cmd(C_ACK | 0xFF);
    sti();
    for (i = 3; i < 16; i++)
        if (on & (1u << i)) {
            found = i;
            n++;
        }
    return n == 1 ? found : 0;
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    const char __far *a;
    unsigned i, k, w, want_irq = 0, want_io = 0, found = 0, eirq;
    static const char *const xn[4] = { "10BASE-T", "AUI", "?", "BNC" };
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if ((a = opt(r->args, "/I:")) != 0)
        for (; *a >= '0' && *a <= '9'; a++)
            want_irq = want_irq * 10 + (*a - '0');
    if (want_irq == 2)
        want_irq = 9;
    if ((a = opt(r->args, "/P:")) != 0)
        want_io = hexval(a) & 0x3F0;

    /* ID-Port: ein freier 1x0h-Port, an dem niemand antwortet */
    for (idport = 0x110; idport < 0x200 && !found; idport += 0x10) {
        if (inp(idport) != 0xFF || claim(RES_IO, idport, 1))
            continue;
        id_sequence();
        outp(idport, 0xD8);             /* nur Karten ohne Tag (Tag 0)      */
        if (id_eeprom(7) == 0x6D50) {
            found = 1;
            break;
        }
    }
    if (!found) {
        dputs("  3C509.SYS: keine 3Com EtherLink III (3C509) gefunden\n");
        return;
    }
    for (i = 0; i < 3; i++) {           /* Adresse: Worte 0-2, hohes Byte vorn */
        w = id_eeprom(i);
        reg.mac[2 * i] = (unsigned char)(w >> 8);
        reg.mac[2 * i + 1] = (unsigned char)w;
    }
    w = id_eeprom(8);                   /* Adresskonfiguration             */
    xcvr = w >> 14;
    eirq = id_eeprom(9) >> 12;
    io = want_io ? want_io : 0x200 + ((w & 0x1F) << 4);
    if (io < 0x200 || io > 0x3E0) {
        dputs("  3C509.SYS: Karte im EISA-Betrieb (3C5X9CFG) - nicht unterst\x81tzt\n");
        return;
    }
    if (!ports_free(io) && inw(io + W0_MFG) != 0x6D50) {
        dputs("  3C509.SYS: Ports der Karte sind belegt (/P:xxx angeben)\n");
        return;
    }
    if (claim(RES_IO, io, 0x10)) {
        dputs("  3C509.SYS: Ports geh\x94ren einem anderen Treiber\n");
        return;
    }
    outp(idport, 0xD1);                 /* Tag 1: meldet sich nicht mehr   */
    outp(idport, (unsigned char)(0xE0 | ((io - 0x200) >> 4)));  /* einschalten */
    pause_us(100);

    cmd(C_WINDOW | 0);
    if (inw(io + W0_MFG) != 0x6D50) {
        dputs("  3C509.SYS: Karte antwortet an der neuen Basis nicht\n");
        return;
    }
    outw(io + W0_CC, 0x0001);           /* Adapter ein                     */
    k = inw(io + W0_RES) >> 12;         /* IRQ wie eingestellt (auch PnP)  */
    if (!k)
        k = eirq;
    if (want_irq) {
        k = want_irq;
        outw(io + W0_RES, (inw(io + W0_RES) & 0x0FFF) | (k << 12));
    }
    cmd(C_WINDOW | 2);                  /* Stationsadresse                 */
    for (i = 0; i < 6; i++)
        outp(io + i, reg.mac[i]);
    if (xcvr == 3)
        cmd(C_COAX);
    else if (xcvr == 0) {               /* 10BASE-T: Jabber + Link-Impuls  */
        cmd(C_WINDOW | 4);
        outw(io + W4_MEDIA, inw(io + W4_MEDIA) | 0x00C0);
    }
    cmd(C_WINDOW | 1);
    cmd(C_STATSOFF);
    cmd_wait(C_RXRESET);
    cmd_wait(C_TXRESET);

    i = 0;                              /* IRQ: 0 ok, 1 belegt, 2 /NOIRQ, 3 keiner */
    if (has_opt(r->args, "/NOIRQ"))
        i = 2;
    else {
        irq = find_irq();
        if (!irq)
            irq = k;                    /* Karte meldet nichts: Register   */
        if (!irq || irq < 3 || irq > 15)
            i = 3;
        else if (set_irq(irq, card_irq))
            i = 1;
    }
    irq_on = i == 0;

    if (has_opt(r->args, "/PROMISC"))
        filter |= F_ALL;
    cmd(C_FILTER | filter);
    cmd(C_STATMASK | 0xFF);
    cmd(C_ACK | 0xFF);
    cmd(C_INTMASK | (irq_on ? INTS : 0));
    cmd(C_RXEN);
    cmd(C_TXEN);

    reg.version = 1;
    reg.size = sizeof(reg);
    reg.mtu = 1500;
    reg.features = NF_ALLMULTI;
    reg.send_off = fent(0, card_send);
    reg.ctl_off = fent(1, card_ctl);
    scat(reg.name, "3C509");
    reg.irq = irq_on ? irq : 0;
    reg.io = io;
    ifc = (int)devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc < 0 || ifc >= NNETIF) {
        card_stop();
        if (irq_on)
            unset_irq(irq);
        dputs("  3C509.SYS: kein Platz f\x81r eine weitere Netzwerkkarte (oder Kernel ohne Netz)\n");
        return;
    }

    p = scat(line, "  3C509 an ");
    p = hex(p, io, 3);
    p = scat(p, "h, IRQ ");
    if (i == 0)
        p = udec(p, irq);
    else
        p = scat(p, i == 1 ? "belegt" : i == 2 ? "nicht benutzt" : "nicht gefunden (/I:n)");
    p = scat(p, ", ");
    p = scat(p, xn[xcvr & 3]);
    p = scat(p, ", MAC ");
    for (k = 0; k < 6; k++) {
        p = hex(p, reg.mac[k], 2);
        if (k < 5)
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
        cmd(C_RESET);                   /* Tag 0, aus: wieder auffindbar   */
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
