/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.7 - PCMCIA.SYS: PC-Card-Sockel an Intel-82365SL-kompatiblen
 * Controllern (ExCA), Karten mit 16 Bit
 *
 * Nach Datenblatt geschrieben (Intel 82365SL/82365SL DF, PC Card Standard:
 * CIS-Tupel, Konfigurationsregister, PC Card ATA), Linux i82365.c/cistpl.c
 * nur gelesen, um die Registerbelegung zu bestaetigen. Seit 29.12.2026 in
 * 86Box geprueft (docs/TREIBER.md "PCMCIA"). Geladen wird er nur
 * mit einer Zeile in CONFIG.SYS, VOR IDE.SYS und NE2000.SYS:
 *
 *     BASEDEV=PCMCIA.SYS
 *
 * Arbeitsweise wie die "Point Enabler" der DOS-Zeit: kein Card-/Socket-
 * Services-Dienst fuer andere Treiber, sondern der Treiber richtet beim
 * Start jede gesteckte Karte so ein, dass sie wie eine gewoehnliche
 * ISA-Karte aussieht - danach findet sie der passende Treiber selbst:
 *
 *   ATA-Karten (CompactFlash im Adapter, PC-Card-Platten; Funktion 4):
 *     Konfiguration "sekundaerer IDE-Kanal" (170h-177h/376h, IRQ 15),
 *     ist der belegt, "primaerer" (1F0h/3F6h, IRQ 14). IDE.SYS findet
 *     die Platte dann an diesem Kanal.
 *   Netzkarten (Funktion 6, NE2000-kompatibel): 32 Ports an 300h (sonst
 *     320h, 340h, 360h), IRQ 10 (/I:n). NE2000.SYS findet sie dort; ohne
 *     Kennung "WW" im Adress-PROM nur mit NE2000.SYS /P:300.
 *     3Com 3C589 (EtherLink III): 16 Ports, Treiber 3C509.SYS.
 *   Adaptec APA-1450/1460 (SCSI): 340h oder 140h, Treiber AIC6360.SYS.
 *   Andere Karten (Modem, Speicherkarten): nur gemeldet.
 *
 * Erkennung liest zuerst: Indexport 3E0h (dann 3E2h) muss etwas anderes
 * als FFh liefern, erst dann wird Index 00h gewaehlt; das Kennungsbyte
 * muss 82h-84h oder 88h-8Ah sein (wie Linux). Der Vadem VG-469 schweigt
 * nach dem Reset, bis ein Index geschrieben ist: findet die Suche sonst
 * nichts, waehlt ein zweiter Durchgang Index 00h auch an stummen Ports.
 * Der Cirrus PD6729 (PCI) liegt an seiner BIOS-Adresse. Sockel B liegt bei
 * Index 40h. Ports und Speicher fuer eine Karte werden nur benutzt, wenn
 * sie vorher frei waren (FFh). CardBus-Bruecken (PCI, Klasse 0607h)
 * zeigen ihre ExCA-Register nur, wenn das BIOS den 16-Bit-Altbetrieb
 * eingeschaltet hat; /CB setzt ihn selbst (Register 44h = 3E0h).
 * SETUP laedt den Treiber probeweise und traegt ihn ein, wenn er bleibt.
 *
 * Karten nur bei ausgeschaltetem Rechner wechseln: der Treiber richtet
 * sie einmal beim Start ein (und nach dem APM-Schlaf, DRV_RESUME); IDE.SYS
 * und NE2000.SYS rechnen nicht damit, dass ihr Geraet verschwindet.
 *
 * Schalter: /I:n IRQ der Netzkarte, /M:D000 Segment des 4-KB-Fensters
 * fuer den Attributspeicher (Vorgabe D000h, nur waehrend des Einrichtens
 * eingeblendet), /S:n nur Sockel n, /CB CardBus-Altbetrieb einschalten,
 * /V CIS-Angaben ausfuehrlich ins Startprotokoll.
 *
 * Nur 286-Befehle: der Treiber soll auch unter 5.x laufen.
 */
#include "drvlib.h"
#include "drvinfo.h"

/* ---- ExCA-Register (je Sockel, Index + 00h/40h) ----------------------- */
#define X_IDENT     0x00
#define X_STATUS    0x01                /* Schnittstellenstatus            */
#define X_POWER     0x02
#define X_INTCTL    0x03                /* Interrupt und allg. Steuerung   */
#define X_CSC       0x04                /* Kartenstatus-Aenderung          */
#define X_CSCINT    0x05
#define X_WINENA    0x06                /* Fenster ein                     */
#define X_IOCTL     0x07
#define X_IO(n)     (0x08 + ((n) << 2)) /* Start lo/hi, Ende lo/hi         */
#define X_MEM(n)    (0x10 + ((n) << 3)) /* Start, Ende, Kartenversatz      */

#define ST_DETECT   0x0C                /* CD1 und CD2: Karte steckt       */
#define ST_WP       0x10
#define ST_READY    0x20
#define ST_POWERON  0x40

#define PW_OUT      0x80                /* Ausgaenge zur Karte an          */
#define PW_VCC5     0x10                /* Vcc 5 V                         */

#define IC_RESET    0x40                /* 1 = Karte NICHT im Reset        */
#define IC_IOCARD   0x20                /* Ein-/Ausgabekarte (IREQ)        */

#define WE_MEM0     0x01
#define WE_IO0      0x40
#define WE_IO1      0x80

#define IOC_16      0x01                /* Fenster 0: 16 Bit               */
#define IOC_IOCS16  0x02                /* Breite meldet die Karte         */

#define MO_REG      0x40                /* Kartenversatz hi: Attribut      */
#define ME_WS       0xC0                /* Ende hi: Wartezustaende         */

/* ---- CIS-Tupel -------------------------------------------------------- */
#define T_NULL      0x00
#define T_VERS1     0x15
#define T_CONFIG    0x1A
#define T_CFTABLE   0x1B
#define T_MANFID    0x20
#define T_FUNCID    0x21
#define T_END       0xFF

#define F_SERIAL    2
#define F_FIXED     4                   /* ATA                             */
#define F_NETWORK   6
#define F_NONE      0xFF
#define F_SCSI      0x80                /* eigene Kennung: APA-1450/1460  */

#define NSOCK       4
#define WINSZ       0x1000              /* Attributfenster: 4 KB           */

struct sock {
    unsigned       port;                /* Indexport 3E0h/3E2h             */
    unsigned char  base;                /* Registerindex 00h/40h           */
    unsigned char  ident;
    unsigned char  used;                /* 1 = eingerichtet                */
    unsigned char  func;                /* F_*                             */
    unsigned char  index;               /* Konfigurationsindex (COR)       */
    unsigned char  irq;
    unsigned       cor;                 /* Adresse der Konfigurationsreg.  */
    unsigned       io0, len0, io1, len1;/* Portfenster (len 0 = keins)     */
};

static struct sock sk[NSOCK];
static unsigned nsock;
static unsigned msel;                   /* Selektor des Attributfensters   */
static unsigned mpage = 0xD0;           /* Fenster in 4-KB-Seiten (D0000h) */
static unsigned cur_card;               /* eingeblendete Kartenseite       */
static unsigned nconf;
static char line[160];                  /* Meldung (61) + Name (47)       */

/* ---- Registerzugriff --------------------------------------------------- */
static unsigned char xr(struct sock *s, unsigned char r)
{
    outp(s->port, (unsigned char)(s->base + r));
    return inp(s->port + 1);
}

static void xw(struct sock *s, unsigned char r, unsigned char v)
{
    outp(s->port, (unsigned char)(s->base + r));
    outp(s->port + 1, v);
}

/* Speicherfenster 0: Systemseite mpage zeigt auf Attributseite card */
static void attr_map(struct sock *s, unsigned card)
{
    unsigned off = (card - mpage) & 0x3FFF;
    xw(s, X_WINENA, (unsigned char)(xr(s, X_WINENA) & ~WE_MEM0));
    xw(s, X_MEM(0) + 0, (unsigned char)mpage);
    xw(s, X_MEM(0) + 1, (unsigned char)((mpage >> 8) & 0x0F));  /* 8 Bit */
    xw(s, X_MEM(0) + 2, (unsigned char)mpage);
    xw(s, X_MEM(0) + 3, (unsigned char)(((mpage >> 8) & 0x0F) | ME_WS));
    xw(s, X_MEM(0) + 4, (unsigned char)off);
    xw(s, X_MEM(0) + 5, (unsigned char)(((off >> 8) & 0x3F) | MO_REG));
    xw(s, X_WINENA, (unsigned char)(xr(s, X_WINENA) | WE_MEM0));
    cur_card = card;
    delay(1);
}

static void attr_off(struct sock *s)
{
    xw(s, X_WINENA, (unsigned char)(xr(s, X_WINENA) & ~WE_MEM0));
}

/* Byte a des Attributspeichers (Kartenadresse, gerade) */
static unsigned char attr_rd(struct sock *s, unsigned a)
{
    unsigned char __far *m;
    if ((a >> 12) != cur_card)
        attr_map(s, a >> 12);
    m = MK_FP(msel, a & (WINSZ - 1));
    return *m;
}

static void attr_wr(struct sock *s, unsigned a, unsigned char v)
{
    unsigned char __far *m;
    if ((a >> 12) != cur_card)
        attr_map(s, a >> 12);
    m = MK_FP(msel, a & (WINSZ - 1));
    *m = v;
}

/* Sockel stromlos, alle Fenster aus */
static void sock_off(struct sock *s)
{
    xw(s, X_WINENA, 0);
    xw(s, X_INTCTL, 0);
    xw(s, X_POWER, 0);
}

/* Strom an, Reset, warten bis bereit -> 1 = bereit */
static int sock_power(struct sock *s)
{
    unsigned t0;
    cur_card = 0xFFFF;                  /* Fenster gleich aus              */
    xw(s, X_CSCINT, 0);                 /* keine Statusinterrupts          */
    xw(s, X_WINENA, 0);
    xw(s, X_INTCTL, 0);                 /* Reset an, Speicherkarte         */
    xw(s, X_POWER, PW_VCC5);
    delay(30);                          /* Vcc stabil (PC Card: >= 300 ms) */
    xw(s, X_POWER, PW_OUT | PW_VCC5);
    delay(2);
    xw(s, X_INTCTL, IC_RESET);          /* Reset los                       */
    delay(2);
    t0 = ticks();
    while (!(xr(s, X_STATUS) & ST_READY))
        if ((unsigned)(ticks() - t0) > 500)
            return 0;
    return 1;
}

/* Portfenster n auf [b, b + len) */
static void io_win(struct sock *s, unsigned n, unsigned b, unsigned len)
{
    unsigned e = b + len - 1;
    xw(s, X_IO(n) + 0, (unsigned char)b);
    xw(s, X_IO(n) + 1, (unsigned char)(b >> 8));
    xw(s, X_IO(n) + 2, (unsigned char)e);
    xw(s, X_IO(n) + 3, (unsigned char)(e >> 8));
}

/* eingerichtete Karte (wieder) einschalten: Strom, COR, Fenster, IRQ */
static int sock_setup(struct sock *s)
{
    unsigned char we = 0;
    if (!sock_power(s))
        return 0;
    attr_wr(s, s->cor, (unsigned char)(s->index | 0x40));  /* LevlREQ    */
    delay(1);
    attr_off(s);
    if (s->len0) {
        io_win(s, 0, s->io0, s->len0);
        we |= WE_IO0;
    }
    if (s->len1) {
        io_win(s, 1, s->io1, s->len1);
        we |= WE_IO1;
    }
    xw(s, X_IOCTL, (IOC_16 | IOC_IOCS16) | ((IOC_16 | IOC_IOCS16) << 4));
    xw(s, X_INTCTL, (unsigned char)(IC_RESET | IC_IOCARD | (s->irq & 15)));
    xw(s, X_WINENA, we);
    delay(2);
    return 1;
}

/* ---- Start ------------------------------------------------------------- */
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

/* sind die Ports [b, b + n) frei (alle FFh)? */
static int ports_free(unsigned b, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++)
        if (inp(b + i) != 0xFF)
            return 0;
    return 1;
}

/* belegt schon ein eingerichteter Sockel den Port b? */
static int ports_taken(unsigned b)
{
    unsigned i;
    for (i = 0; i < nsock; i++)
        if (sk[i].used && (sk[i].io0 == b || sk[i].io1 == b))
            return 1;
    return 0;
}

/* Controller an Indexport p: Sockel A (00h) und B (40h). mute: auch, wenn
   der Port nur FFh liest (VG-469 vor dem ersten Index) */
static void find_chip(unsigned p, int mute)
{
    unsigned b;
    unsigned char id;
    if (!mute && inp(p) == 0xFF && inp(p + 1) == 0xFF)
        return;                         /* nichts am Port                  */
    for (b = 0; b < 0x80 && nsock < NSOCK; b += 0x40) {
        outp(p, (unsigned char)b);      /* erst jetzt: Index waehlen       */
        id = inp(p + 1);
        if (!((id >= 0x82 && id <= 0x84) || (id >= 0x88 && id <= 0x8A)))
            return;                     /* kein (weiterer) Sockel          */
        if (b == 0 && claim(RES_IO, p, 2))
            return;                     /* gehoert einem anderen Treiber   */
        sk[nsock].port = p;
        sk[nsock].base = (unsigned char)b;
        sk[nsock].ident = id;
        sk[nsock].func = F_NONE;
        nsock++;
    }
}

/* Cirrus PD6729 (PCI, 16-Bit-Karten): dieselben Register an der Adresse,
   die das BIOS vergeben hat; die Karten melden sich ueber ISA-IRQs wie in
   Notebooks (auf einer Steckkarte kommen sie nicht an) */
static void find_pd6729(void)
{
    unsigned loc = pci_find(0x1013, 0x1100, 0);
    unsigned long v;
    if (loc == 0xFFFF || !((v = pci_rd(loc, 0x10)) & 1) ||
        !((unsigned)v & 0xFFFC))
        return;
    pci_wr(loc, 0x04, (unsigned)pci_rd(loc, 0x04) | 3, 2);
    find_chip((unsigned)v & 0xFFFC, 0);
}

/* CardBus-Bruecken: 16-Bit-Altbetrieb (ExCA an 3E0h) und Interrupts der
   16-Bit-Karten ueber ISA (Bruecken-Steuerregister 3Eh Bit 7), nur mit
   /CB. Ob die IRQs wirklich am ISA-Bus ankommen, haengt vom Chip ab (TI:
   Geraetesteuerung 92h, serielle IRQs) - das stellt das BIOS ein. */
static void cardbus_legacy(void)
{
    static const unsigned long cls = 0x060700UL;
    unsigned loc;
    unsigned long v;
    /* DH_PCIFIND kennt nur Hersteller/Geraet: alle Geraete durchsehen */
    for (loc = 0; loc < 0x2000; loc++) {         /* Bus 0-31            */
        v = pci_rd(loc, 0x00);
        if ((unsigned)v == 0xFFFF || (unsigned)v == 0)
            continue;
        v = pci_rd(loc, 0x08);
        if ((v >> 8) != cls)
            continue;
        v = pci_rd(loc, 0x44);
        if (((unsigned)v & 0xFFFE) == 0) {
            pci_wr(loc, 0x44, 0x3E1UL, 4);       /* Basis 3E0h, E/A     */
            dputs("  PCMCIA.SYS: CardBus-Bruecke auf 16-Bit-Altbetrieb (3E0h) gestellt\n");
        }
        v = pci_rd(loc, 0x3C) >> 16;
        pci_wr(loc, 0x3E, v | 0x80, 2);
    }
}

/* ---- CIS lesen --------------------------------------------------------- */
struct cfe {                            /* Eintrag der Konfigurationstabelle */
    unsigned char  index;
    unsigned char  lines;               /* Adressleitungen der Ports       */
    unsigned char  nio;
    unsigned       iob[2], iol[2];
    unsigned       irqmask;
};

static struct sock *cs;                 /* Sockel beim Lesen               */
static unsigned cp;                     /* Leseposition (Tupelbyte)        */
static struct cfe dflt, ent;
static unsigned char cis_func;
static unsigned char cis_last;
static unsigned cis_cor;
static unsigned cis_man, cis_card;      /* MANFID                         */
static char vers[48];

#define CISMAX      0x800               /* Tupelbytes: erste 4 KB Attribut */

static unsigned char cb(unsigned i)     /* Tupelbyte i (gerade Adressen)  */
{
    if (i >= CISMAX)
        return 0xFF;
    return attr_rd(cs, i << 1);
}

/* n Byte (0-4) als Zahl ab cp */
static unsigned getn(unsigned n)
{
    unsigned v = 0, k;
    for (k = 0; k < n; k++)
        if (k < 2)
            v |= (unsigned)cb(cp + k) << (8 * k);
    cp += n;
    return v;
}

/* Erweiterungsbytes ueberspringen (Bit 7 = weiteres Byte folgt) */
static void skip_ext(void)
{
    while (cb(cp++) & 0x80)
        ;
}

/* CFTABLE_ENTRY ab cp -> ent; Vorgabewerte erben. Speicher- und
   Zusatzangaben (hinter dem IRQ) braucht der Treiber nicht */
static void parse_cfe(void)
{
    unsigned char b, fs, ps;
    unsigned k, i, n, asz, lsz;
    static const unsigned char sz[4] = { 0, 1, 2, 4 };
    b = cb(cp++);
    ent.index = (unsigned char)(b & 0x3F);
    ent.lines = dflt.lines;
    ent.nio = dflt.nio;
    ent.iob[0] = dflt.iob[0]; ent.iol[0] = dflt.iol[0];
    ent.iob[1] = dflt.iob[1]; ent.iol[1] = dflt.iol[1];
    ent.irqmask = dflt.irqmask;
    if (b & 0x80)
        cp++;                           /* Schnittstellenbyte              */
    fs = cb(cp++);
    for (k = 0; k < (unsigned)(fs & 3); k++) {      /* Stromangaben        */
        ps = cb(cp++);
        for (i = 0; i < 7; i++)
            if (ps & (1 << i))
                skip_ext();
    }
    if (fs & 0x04) {                    /* Zeiten                          */
        b = cb(cp++);
        if ((b & 3) != 3)
            skip_ext();
        if (((b >> 2) & 7) != 7)
            skip_ext();
        if (((b >> 5) & 7) != 7)
            skip_ext();
    }
    if (fs & 0x08) {                    /* Ports                           */
        b = cb(cp++);
        ent.lines = (unsigned char)(b & 0x1F);
        ent.nio = 0;
        if (b & 0x80) {
            b = cb(cp++);
            n = (b & 15) + 1;
            asz = sz[(b >> 4) & 3];
            lsz = sz[(b >> 6) & 3];
            for (k = 0; k < n; k++) {
                i = getn(asz);
                b = (unsigned char)getn(lsz);
                if (k < 2) {
                    ent.iob[k] = i;
                    ent.iol[k] = (lsz ? b : 0) + 1;
                    ent.nio = (unsigned char)(k + 1);
                }
            }
        }
    }
    if (fs & 0x10) {                    /* IRQ                             */
        b = cb(cp++);
        if (b & 0x10) {
            ent.irqmask = getn(2);
        } else
            ent.irqmask = 1u << (b & 15);
    }
}

/* Tupelkette lesen; pick waehlt einen Eintrag (ent) -> 1 = gefunden */
static int pick_ata(void);
static int pick_net(void);
static int pick_scsi(void);

#define PK_NONE     0
#define PK_ATA      1
#define PK_NET      2
#define PK_SCSI     3

static int cis_walk(int pick)
{
    unsigned p = 0, link, n = 0, body;
    unsigned char t, b0;
    cis_func = F_NONE;
    cis_last = 0;
    cis_cor = 0;
    cis_man = cis_card = 0;
    vers[0] = 0;
    dflt.lines = 0; dflt.nio = 0; dflt.irqmask = 0;
    dflt.iob[0] = dflt.iol[0] = dflt.iob[1] = dflt.iol[1] = 0;
    while (p < CISMAX && n++ < 64) {
        t = cb(p);
        if (t == T_END)
            break;
        if (t == T_NULL) {
            p++;
            continue;
        }
        link = cb(p + 1);
        if (link == 0xFF)
            break;
        body = p + 2;
        switch (t) {
        case T_FUNCID:
            cis_func = cb(body);
            break;
        case T_MANFID:
            cp = body;
            cis_man = getn(2);
            cis_card = getn(2);
            break;
        case T_CONFIG:
            b0 = cb(body);
            cis_last = (unsigned char)(cb(body + 1) & 0x3F);
            cp = body + 2;
            cis_cor = getn((b0 & 3) + 1);
            break;
        case T_VERS1: {                 /* Hersteller und Name             */
            unsigned i, k = 0, z = 0;
            for (i = 2; i < link && k < sizeof(vers) - 1; i++) {
                b0 = cb(body + i);
                if (b0 == 0xFF)
                    break;
                if (b0 == 0) {
                    if (++z == 2)
                        break;
                    b0 = ' ';
                }
                if (b0 < ' ' || b0 > '~')
                    b0 = '?';
                vers[k++] = b0;
            }
            vers[k] = 0;
            break;
        }
        case T_CFTABLE:
            if (pick) {
                b0 = cb(body);
                cp = body;
                parse_cfe();
                if (b0 & 0x40) {        /* Vorgabe fuer die naechsten      */
                    dflt.lines = ent.lines;
                    dflt.nio = ent.nio;
                    dflt.iob[0] = ent.iob[0]; dflt.iol[0] = ent.iol[0];
                    dflt.iob[1] = ent.iob[1]; dflt.iol[1] = ent.iol[1];
                    dflt.irqmask = ent.irqmask;
                }
                if (ent.index && (pick == PK_ATA ? pick_ata() :
                    pick == PK_NET ? pick_net() : pick_scsi()))
                    return 1;
            }
            break;
        }
        p = body + link;
    }
    return 0;
}

/* ---- Auswahl je Kartenart --------------------------------------------- */
static unsigned want_io, want_ctl;      /* ATA: gesuchter Kanal            */
static unsigned net_base;               /* Netz: gewaehlter Port           */
static unsigned net_len;                /* 20h, EtherLink III 10h          */

static int pick_ata(void)
{
    unsigned k, hit = 0;
    for (k = 0; k < ent.nio; k++)
        if (ent.iob[k] == want_io || ent.iob[k] == want_ctl)
            hit++;
    return hit == 2;
}

static int pick_net(void)
{
    static const unsigned cand[] = { 0x300, 0x320, 0x340, 0x360 };
    unsigned k, m;
    if (ent.nio == 0 && ent.lines < 5)
        return 0;
    if (ent.nio && ent.iol[0] < net_len && ent.lines < 5)
        return 0;
    if (ent.lines >= 10 && ent.nio && net_len == 0x20) {   /* fester Port;
                              die 3C589 nimmt trotz der Angabe jeden */
        if (ent.iol[0] < 0x20 || ent.iob[0] < 0x100 || ports_taken(ent.iob[0]) ||
            !ports_free(ent.iob[0], 0x20))
            return 0;
        net_base = ent.iob[0];
        return 1;
    }
    m = ent.lines >= 5 && ent.lines < 10 ? (1u << ent.lines) - 1 : 0x1F;
    for (k = 0; k < sizeof(cand) / sizeof(cand[0]); k++)
        if (!(cand[k] & m) && !ports_taken(cand[k]) && ports_free(cand[k], 0x20)) {
            net_base = cand[k];
            return 1;
        }
    return 0;
}

static int pick_scsi(void)              /* 340h, sonst 140h: want_io       */
{
    return ent.nio && ent.iob[0] == want_io;
}

/* IRQs, die das BIOS PCI-Karten gegeben hat (Register 3Ch); die Leitung der
   PC Card ist flankengesteuert und laesst sich mit ihnen nicht teilen */
static unsigned pci_irqs(void)
{
    static unsigned irqs, done;
    unsigned loc, fn;
    unsigned long v;
    if (done || pci_rd(0, 0x00) == 0xFFFFFFFFUL)
        return irqs;
    done = 1;
    for (loc = 0; loc < 0x400; loc += 8)            /* Bus 0 bis 3        */
        for (fn = 0; fn < 8; fn++) {
            v = pci_rd(loc + fn, 0x00);
            if ((unsigned)v == 0xFFFF || (unsigned)v == 0) {
                if (!fn)
                    break;
                continue;
            }
            v = pci_rd(loc + fn, 0x3C);
            if ((v & 0xFF00) && (v & 0xFF) < 16)    /* Interrupt-Pin da   */
                irqs |= 1u << ((unsigned)v & 15);
            if (!fn && !(pci_rd(loc, 0x0C) & 0x00800000UL))
                break;
        }
    return irqs;
}

/* erster IRQ aus cand, den die Karte kann (mask 0 = alle) und den weder
   eine andere Karte noch PCI hat; sonst der erste, der ueberhaupt geht */
static unsigned char pick_irq(const unsigned char *cand, unsigned n, unsigned mask)
{
    unsigned c, i;
    unsigned char any = 0;
    for (c = 0; c < n; c++) {
        if (mask && !(mask & (1u << cand[c])))
            continue;
        if (!any)
            any = cand[c];
        if (pci_irqs() & (1u << cand[c]))
            continue;
        for (i = 0; i < nsock && !(sk[i].used && sk[i].irq == cand[c]); i++)
            ;
        if (i == nsock)
            return cand[c];
    }
    return any ? any : cand[0];
}

static int starts(const char *s, const char *k)
{
    while (*k)
        if (*s++ != *k++)
            return 0;
    return 1;
}

static void say(struct sock *s, unsigned i, const char *what)
{
    char *p = scat(line, "  PCMCIA.SYS: Sockel ");
    *p++ = (char)('0' + i);
    p = scat(p, " (");
    p = hex(p, s->port, s->port > 0xFFF ? 4 : 3);
    p = scat(p, "h): ");
    p = scat(p, what);
    if (vers[0]) {
        p = scat(p, " - ");
        p = scat(p, vers);
    }
    scat(p, "\n");
    dputs(line);
}

static void card_init(unsigned i, unsigned net_irq, int verbose)
{
    struct sock *s = &sk[i];
    unsigned c;
    char *p;
    static char tmp[64];                /* -zu: nicht auf dem Stapel       */

    vers[0] = 0;                        /* Name der vorigen Karte         */
    if ((xr(s, X_STATUS) & ST_DETECT) != ST_DETECT) {
        sock_off(s);
        if (verbose)
            say(s, i, "leer");
        return;
    }
    if (!sock_power(s)) {
        sock_off(s);
        say(s, i, "Karte meldet sich nicht bereit");
        return;
    }
    cs = s;
    cur_card = 0xFFFF;
    cis_walk(PK_NONE);
    if (!cis_cor || cis_cor >= 0x8000U) {
        attr_off(s);
        sock_off(s);
        say(s, i, "kein lesbares CIS (Speicherkarte?), ausgeschaltet");
        return;
    }
    if (starts(vers, "Adaptec, Inc. APA-14"))   /* ohne FUNCID             */
        cis_func = F_SCSI;
    s->cor = cis_cor;
    s->func = cis_func;
    if (verbose) {
        p = scat(tmp, "Funktion ");
        p = hex(p, cis_func, 2);
        p = scat(p, "h, COR ");
        p = hex(p, cis_cor, 4);
        scat(p, "h");
        say(s, i, tmp);
    }

    if (cis_func == F_FIXED) {          /* ATA                             */
        for (c = 0; c < 2 && !s->used; c++) {
            want_io = c ? 0x1F0 : 0x170;
            want_ctl = c ? 0x3F6 : 0x376;
            if (ports_taken(want_io) || !ports_free(want_io, 8) ||
                !ports_free(want_ctl, 2))
                continue;
            /* Index 3 sekundaer, 2 primaer (PC Card ATA); das CIS bestaetigt */
            s->index = (unsigned char)(c ? 2 : 3);
            if (cis_walk(PK_ATA))
                s->index = ent.index;
            s->io0 = want_io;  s->len0 = 8;
            s->io1 = want_ctl; s->len1 = 2;
            s->irq = (unsigned char)(c ? 14 : 15);
            s->used = 1;
        }
        if (!s->used) {
            attr_off(s);
            sock_off(s);
            say(s, i, "ATA-Karte, aber beide IDE-Kan\x84le belegt");
            return;
        }
    } else if (cis_func == F_SCSI) {    /* AIC-6360, Index nur aus dem CIS */
        static const unsigned char cand[] = { 9, 10, 11, 12 };  /* Netz: 10 */
        for (c = 0; c < 2 && !s->used; c++) {
            want_io = c ? 0x140 : 0x340;
            if (ports_taken(want_io) || !ports_free(want_io, 0x20) || !cis_walk(PK_SCSI))
                continue;
            s->index = ent.index;
            s->io0 = want_io; s->len0 = 0x20;
            s->len1 = 0;
            s->irq = pick_irq(cand, sizeof(cand), ent.irqmask);
            s->used = 1;
        }
        if (!s->used) {
            attr_off(s);
            sock_off(s);
            say(s, i, "SCSI-Karte, aber 340h und 140h belegt");
            return;
        }
    } else if (cis_func == F_NETWORK) {
        /* 3Com 3C589 (EtherLink III): 16 Ports, sonst NE2000 mit 32 */
        net_len = cis_man == 0x0101 && cis_card == 0x0589 ? 0x10 : 0x20;
        if (!cis_walk(PK_NET)) {
            attr_off(s);
            sock_off(s);
            say(s, i, "Netzkarte, keine passende Konfiguration oder kein freier Port");
            return;
        }
        s->index = ent.index;
        s->io0 = net_base; s->len0 = net_len;
        s->len1 = 0;
        if (net_irq)
            s->irq = (unsigned char)net_irq;
        else {
            static const unsigned char cand[] = { 10, 11, 5, 9, 3, 15 };
            s->irq = pick_irq(cand, sizeof(cand), ent.irqmask);
        }
        s->used = 1;
    } else {
        attr_off(s);
        sock_off(s);
        p = scat(tmp, cis_func == F_SERIAL ? "Modem/serielle Karte" : "Kartenart ");
        if (cis_func != F_SERIAL)
            p = hex(p, cis_func, 2);
        scat(p, " wird nicht unterst\x81tzt, ausgeschaltet");
        say(s, i, tmp);
        return;
    }

    if (!sock_setup(s)) {
        s->used = 0;
        sock_off(s);
        say(s, i, "Karte nach dem Einrichten nicht bereit");
        return;
    }
    nconf++;
    p = scat(tmp, s->func == F_FIXED ? "ATA an " : s->func == F_SCSI ? "SCSI an " : "Netz an ");
    p = hex(p, s->io0, 3);
    p = scat(p, "h, IRQ ");
    p = udec(p, s->irq);
    p = scat(p, ", Index ");
    udec(p, s->index);
    say(s, i, tmp);
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    const char __far *a;
    unsigned i, net_irq = 0, only = 0xFFFF, mp;
    int verbose = has_opt(r->args, "/V");
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if ((a = opt(r->args, "/I:")) != 0)
        for (; *a >= '0' && *a <= '9'; a++)
            net_irq = net_irq * 10 + (*a - '0');
    if (net_irq == 2)
        net_irq = 9;
    if (net_irq > 15)
        net_irq = 0;
    if ((a = opt(r->args, "/S:")) != 0 && *a >= '0' && *a <= '3')
        only = *a - '0';
    if ((a = opt(r->args, "/M:")) != 0) {
        mp = hexval(a) >> 8;            /* Segment -> 4-KB-Seite           */
        if (mp >= 0xC0 && mp <= 0xEF)
            mpage = mp;
    }
    if (has_opt(r->args, "/CB"))
        cardbus_legacy();

    find_chip(0x3E0, 0);
    find_chip(0x3E2, 0);
    if (!nsock)
        find_pd6729();
    if (!nsock)
        find_chip(0x3E0, 1);
    if (!nsock)
        find_chip(0x3E2, 1);
    if (!nsock) {
        dputs("  PCMCIA.SYS: kein 82365SL-kompatibler Controller gefunden\n");
        return;
    }
    /* Attributfenster: Bereich muss frei sein (liest FFh) */
    msel = devhlp(DH_PHYSMAP, mpage >> 4, WINSZ, (mpage & 15) << 12);
    if (!msel) {
        dputs("  PCMCIA.SYS: kein Platz f\x81r das Speicherfenster\n");
        return;
    }
    {
        unsigned char __far *m = MK_FP(msel, 0);
        for (i = 0; i < WINSZ; i += 64)
            if (m[i] != 0xFF) {
                p = scat(line, "  PCMCIA.SYS: Speicher bei ");
                p = hex(p, (unsigned long)mpage << 8, 4);
                scat(p, "h belegt, anderes Fenster mit /M:xxxx\n");
                dputs(line);
                return;
            }
    }
    p = scat(line, "  PCMCIA.SYS: ");
    p = udec(p, nsock);
    p = scat(p, " Sockel, Kennung ");
    p = hex(p, sk[0].ident, 2);
    scat(p, "h\n");
    dputs(line);
    for (i = 0; i < nsock; i++)
        if (only == 0xFFFF || only == i)
            card_init(i, net_irq, verbose);
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;
    unsigned i;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_OTHER, DRVB_ISA, DRVF_SUSPEND | DRVF_DEINIT,
                     "PCMCIA 82365SL", nsock ? sk[0].port : 0,
                     0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_SUSPEND:                   /* Sockel verlieren den Strom     */
        r->status = DRV_OK;
        break;
    case DRV_RESUME:                    /* Karten wie beim Start einrichten */
        for (i = 0; i < nsock; i++)
            if (sk[i].used) {
                cur_card = 0xFFFF;
                if (!sock_setup(&sk[i]))
                    sock_off(&sk[i]);
            }
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Sockel ausschalten */
        for (i = 0; i < nsock; i++)
            sock_off(&sk[i]);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
