/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UHCI.SYS - USB-Sticks an UHCI-Controllern (Intel PIIX3/PIIX4, VIA)
 * - AT-DOS 6.6, braucht einen 386
 *
 * CONFIG.SYS:  DEVICE=UHCI.SYS [/NOIRQ]
 *
 * Jeder Anschluss des Root-Hubs ist eine Wechselplatte (DRV_BS_REMOVABLE):
 * ein Laufwerksbuchstabe, auch wenn nichts steckt. Steckt ein USB-Stick
 * (Massenspeicher, Klasse 08h, SCSI-Befehlssatz 06h, Bulk-Only 50h), wird
 * er beim naechsten Zugriff (DRV_MEDIA) angemeldet; abgezogen meldet der
 * Anschluss "kein Medium". FAT12/16/32 haengt der Kernel ein wie beim ZIP.
 * Andere Geraete (Tastatur, Maus, Hub) bleiben unbenutzt.
 *
 * Achtung: der Treiber uebernimmt den Controller vom BIOS. Eine USB-
 * Tastatur, die das BIOS als PS/2-Tastatur nachbildet (Legacy-Emulation),
 * geht danach nicht mehr - dann UHCI.SYS weglassen (docs/TREIBER.md).
 *
 * Aufbau (nach der UHCI-Beschreibung von Intel, Rev. 1.1, USB 1.1 Kap. 9
 * und der Bulk-Only-Spezifikation 1.0 - eigener Code): eine Rahmenliste
 * mit 1024 Zeigern auf denselben Warteschlangenkopf (QH). Ein Auftrag ist
 * eine Kette von Transferdeskriptoren (TD), der Treiber haengt sie in den
 * QH, wartet (Interrupt am letzten TD, sonst Abfrage) und wertet aus. Die
 * Daten gehen per Busmaster direkt in den Puffer des Kernels. Je Auftrag
 * ein Kommando zur Zeit (alle Anschluesse in einer Sperrgruppe).
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"

unsigned inw(unsigned port);
#pragma aux inw = "in ax,dx" __parm [__dx] __value [__ax];
void outw(unsigned port, unsigned v);
#pragma aux outw = "out dx,ax" __parm [__dx] [__ax];
void outl(unsigned port, unsigned lo, unsigned hi);
#pragma aux outl = "push ebx" "mov bx,cx" "shl ebx,16" "mov bx,ax" \
    "mov eax,ebx" "out dx,eax" "pop ebx" \
    __parm [__dx] [__ax] [__cx] __modify [__ax];
/* Doppelwort im DMA-Speicher am Stueck lesen/schreiben (der Controller
   liest dieselben Felder gleichzeitig) */
unsigned long rd32(volatile void __far *p);
#pragma aux rd32 = "mov eax,es:[bx]" "mov edx,eax" "shr edx,16" \
    __parm [__es __bx] __value [__dx __ax];
void wr32(volatile void __far *p, unsigned lo, unsigned hi);
#pragma aux wr32 = "push ecx" "shl ecx,16" "mov cx,ax" "mov es:[bx],ecx" \
    "pop ecx" __parm [__es __bx] [__ax] [__cx];

#define wl(p, v)    wr32((p), (unsigned)(v), (unsigned)((v) >> 16))

/* Register (UHCI 1.1, Kap. 2.1) */
#define CMD         0x00                /* RS 1, HCRESET 2, GRESET 4, CF 40h, MAXP 80h */
#define STS         0x02                /* INT 1, ERR 2, RD 4, HSE 8, HCPE 10h, HCH 20h */
#define INTR        0x04
#define FRNUM       0x06
#define FRBASE      0x08
#define SOFMOD      0x0C
#define PORTSC      0x10
/* PORTSC: CCS 1, CSC 2 (w1c), PE 4, PEC 8 (w1c), LSDA 100h, PR 200h */
#define P_RW        0x1244              /* Bits, die beim Schreiben bleiben */

/* TD-Steuerwort */
#define T_ACTIVE    0x00800000UL
#define T_STALL     0x00400000UL
#define T_ERRS      0x00760000UL        /* Stall, Puffer, Babble, CRC/Zeit, Bitstuff */
#define T_IOC       0x01000000UL
#define T_LS        0x04000000UL
#define T_CERR3     0x18000000UL
#define T_SPD       0x20000000UL
#define PID_SETUP   0x2D
#define PID_IN      0x69
#define PID_OUT     0xE1

/* Lage im DMA-Speicher eines Controllers (3 Seiten) */
#define O_QH        0x1000
#define O_TD        0x1020
#define NTD         127
#define O_SETUP     0x2000
#define O_CBW       0x2010
#define O_CSW       0x2040
#define O_DATA      0x2100              /* 512 Byte: Deskriptoren, SCSI-Antworten */
#define MEMSZ       0x3000

#define NCTL        4
#define MAXN        16                  /* Sektoren je Lesen              */
#define EV(c)       (0x40 + (c))

static unsigned ctl_io[NCTL], ctl_sel[NCTL], ctl_irq[NCTL], ctl_np[NCTL];
static unsigned long ctl_phys[NCTL];
static unsigned nctl;
static volatile unsigned char irq_on;

struct unit {
    unsigned char  ctl, port, state;    /* 0 leer/neu, 1 Stick, 2 anderes Geraet,
                                           3 ausgeworfen (bis neu gesteckt) */
    unsigned char  addr, mps0, ls, iface;
    unsigned char  ein, eout, tin, tout, lun, wp, chg;
    unsigned char  msh;                 /* log2 der Paketgroesse Bulk     */
    unsigned long  blocks;
};
static struct unit un[DRV_MAXUNITS];
static unsigned nunits;

/* gerade benutzter Controller */
static unsigned cc;
static unsigned long tag = 1;
static unsigned td_done;                /* fertige TDs des letzten Laufs  */
static unsigned long xgot;              /* uebertragene Bytes             */
static unsigned char cdb[12];
static char line[100];

#define MEM         ((unsigned char __far *)MK_FP(ctl_sel[cc], 0))
#define PH(o)       (ctl_phys[cc] + (o))
#define TDP(i)      (MEM + O_TD + ((i) << 5))

static void u_irq(unsigned n)
{
    unsigned c, s;
    for (c = 0; c < nctl; c++)
        if (ctl_irq[c] == n && ((s = inw(ctl_io[c] + STS)) & 0x1F)) {
            outw(ctl_io[c] + STS, s & 0x1F);
            proc_run(EV(c));
        }
}

/* TD i: naechster folgt (oder letzter), pid, Geraet/Endpunkt, Toggle,
   Laenge, Pufferadresse, Zusatzbits */
static void td_set(unsigned i, int last, unsigned pid, unsigned addr, unsigned ep,
                   unsigned tog, unsigned len, unsigned long buf, unsigned long fl)
{
    unsigned char __far *t = TDP(i);
    unsigned long tok;

    tok = pid | ((unsigned long)addr << 8) | ((unsigned long)ep << 15) |
          ((unsigned long)tog << 19) | ((unsigned long)((len - 1) & 0x7FF) << 21);
    if (last)
        wl(t, 1UL);
    else
        wl(t, PH(O_TD + ((i + 1) << 5)) | 4);   /* Vf: Tiefe zuerst       */
    wl(t + 8, tok);
    wl(t + 12, buf);
    wl(t + 4, fl | T_ACTIVE | T_CERR3 | (last ? T_IOC : 0));
}

/* Kette TD 0..n-1 laufen lassen. 0 = alle fertig, 1 = kurzes Paket
   (Rest weggelassen), 2 = STALL, 3 = Fehler, 4 = Zeit um. td_done = Zahl
   der erfolgreichen TDs (das kurze mitgezaehlt), xgot += Bytes */
static int run(unsigned n, unsigned lim)
{
    unsigned char __far *qh = MEM + O_QH;
    unsigned long e, st, base = PH(O_TD);
    unsigned t0 = ticks(), i, k;
    int rc;

    wl(qh + 4, base);
    for (;;) {
        cli();
        e = rd32(qh + 4);
        if (e & 1) {
            rc = 0;
            k = n;
        } else {
            k = (unsigned)(e - base) >> 5;
            st = rd32(TDP(k) + 4);
            rc = -1;
            if (!(st & T_ACTIVE)) {
                if (st & T_ERRS)
                    rc = (st & T_STALL) ? 2 : 3;
                else if (((unsigned)st + 1 & 0x7FF) <
                         ((unsigned)(rd32(TDP(k) + 8) >> 21) + 1 & 0x7FF))
                    rc = 1;             /* kurzes Paket: QH bleibt stehen */
                /* sonst: TD voll fertig, der Controller hat den QH nur
                   noch nicht weitergestellt. Ohne IRQ sieht man diesen
                   Zwischenstand; frueher galt er als kurzes Paket und
                   brach Steuerauftraege ab (Stick unter /NOIRQ nicht
                   erkannt). Weiter warten, bis der QH steht. */
            }
        }
        if (rc >= 0) {
            sti();
            break;
        }
        if (irq_on)
            proc_block(EV(cc), 2);      /* kehrt mit STI zurueck          */
        else
            sti();
        if ((unsigned)(ticks() - t0) > lim) {
            rc = 4;
            break;
        }
    }
    if (rc) {
        wl(qh + 4, 1UL);                /* Schlange leer                  */
        for (i = 0; i < n; i++) {       /* Reste abschalten               */
            st = rd32(TDP(i) + 4);
            wl(TDP(i) + 4, st & ~T_ACTIVE);
        }
        if (rc == 4)
            delay(1);                   /* laufendes Paket ausklingen     */
    }
    if (rc == 1)
        k++;                            /* das kurze Paket ist fertig     */
    td_done = k;
    for (i = 0; i < k; i++) {
        st = rd32(TDP(i) + 4);
        xgot += (unsigned)(st + 1) & 0x7FF;
    }
    return rc;
}

/* Steuerauftrag an Endpunkt 0: Daten in O_DATA (len <= 512).
   -> Bytes, -1 = Fehler */
static int ctrl(struct unit *u, unsigned rt, unsigned rq, unsigned val,
                unsigned idx, unsigned len)
{
    unsigned char __far *s = MEM + O_SETUP;
    unsigned n = 0, off = 0, l, tog = 1, in = rt & 0x80;
    unsigned long ls = u->ls ? T_LS : 0;
    int rc;

    s[0] = (unsigned char)rt;
    s[1] = (unsigned char)rq;
    s[2] = (unsigned char)val;
    s[3] = (unsigned char)(val >> 8);
    s[4] = (unsigned char)idx;
    s[5] = (unsigned char)(idx >> 8);
    s[6] = (unsigned char)len;
    s[7] = (unsigned char)(len >> 8);
    td_set(0, !len, PID_SETUP, u->addr, 0, 0, 8, PH(O_SETUP), ls);
    while (off < len && n < NTD - 2) {
        l = len - off > u->mps0 ? u->mps0 : len - off;
        n++;
        td_set(n, off + l >= len, in ? PID_IN : PID_OUT, u->addr, 0, tog, l,
               PH(O_DATA + off), ls | (in ? T_SPD : 0));
        tog ^= 1;
        off += l;
    }
    xgot = 0;
    rc = run(n + 1, 100);
    if (rc != 0 && rc != 1)
        return -1;
    xgot -= 8;                          /* SETUP zaehlt nicht             */
    l = (unsigned)xgot;
    /* Statusstufe: andere Richtung, Toggle 1, ohne Daten */
    td_set(0, 1, in && len ? PID_OUT : PID_IN, u->addr, 0, 1, 0, 0, ls);
    if (run(1, 100))
        return -1;
    return (int)l;
}

/* Bulk: in = 1 vom Geraet. 0 = ok (auch kurz), 1 = STALL, 2 = Fehler */
static int bulk(struct unit *u, int in, unsigned long ph, unsigned long len)
{
    unsigned n, i, l, mps = 1u << u->msh;
    unsigned char *tg = in ? &u->tin : &u->tout;
    unsigned long need;
    int rc;

    while (len) {
        need = (len + mps - 1) >> u->msh;
        n = need > NTD ? NTD : (unsigned)need;
        for (i = 0; i < n; i++) {
            l = len > mps ? mps : (unsigned)len;
            td_set(i, i == n - 1, in ? PID_IN : PID_OUT, u->addr, in ? u->ein : u->eout,
                   *tg, l, ph, in ? T_SPD : 0);
            *tg ^= 1;
            ph += l;
            len -= l;
        }
        rc = run(n, 500);
        if (rc) {
            /* Toggle nach den wirklich fertigen TDs */
            *tg ^= (unsigned char)((n - td_done) & 1);
            if (rc == 1)
                return 0;
            return rc == 2 ? 1 : 2;
        }
    }
    return 0;
}

static void clear_halt(struct unit *u, int in)
{
    ctrl(u, 0x02, 1, 0, in ? (u->ein | 0x80) : u->eout, 0);
    if (in)
        u->tin = 0;
    else
        u->tout = 0;
}

static void reset_rec(struct unit *u)
{
    ctrl(u, 0x21, 0xFF, 0, u->iface, 0);    /* Bulk-Only Mass Storage Reset */
    clear_halt(u, 1);
    clear_halt(u, 0);
}

/* SCSI-Befehl cdb[0..n-1] ueber Bulk-Only. 0 = ok, 1 = CHECK CONDITION,
   2 = Transportfehler */
static int scsi(struct unit *u, unsigned n, int in, unsigned long ph, unsigned long len)
{
    unsigned char __far *w = MEM + O_CBW;
    unsigned char __far *s = MEM + O_CSW;
    unsigned i;
    int rc;

    wl(w, 0x43425355UL);                /* "USBC"                         */
    tag++;
    wl(w + 4, tag);
    wl(w + 8, len);
    w[12] = len && in ? 0x80 : 0;
    w[13] = u->lun;
    w[14] = (unsigned char)n;
    for (i = 0; i < 16; i++)
        w[15 + i] = (unsigned char)(i < n ? cdb[i] : 0);
    if (bulk(u, 0, PH(O_CBW), 31)) {
        reset_rec(u);
        return 2;
    }
    if (len) {
        rc = bulk(u, in, ph, len);
        if (rc == 1)
            clear_halt(u, in);
        else if (rc) {
            reset_rec(u);
            return 2;
        }
    }
    s[0] = 0;
    rc = bulk(u, 1, PH(O_CSW), 13);
    if (rc == 1) {
        clear_halt(u, 1);
        rc = bulk(u, 1, PH(O_CSW), 13);
    }
    if (rc || rd32(s) != 0x53425355UL || rd32(s + 4) != tag || s[12] > 1) {
        reset_rec(u);
        return 2;
    }
    return s[12];
}

static void cdb_clr(unsigned char op)
{
    unsigned i;
    for (i = 1; i < 12; i++)
        cdb[i] = 0;
    cdb[0] = op;
}

/* REQUEST SENSE -> Schluessel << 8 | ASC */
static unsigned sense(struct unit *u)
{
    unsigned char __far *d = MEM + O_DATA;
    cdb_clr(0x03);
    cdb[4] = 18;
    d[2] = d[12] = 0;
    if (scsi(u, 6, 1, PH(O_DATA), 18))
        return 0;
    return ((d[2] & 15) << 8) | d[12];
}

static unsigned long be32(unsigned char __far *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}

/* Bereit? 0 = ja (blocks, wp gesetzt), 1 = kein Medium, 2 = Fehler */
static int ready(struct unit *u)
{
    unsigned char __far *d = MEM + O_DATA;
    unsigned k, sk, spin = 0;
    unsigned long n;

    for (k = 0; k < 6; k++) {
        cdb_clr(0x00);                  /* TEST UNIT READY                */
        if (scsi(u, 6, 0, 0, 0) == 0)
            break;
        sk = sense(u);
        if ((sk >> 8) == 6)
            u->chg = 1;
        else if ((sk >> 8) == 2 && (sk & 0xFF) == 0x3A)
            return 1;
        else if (sk == 0x204 && spin < 20) {
            spin++;
            k--;
            delay(10);
        }
    }
    if (k == 6)
        return 2;
    cdb_clr(0x25);                      /* READ CAPACITY(10)              */
    if (scsi(u, 10, 1, PH(O_DATA), 8))
        return 2;
    if (be32(d + 4) != 512)             /* nur 512-Byte-Sektoren          */
        return 2;
    n = be32(d) + 1;
    if (u->blocks != n)
        u->chg = 1;
    u->blocks = n;
    cdb_clr(0x1A);                      /* MODE SENSE(6), alle Seiten      */
    cdb[2] = 0x3F;
    cdb[4] = 4;
    d[2] = 0;
    u->wp = scsi(u, 6, 1, PH(O_DATA), 4) == 0 && (d[2] & 0x80);
    return 0;
}

/* Name aus INQUIRY (Hersteller + Produkt) an p haengen */
static char *inq_name(struct unit *u, char *p)
{
    unsigned char __far *d = MEM + O_DATA;
    unsigned i, sp = 0;
    cdb_clr(0x12);
    cdb[4] = 36;
    if (scsi(u, 6, 1, PH(O_DATA), 36))
        return scat(p, "USB-Speicher");
    for (i = 8; i < 32; i++) {
        if (d[i] <= ' ' || d[i] >= 0x7F) {
            sp = 1;
            continue;
        }
        if (sp && *(p - 1) != ' ' && *(p - 1) != ':')
            *p++ = ' ';
        sp = 0;
        *p++ = (char)d[i];
    }
    *p = 0;
    return p;
}

static void port_wr(unsigned p, unsigned set)
{
    outw(p, (inw(p) & P_RW) | set);
}

/* Geraet am Anschluss anmelden. 1 = Massenspeicher bereit zum Fragen,
   0 = nichts/anderes Geraet (state 2) */
static int attach(struct unit *u, unsigned addr)
{
    unsigned p = ctl_io[cc] + PORTSC + 2 * u->port, k, tot, i, ok = 0;
    unsigned char __far *d = MEM + O_DATA;
    unsigned char cfg, cls, in_if = 0, ep, mi = 0, mo = 0;
    unsigned w;

    u->state = 2;
    port_wr(p, 0x000A);                 /* Wechselmerker loeschen         */
    if (!(inw(p) & 1))
        return u->state = 0;
    delay(10);                          /* Stecker sitzt (USB: 100 ms)    */
    port_wr(p, 0x0200);                 /* Reset 50 ms                    */
    delay(6);
    outw(p, inw(p) & P_RW & ~0x0200);
    for (k = 0; k < 10 && !(inw(p) & 4); k++) {
        port_wr(p, 0x000E);             /* einschalten, Merker weg        */
        delay(1);
    }
    if (!(inw(p) & 4))
        return 0;
    delay(2);
    u->ls = (inw(p) & 0x100) != 0;
    if (u->ls)
        return 0;                       /* langsam: Tastatur/Maus         */
    u->addr = 0;
    u->mps0 = 8;
    if (ctrl(u, 0x80, 6, 0x0100, 0, 8) < 8)
        return 0;
    w = d[7];
    if (w == 16 || w == 32 || w == 64)
        u->mps0 = (unsigned char)w;
    if (ctrl(u, 0x00, 5, addr, 0, 0) < 0)
        return 0;
    delay(2);
    u->addr = (unsigned char)addr;
    if (ctrl(u, 0x80, 6, 0x0200, 0, 9) < 9)
        return 0;
    tot = d[2] | (d[3] << 8);
    if (tot > 512)
        tot = 512;
    if ((int)(tot = ctrl(u, 0x80, 6, 0x0200, 0, tot)) < 9)
        return 0;
    cfg = d[5];
    for (i = 0; i + 2 <= tot && d[i] >= 2; i += d[i]) {
        if (d[i + 1] == 4) {            /* Schnittstelle                  */
            if (ok)
                break;
            cls = d[i + 5];
            in_if = cls == 8 && (d[i + 6] == 6 || d[i + 6] == 5 || d[i + 6] == 2) &&
                    d[i + 7] == 0x50;
            u->iface = d[i + 2];
        } else if (d[i + 1] == 5 && in_if && (d[i + 3] & 3) == 2) {
            ep = d[i + 2];
            w = d[i + 4] | (d[i + 5] << 8);
            if (ep & 0x80) {
                u->ein = ep & 15;
                mi = (unsigned char)w;
            } else {
                u->eout = ep & 15;
                mo = (unsigned char)w;
            }
            ok = mi && mo;
        }
    }
    if (!ok)
        return 0;
    w = mi < mo ? mi : mo;
    for (u->msh = 3; u->msh < 6 && (1u << (u->msh + 1)) <= w; u->msh++)
        ;
    if (ctrl(u, 0x00, 9, cfg, 0, 0) < 0)
        return 0;
    u->tin = u->tout = 0;
    u->lun = 0;
    u->blocks = 0;
    u->chg = 1;
    u->state = 1;
    return 1;
}

/* Text ins Protokoll: "USB n: ..." */
static void log_unit(struct unit *u, unsigned n)
{
    char *p = scat(line, "  USB-Anschlu\xE1 ");
    p = udec(p, n + 1);
    p = scat(p, ": ");
    if (u->state == 1) {
        p = inq_name(u, p);
        if (u->blocks) {
            p = scat(p, ", ");
            p = udec(p, (unsigned)(u->blocks >> 11));
            p = scat(p, " MB");
        }
        if (u->wp)
            p = scat(p, ", schreibgesch\x81tzt");
    } else
        p = scat(p, u->state == 2 ? "anderes Ger\x84t" : "leer");
    scat(p, "\n");
}

/* Controller einrichten (Start und nach dem Aufwachen) */
static void hc_start(unsigned c)
{
    unsigned io = ctl_io[c], k;
    unsigned char __far *m = MK_FP(ctl_sel[c], 0);
    unsigned long qh = ctl_phys[c] + O_QH;

    outw(io + CMD, 0);
    for (k = 0; k < 20 && !(inw(io + STS) & 0x20); k++)
        delay(1);
    outw(io + CMD, 4);                  /* globaler Reset                 */
    delay(2);
    outw(io + CMD, 0);
    delay(1);
    outw(io + CMD, 2);                  /* Controller-Reset               */
    for (k = 0; k < 20 && (inw(io + CMD) & 2); k++)
        delay(1);
    for (k = 0; k < 1024; k++)
        wl(m + 4 * k, qh | 2);
    wl(m + O_QH, 1UL);
    wl(m + O_QH + 4, 1UL);
    outl(io + FRBASE, (unsigned)ctl_phys[c], (unsigned)(ctl_phys[c] >> 16));
    outw(io + FRNUM, 0);
    outp(io + SOFMOD, 64);
    outw(io + STS, 0x3F);
    outw(io + INTR, irq_on ? 0x0D : 0); /* Zeit/CRC, IOC, kurzes Paket    */
    outw(io + CMD, 0xC1);               /* MAXP 64, CF, laufen            */
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc, i, k, io, np, c, u, firq = 0;
    unsigned long v;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    for (i = 0; nctl < NCTL && (loc = devhlp(DH_PCICLASS, i, 0x0C03, 0)) != 0xFFFF; i++) {
        if (((pci_rd(loc, 8) >> 8) & 0xFF) != 0x00)
            continue;                   /* nicht UHCI (OHCI/EHCI)         */
        io = (unsigned)pci_rd(loc, 0x20) & 0xFFE0;
        if (!io || claim(RES_IO, io, 32))
            continue;
        c = nctl;
        ctl_sel[c] = devhlp(DH_DMABUF, 0, MEMSZ, (unsigned)&ctl_phys[c]);
        if (!ctl_sel[c]) {
            dputs("  UHCI.SYS: kein Speicher\n");
            break;
        }
        v = pci_rd(loc, 4);
        pci_wr(loc, 4, (v & 0xFFFF) | 5, 2);    /* E/A und Busmaster an  */
        v = pci_rd(loc, 0xC0) & 0xFFFF;
        pci_wr(loc, 0xC0, 0x8F00, 2);   /* BIOS-Nachbildung (SMI) aus      */
        ctl_io[c] = io;
        ctl_irq[c] = (unsigned)pci_rd(loc, 0x3C) & 0xFF;
        for (np = 0; np < 8 && nunits + np < DRV_MAXUNITS; np++) {
            k = inw(io + PORTSC + 2 * np);
            if (!(k & 0x80) || k == 0xFFFF)
                break;
        }
        if (np > 2)
            np = 2;                     /* UHCI: zwei Anschluesse          */
        ctl_np[c] = np;
        p = scat(line, "  USB (UHCI, PCI ");
        p = hex(p, loc >> 8, 2);
        p = scat(p, ":");
        p = hex(p, (loc >> 3) & 31, 2);
        p = scat(p, ") an ");
        p = hex(p, io, 4);
        p = scat(p, "h, IRQ ");
        p = udec(p, ctl_irq[c]);
        p = scat(p, ", ");
        p = udec(p, np);
        p = scat(p, " Anschl\x81sse");
        if (v & 0x1F)
            p = scat(p, " (BIOS-Nachbildung abgeschaltet)");
        scat(p, "\n");
        dputs(line);
        for (k = 0; k < np; k++) {
            un[nunits].ctl = (unsigned char)c;
            un[nunits].port = (unsigned char)k;
            nunits++;
        }
        nctl++;
    }
    if (!nctl) {
        dputs("  UHCI.SYS: kein UHCI-Controller gefunden\n");
        return;
    }
    if (!has_opt(r->args, "/NOIRQ")) {
        for (c = 0; c < nctl; c++) {
            if (!ctl_irq[c] || ctl_irq[c] >= 16) {
                firq = 1;
                break;
            }
            for (k = 0; k < c && ctl_irq[k] != ctl_irq[c]; k++)
                ;
            if (k == c && set_irq(ctl_irq[c], u_irq)) {
                firq = 1;
                for (k = 0; k < c; k++)
                    unset_irq(ctl_irq[k]);
                break;
            }
        }
        if (firq)
            dputs("  UHCI.SYS: IRQ belegt, Abfragebetrieb\n");
        else
            irq_on = 1;
    }
    for (c = 0; c < nctl; c++)
        hc_start(c);
    /* PIRQD fuer die Interrupts der Controller (PIIX: Bit 13 von LEGSUP) */
    for (i = 0; (loc = devhlp(DH_PCICLASS, i, 0x0C03, 0)) != 0xFFFF; i++)
        if (((pci_rd(loc, 8) >> 8) & 0xFF) == 0)
            pci_wr(loc, 0xC0, 0x2000, 2);
    for (u = 0; u < nunits; u++) {
        cc = un[u].ctl;
        if (attach(&un[u], u + 1) && ready(&un[u]))
            un[u].blocks = 0;
        log_unit(&un[u], u);
        dputs(line);
        r->blocks[u] = un[u].state == 1 ? un[u].blocks : 0;
        r->bsize[u] = DRV_BS_REMOVABLE | DRV_BS_HOTPLUG;    /* Buchstabe
                                           nur, wenn ein Stick steckt   */
        un[u].chg = 0;
    }
    r->units = (unsigned char)nunits;
    r->count = MAXN | DRV_CNT_WMULTI;   /* auch WRITE bis 16 Sektoren:
                                           je Auftrag CBW + Daten + CSW,
                                           sektorweise kam USB 1.1 kaum
                                           ueber 100 KB/s */
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

/* Anschluss abfragen: neu gesteckt/abgezogen? -> 1 = Stick da */
static int check_port(unsigned n)
{
    struct unit *u = &un[n];
    unsigned p, s;

    cc = u->ctl;
    p = ctl_io[cc] + PORTSC + 2 * u->port;
    s = inw(p);
    if (u->state == 3 && (s & 3) == 1)
        return 0;                       /* ausgeworfen, steckt noch       */
    if (s & 2) {                        /* Stecker gewechselt             */
        u->state = 0;
        u->chg = 1;
    }
    if (!(s & 1)) {
        if (u->state)
            u->chg = 1;
        u->state = 0;
        return 0;
    }
    if (u->state == 0) {                /* neu gesteckt: anmelden          */
        if (attach(u, n + 1) && ready(u))
            u->blocks = 0;
        log_unit(u, n);
        for (s = 0; line[s]; s++)
            ;
        devhlp(DH_KLOG, 0, (unsigned)line, s);
    }
    return u->state == 1;
}

static void media(struct drv_req __far *r)
{
    unsigned n = r->unit;
    struct unit *u;
    int rc;

    r->count = 0;
    r->status = DRV_ERR_IO;
    if (n >= nunits)
        return;
    u = &un[n];
    if (!check_port(n)) {
        if (u->chg)
            r->count = 1;
        u->chg = 0;
        r->status = DRV_ERR_NOTREADY;
        return;
    }
    rc = ready(u);
    if (rc == 1) {
        r->status = DRV_ERR_NOTREADY;
        return;
    }
    if (rc)
        return;
    if (u->chg) {
        r->lba = u->blocks;
        r->count = 1;
        u->chg = 0;
    }
    r->status = DRV_OK;
}

static void xfer(struct drv_req __far *r, int write)
{
    unsigned n = r->unit, cnt = r->count ? r->count : 1, k, sk;
    unsigned long l = r->lba, ph = r->buf_phys;
    struct unit *u;
    int rc;

    if (n >= nunits) {
        r->status = DRV_ERR_IO;
        return;
    }
    u = &un[n];
    cc = u->ctl;
    if (u->state != 1 || (inw(ctl_io[cc] + PORTSC + 2 * u->port) & 3) != 1) {
        r->status = u->state == 1 ? DRV_ERR_CHANGED : DRV_ERR_NOTREADY;
        if (u->state == 1)
            u->chg = 1;
        return;
    }
    if (write && u->wp) {
        r->status = DRV_ERR_WP;
        return;
    }
    if (cnt > MAXN)
        cnt = MAXN;
    for (k = 0; k < 3; k++) {
        cdb_clr(write ? 0x2A : 0x28);
        cdb[2] = (unsigned char)(l >> 24);
        cdb[3] = (unsigned char)(l >> 16);
        cdb[4] = (unsigned char)(l >> 8);
        cdb[5] = (unsigned char)l;
        cdb[8] = (unsigned char)cnt;
        rc = scsi(u, 10, !write, ph, (unsigned long)cnt << 9);
        if (rc == 0) {
            r->status = DRV_OK;
            return;
        }
        if ((inw(ctl_io[cc] + PORTSC + 2 * u->port) & 3) != 1) {
            u->chg = 1;                 /* abgezogen                      */
            r->status = DRV_ERR_CHANGED;
            return;
        }
        if (rc == 1) {
            sk = sense(u);
            if ((sk >> 8) == 6) {
                u->chg = 1;
                r->status = DRV_ERR_CHANGED;
                return;
            }
            if ((sk >> 8) == 7) {
                r->status = DRV_ERR_WP;
                return;
            }
            if (sk == 0x23A) {
                r->status = DRV_ERR_NOTREADY;
                return;
            }
        }
    }
    r->status = DRV_ERR_IO;
}

static void flush_all(void)
{
    unsigned n;
    for (n = 0; n < nunits; n++)
        if (un[n].state == 1) {
            cc = un[n].ctl;
            cdb_clr(0x35);              /* SYNCHRONIZE CACHE (darf fehlen) */
            scsi(&un[n], 10, 0, 0, 0);
        }
}

static void stop_all(void)
{
    unsigned c;
    for (c = 0; c < nctl; c++) {
        outw(ctl_io[c] + INTR, 0);
        outw(ctl_io[c] + CMD, 0);
    }
}

void strategy(void)
{
    struct drv_req __far *r = REQ;      /* REQ gilt nur bis zum Schlafen  */
    unsigned n;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISK, DRVB_USB, (irq_on ? DRVF_IRQ : 0) | DRVF_DMA |
                     DRVF_FLUSH | DRVF_MEDIA | DRVF_EJECT | DRVF_SUSPEND |
                     DRVF_DEINIT, "USB-Massenspeicher (UHCI)", ctl_io[0],
                     irq_on ? ctl_irq[0] : 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_READ:
        xfer(r, 0);
        break;
    case DRV_WRITE:
        xfer(r, 1);
        break;
    case DRV_MEDIA:
        media(r);
        break;
    case DRV_FLUSH:
        flush_all();
        r->status = DRV_OK;
        break;
    case DRV_EJECT:                     /* Stick darf raus                */
        n = r->unit;
        r->status = DRV_ERR_CMD;
        if (n < nunits && un[n].state == 1) {
            cc = un[n].ctl;
            cdb_clr(0x35);
            scsi(&un[n], 10, 0, 0, 0);
            cdb_clr(0x1B);              /* START STOP UNIT, LoEj          */
            cdb[4] = 2;
            scsi(&un[n], 6, 0, 0, 0);
            /* wie "sicher entfernen": Anschluss aus, der Stick bleibt
               abgemeldet, bis er abgezogen und neu gesteckt wird (viele
               Sticks und 86Box kennen LoEj nicht und waeren sonst beim
               naechsten Zugriff wieder da) */
            n = ctl_io[cc] + PORTSC + 2 * un[n].port;
            outw(n, inw(n) & P_RW & ~4);
            un[r->unit].state = 3;
            un[r->unit].chg = 1;
            r->status = DRV_OK;
        }
        break;
    case DRV_SUSPEND:
        flush_all();
        stop_all();
        r->status = DRV_OK;
        break;
    case DRV_RESUME:                    /* alles neu anmelden              */
        for (n = 0; n < nctl; n++)
            hc_start(n);
        for (n = 0; n < nunits; n++) {
            un[n].state = 0;
            un[n].chg = 1;
        }
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:
        stop_all();
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
