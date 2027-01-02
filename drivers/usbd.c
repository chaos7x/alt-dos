/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * USBD.SYS - USB-Kern (USB-DDI 1.0, include/usbddi.h, docs/USB.md)
 * - AT-DOS 6.7, braucht einen 386
 *
 * CONFIG.SYS:  DEVICE=USBD.SYS        (vor den Host- und Klassentreibern)
 *
 * Aufteilung wie OS/2 (USBD.SYS + USBxHCD + Klassentreiber): Host-Treiber
 * (UHCI.SYS, OHCI.SYS, EHCI.SYS, XHCI.SYS) melden ihre Controller an, Klassentreiber
 * (USBSTOR.SYS, USBHID.SYS) ihre Klassen. USBD bemerkt Ein- und
 * Ausstecken am Root-Hub und an Hubs (die bedient es selbst, Klasse 09h),
 * vergibt Adressen, liest Geraete- und Konfigurationsdeskriptor, setzt die
 * Konfiguration, fuehrt die Datenumschaltbits und teilt die
 * Schnittstellen den Klassentreibern zu. Uebertragungen der
 * Klassentreiber gehen durch USBD (UD_XFER) zum Host-Treiber.
 *
 * Anschluesse laufen als kleine Zustandsmaschine (leer -> entprellen 100 ms
 * -> Reset -> anmelden), damit sie auch aus dem Nachlauf (DH_POLL, darf
 * nicht schlafen) weiterkommen: dort wird nur gefragt, wenn der Controller
 * gerade keinen Auftrag einer Aufgabe hat; Steuerauftraege laufen dann mit
 * UF_NOSLEEP. Aus Aufgaben (INIT, UD_SCAN von USBSTOR) laeuft dieselbe
 * Maschine mit Schlafen bis zum Stillstand.
 *
 * Eigener Code nach USB 2.0 Kap. 9 und 11 (Hub), kein fremder Code.
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#define USBD_CORE
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"

#define NBUS    6
#define NROOT   64                      /* Anschluesse aller Root-Hubs    */
#define NDEV    16                      /* Plaetze 1..15                  */
#define NHUB    4
#define NHP     8                       /* Anschluesse je Hub             */
#define NPORT   (NROOT + NHUB * NHP)
#define NIF     4
#define NCL     6
#define NINTR   12

/* DMA-Speicher (eine Seite) */
#define O_DESC  0x000                   /* Deskriptoren, 512 Byte         */
#define DESCSZ  512
#define O_HST   0x200                   /* Anschlusszustand eines Hubs    */
#define O_HUBI  0x300                   /* Wechselbits je Hub, 16 Byte    */

/* Anschlusszustaende */
#define P_EMPTY 0
#define P_DEB   1                       /* entprellen                     */
#define P_RST   2                       /* Reset laeuft                   */
#define P_DEV   3                       /* Geraet angemeldet              */
#define P_FAIL  4                       /* Geraet unbrauchbar, bis abgezogen */
#define P_OFF   5                       /* abgeschaltet (UD_PORTOFF)      */

struct bus {
    struct idc_ent ent;
    unsigned char  used, hc, np, kind;
    unsigned char  p0;                  /* erster Anschluss in pt[]       */
    unsigned char  own;                 /* HCS_OPEN: vergibt die Adressen */
    unsigned short active;              /* laufende Auftraege von Aufgaben */
    unsigned short irq, io, pci;
    unsigned char  amap[16];            /* Adressen 1..127 belegt         */
};
struct prt {
    unsigned char  st, dev, tries;
    unsigned char  bus;                 /* Root-Hub: Controller           */
    unsigned short t;
};
struct ifc {
    unsigned char  num, cls, sub, proto, nep, owner;    /* owner FFh = frei */
    struct usb_ep  ep[USB_NEP];
    unsigned char  burst[USB_NEP];      /* USB 3                          */
};
struct dev {
    unsigned char  used, gen, bus, addr, speed, hub, port, level, cfg, nif;
    unsigned char  alts;                /* Bit je ifc: hat weitere Fassungen */
    unsigned char  hubix;               /* Platz in hubs[], FFh = kein Hub */
    unsigned char  pi;                  /* Anschluss (prt[])              */
    unsigned char  dcls;
    unsigned short vid, pid, rel, togi, togo, mps0;
    struct ifc     ifc[NIF];
};
struct hub {
    unsigned char  dev, np, chg, rp;    /* rp: naechster fuer die Nachschau */
    unsigned short last;
    struct usb_req ir;                  /* Wechselbits (Interrupt-Endpunkt) */
};
struct cl {
    struct usb_clreg r;
    unsigned char  used;
};
struct intr {
    struct usb_req __far *r;
    unsigned char  dev;
};

static struct bus  bs[NBUS];
static struct prt  pt[NPORT];
static struct dev  dv[NDEV];
static struct hub  hubs[NHUB];
static struct cl   cls[NCL];
static struct intr irs[NINTR];

static unsigned dsel;                   /* DMA-Seite                      */
static unsigned long dphys;
static unsigned char nosleep;           /* Nachlauf: nicht schlafen       */
static unsigned char quick;             /* Nachschau: kurze Frist         */
static unsigned char busy;              /* Maschine laeuft (Aufgabe)      */
static unsigned char in_init;           /* Ausgaben ins Startprotokoll    */
static unsigned short next_scan;
static struct usb_call hc_c, cl_c, pc_c, op_c;
static struct usb_hcdev hd;             /* HC_OPEN, HC_HUB                */
static struct usb_req cr;               /* eigene Steuerauftraege         */
static struct usb_dev di;
static char line[100];
static struct idc_ent self_hub;         /* Fertigmeldung der Hub-Bits     */

#define D(o)    ((unsigned char __far *)MK_FP(dsel, (o)))

static void say(void)
{
    unsigned n;
    if (in_init) {
        dputs(line);
        return;
    }
    for (n = 0; line[n]; n++)
        ;
    devhlp(DH_KLOG, 0, (unsigned)line, n);
}

static void bwait(unsigned n)
{
    if (nosleep)
        spin(n);
    else
        delay(n);
}

/* --- Uebertragungen -------------------------------------------------- */

static unsigned hdl(unsigned s)
{
    return ((unsigned)dv[s].gen << 8) | s;
}

/* Kennung -> Platz, 0 = ungueltig */
static unsigned slot_of(unsigned h)
{
    unsigned s = h & 0xFF;
    if (!s || s >= NDEV || !dv[s].used || dv[s].gen != (unsigned char)(h >> 8))
        return 0;
    return s;
}

/* Paketgroesse und (USB 3) Pakete je Zug des Endpunkts r->ep */
static void ep_mps(struct dev *d, struct usb_req __far *r)
{
    unsigned i, k, ep = r->ep;
    r->burst = 0;
    r->mps = 0;
    if (!(ep & 15))
        r->mps = d->mps0;
    else
        for (i = 0; i < d->nif; i++)
            for (k = 0; k < d->ifc[i].nep; k++)
                if (d->ifc[i].ep[k].addr == ep) {
                    r->mps = d->ifc[i].ep[k].mps;
                    r->burst = d->ifc[i].burst[k];
                    return;
                }
}

/* Umsetzer fuer Platz s: Full/Low-Speed hinter einem USB-2.0-Hub geht ueber
   den naechsten davon. -> Adresse des Hubs, 0 = keiner; Anschluss in tt_p */
static unsigned char tt_p;
static unsigned tt_of(unsigned s)
{
    if (dv[s].speed < USB_HIGH)
        for (; dv[s].hub; s = dv[s].hub)
            if (dv[dv[s].hub].speed == USB_HIGH) {
                tt_p = dv[s].port;
                return dv[dv[s].hub].addr;
            }
    tt_p = 0;
    return 0;
}

/* Auftrag an den Host-Treiber (Kennung in r->dev) */
static unsigned xfer(struct usb_req __far *r)
{
    unsigned s = slot_of(r->dev), st, b, in, bit;
    struct dev *d;

    r->actual = 0;
    if (r->version != USB_DDI_VER || r->size < sizeof(struct usb_req))
        return r->status = US_BAD;
    if (!s)
        return r->status = US_GONE;
    d = &dv[s];
    r->addr = d->addr;
    r->speed = d->speed;
    ep_mps(d, r);
    r->tt_hub = (unsigned char)tt_of(s);
    r->tt_port = tt_p;
    if (!r->mps)
        return r->status = US_BAD;
    in = (r->ep & 0x80) != 0;
    bit = 1u << (r->ep & 15);
    r->toggle = (unsigned char)(((in ? d->togi : d->togo) & bit) != 0);
    if (nosleep)
        r->flags |= UF_NOSLEEP;
    b = d->bus;
    hc_c.fn = HC_XFER;
    hc_c.hc = bs[b].hc;
    hc_c.p = r;
    if (r->type == UT_INTR) {
        for (in = 0; in < NINTR && irs[in].r; in++)
            ;
        if (in == NINTR)
            return r->status = US_NOMEM;
        r->status = US_PENDING;
        irs[in].r = r;
        irs[in].dev = (unsigned char)s;
        st = IDC(&bs[b].ent, &hc_c);
        if (st != US_PENDING)
            irs[in].r = 0;
        return r->status = st;
    }
    if (!nosleep)
        bs[b].active++;
    st = IDC(&bs[b].ent, &hc_c);
    if (!nosleep)
        bs[b].active--;
    if (!dv[s].used)                    /* waehrenddessen abgezogen        */
        return r->status = US_GONE;
    if (r->type != UT_CTRL) {
        if (r->toggle)
            in ? (d->togi |= bit) : (d->togo |= bit);
        else
            in ? (d->togi &= ~bit) : (d->togo &= ~bit);
    } else if (st == US_OK) {
        /* SET_CONFIGURATION/SET_INTERFACE: alle Bits auf 0; CLEAR_FEATURE
           (ENDPOINT_HALT): das Bit dieses Endpunkts */
        if (r->setup[0] == 0 && r->setup[1] == 9 || r->setup[0] == 1 && r->setup[1] == 11)
            d->togi = d->togo = 0;
        else if (r->setup[0] == 2 && r->setup[1] == 1 && !r->setup[2]) {
            bit = 1u << (r->setup[4] & 15);
            if (r->setup[4] & 0x80)
                d->togi &= ~bit;
            else
                d->togo &= ~bit;
        }
    }
    return r->status = st;
}

static unsigned cancel(struct usb_req __far *r)
{
    unsigned i, s;
    for (i = 0; i < NINTR && irs[i].r != r; i++)
        ;
    if (i == NINTR)
        return US_BAD;
    s = irs[i].dev;
    irs[i].r = 0;
    hc_c.fn = HC_CANCEL;
    hc_c.hc = bs[dv[s].bus].hc;
    hc_c.p = r;
    IDC(&bs[dv[s].bus].ent, &hc_c);
    return US_OK;
}

/* Steuerauftrag von USBD selbst an Platz s, Daten in D(O_DESC)/O_HST
   -> Bytes, -1 = Fehler */
static int ctrl(unsigned s, unsigned rt, unsigned rq, unsigned val, unsigned idx,
                unsigned len, unsigned off)
{
    cr.version = USB_DDI_VER;
    cr.size = sizeof(cr);
    cr.dev = hdl(s);
    cr.type = UT_CTRL;
    cr.ep = (unsigned char)(rt & 0x80);
    cr.flags = UF_SHORTOK;
    cr.len = len;
    cr.buf = dphys + off;
    cr.setup[0] = (unsigned char)rt;
    cr.setup[1] = (unsigned char)rq;
    cr.setup[2] = (unsigned char)val;
    cr.setup[3] = (unsigned char)(val >> 8);
    cr.setup[4] = (unsigned char)idx;
    cr.setup[5] = (unsigned char)(idx >> 8);
    cr.setup[6] = (unsigned char)len;
    cr.setup[7] = (unsigned char)(len >> 8);
    cr.timeout = quick ? 2 : 50;
    if (xfer(&cr) != US_OK)
        return -1;
    return cr.actual;
}

/* --- Anschluesse ------------------------------------------------------ */

#define ROOT(pi)    ((pi) < NROOT)
#define RPORT(pi)   ((pi) - bs[pt[pi].bus].p0)
#define HUBOF(pi)   (((pi) - NROOT) / NHP)
#define HPORT(pi)   (((pi) - NROOT) % NHP)

/* Zustand -> UP_*, FFFFh = nicht zu erfahren (Controller belegt) */
static unsigned pstat(unsigned pi)
{
    unsigned b, h, s, w, c, r;
    unsigned char __far *d = D(O_HST);

    if (ROOT(pi)) {
        b = pt[pi].bus;
        hc_c.fn = HC_PORT;
        hc_c.hc = bs[b].hc;
        hc_c.port = (unsigned char)RPORT(pi);
        hc_c.arg = PO_GET;
        return IDC(&bs[b].ent, &hc_c);
    }
    h = HUBOF(pi);
    s = hubs[h].dev;
    if (ctrl(s, 0xA3, 0, 0, HPORT(pi) + 1, 4, O_HST) < 4)
        return 0xFFFF;
    w = d[0] | (d[1] << 8);
    c = d[2] | (d[3] << 8);
    r = 0;
    if (w & 1)
        r |= UP_CONN;
    if (w & 2)
        r |= UP_ENABLE;
    if (w & 8)
        r |= UP_OVERCUR;
    if (w & 0x10)
        r |= UP_RESET;
    if (c & 1)
        r |= UP_CHG;
    if (c & 0x10)                       /* C_PORT_RESET loeschen          */
        ctrl(s, 0x23, 1, 20, HPORT(pi) + 1, 0, O_HST);
    if (dv[s].speed == USB_SUPER) {     /* Hub nach USB 3: andere Bits    */
        r |= UP_SUPER;
        if (c & 0x08)                   /* C_PORT_OVER_CURRENT            */
            ctrl(s, 0x23, 1, 19, HPORT(pi) + 1, 0, O_HST);
        if (c & 0x20)                   /* C_BH_PORT_RESET                */
            ctrl(s, 0x23, 1, 29, HPORT(pi) + 1, 0, O_HST);
        if (c & 0x40)                   /* C_PORT_LINK_STATE              */
            ctrl(s, 0x23, 1, 25, HPORT(pi) + 1, 0, O_HST);
        if (c & 0x80)                   /* C_PORT_CONFIG_ERROR            */
            ctrl(s, 0x23, 1, 26, HPORT(pi) + 1, 0, O_HST);
        return r;
    }
    if (w & 0x200)
        r |= UP_LOW;
    if (w & 0x400)
        r |= UP_HIGH;
    /* Auch diese Merker loeschen: bleibt einer stehen, meldet sich der Hub
       bei jeder Abfrage (Dauerlast im Leerlauf, 24.12.2026) */
    if (c & 0x02)                       /* C_PORT_ENABLE                  */
        ctrl(s, 0x23, 1, 17, HPORT(pi) + 1, 0, O_HST);
    if (c & 0x04)                       /* C_PORT_SUSPEND                 */
        ctrl(s, 0x23, 1, 18, HPORT(pi) + 1, 0, O_HST);
    if (c & 0x08)                       /* C_PORT_OVER_CURRENT            */
        ctrl(s, 0x23, 1, 19, HPORT(pi) + 1, 0, O_HST);
    return r;
}

static void pop(unsigned pi, unsigned op)
{
    unsigned b, s, p;
    if (ROOT(pi)) {
        b = pt[pi].bus;
        hc_c.fn = HC_PORT;
        hc_c.hc = bs[b].hc;
        hc_c.port = (unsigned char)RPORT(pi);
        hc_c.arg = op;
        IDC(&bs[b].ent, &hc_c);
        return;
    }
    s = hubs[HUBOF(pi)].dev;
    p = HPORT(pi) + 1;
    if (op == PO_RESET)
        ctrl(s, 0x23, 3, 4, p, 0, O_HST);       /* SET_FEATURE PORT_RESET  */
    else if (op == PO_DISABLE && dv[s].speed != USB_SUPER)
        ctrl(s, 0x23, 1, 1, p, 0, O_HST);       /* CLEAR PORT_ENABLE       */
    else if (op == PO_CLRCHG) {
        ctrl(s, 0x23, 1, 16, p, 0, O_HST);      /* C_PORT_CONNECTION       */
        if (dv[s].speed != USB_SUPER)
            ctrl(s, 0x23, 1, 17, p, 0, O_HST);      /* C_PORT_ENABLE           */
    }
}

/* Name des Anschlusses an line anhaengen */
static char *pname(char *p, unsigned pi)
{
    unsigned s;
    if (ROOT(pi)) {
        p = scat(p, "Bus ");
        p = udec(p, pt[pi].bus + 1);
        p = scat(p, ", Anschlu\xE1 ");
        return udec(p, RPORT(pi) + 1);
    }
    s = hubs[HUBOF(pi)].dev;
    p = pname(p, dv[s].pi);
    p = scat(p, ".");
    return udec(p, HPORT(pi) + 1);
}

/* --- Geraete ---------------------------------------------------------- */

/* Aufruf an einen Host-Treiber, der die Adressen selbst vergibt (HCS_OPEN).
   HC_OPEN: Adresse nach dv[s].addr -> 0 = ging nicht */
static unsigned hc_dev(unsigned s, unsigned fn, unsigned n, unsigned ttt)
{
    struct dev *d = &dv[s];
    unsigned k, b = d->bus;

    op_c.fn = fn;
    op_c.hc = bs[b].hc;
    op_c.arg = d->addr;
    op_c.p = &hd;
    hd.version = USB_DDI_VER;
    hd.size = sizeof(hd);
    hd.addr = d->addr;
    hd.speed = d->speed;
    hd.hub = d->hub ? dv[d->hub].addr : 0;
    hd.tt_hub = (unsigned char)tt_of(s);
    hd.tt_port = tt_p;
    hd.mps0 = d->mps0;
    hd.nports = (unsigned char)n;
    hd.ttt = (unsigned char)ttt;
    hd.route = 0;
    for (k = s; dv[k].hub; k = dv[k].hub)
        hd.route = hd.route << 4 | (dv[k].port < 15 ? dv[k].port + 1 : 15);
    hd.root = (unsigned char)RPORT(dv[k].pi);
    k = IDC(&bs[b].ent, &op_c);
    if (fn == HC_OPEN)
        d->addr = (unsigned char)k;
    return k;
}

static void fill_info(unsigned s, unsigned i)
{
    struct dev *d = &dv[s];
    struct ifc *f = &d->ifc[i];
    unsigned k;
    unsigned char *z = (unsigned char *)&di;
    for (k = 0; k < sizeof(di); k++)
        z[k] = 0;
    di.version = USB_DDI_VER;
    di.size = sizeof(di);
    di.dev = hdl(s);
    di.bus = d->bus;
    di.addr = d->addr;
    di.speed = d->speed;
    di.hub = d->hub;
    di.port = d->port;
    di.iface = f->num;
    di.cls = f->cls;
    di.sub = f->sub;
    di.proto = f->proto;
    di.nep = f->nep;
    for (k = 0; k < f->nep; k++) {
        di.ep[k].addr = f->ep[k].addr;
        di.ep[k].attr = f->ep[k].attr;
        di.ep[k].mps = f->ep[k].mps;
        di.ep[k].interval = f->ep[k].interval;
    }
    di.vid = d->vid;
    di.pid = d->pid;
    di.rel = d->rel;
    di.cfg = d->cfg;
    di.level = d->level;
}

static int cl_match(unsigned c, struct ifc *f, struct dev *d)
{
    struct usb_clreg *r = &cls[c].r;
    return cls[c].used &&
           (r->cls == 0xFF || r->cls == f->cls) && (r->sub == 0xFF || r->sub == f->sub) &&
           (r->proto == 0xFF || r->proto == f->proto) &&
           (r->vid == 0xFFFF || r->vid == d->vid) && (r->pid == 0xFFFF || r->pid == d->pid);
}

/* freie Schnittstellen von s den Klassentreibern anbieten */
static void offer(unsigned s)
{
    unsigned i, c;
    struct dev *d = &dv[s];
    for (i = 0; i < d->nif && dv[s].used; i++) {
        if (d->ifc[i].owner != 0xFF || d->ifc[i].cls == 9)
            continue;
        for (c = 0; c < NCL; c++) {
            if (!cl_match(c, &d->ifc[i], d))
                continue;
            fill_info(s, i);
            cl_c.fn = CL_ATTACH;
            cl_c.arg = i;
            cl_c.p = &di;
            if (IDC(&cls[c].r.ent, &cl_c) == 0) {
                d->ifc[i].owner = (unsigned char)c;
                break;
            }
        }
    }
}

static void detach(unsigned s)
{
    struct dev *d = &dv[s];
    unsigned i, h, k;

    for (i = 1; i < NDEV; i++)          /* zuerst alles hinter einem Hub   */
        if (dv[i].used && dv[i].hub == s)
            detach(i);
    if (d->hubix != 0xFF) {
        h = d->hubix;
        hubs[h].dev = 0;
        for (k = 0; k < NHP; k++) {
            pt[NROOT + h * NHP + k].st = P_EMPTY;
            pt[NROOT + h * NHP + k].dev = 0;
        }
    }
    for (i = 0; i < NINTR; i++)         /* Dauerauftraege beenden          */
        if (irs[i].r && irs[i].dev == s)
            cancel(irs[i].r);
    for (i = 0; i < d->nif; i++)
        if (d->ifc[i].owner != 0xFF) {
            k = d->ifc[i].owner;
            d->ifc[i].owner = 0xFF;
            cl_c.fn = CL_DETACH;
            cl_c.arg = hdl(s);
            cl_c.p = 0;
            IDC(&cls[k].r.ent, &cl_c);
        }
    if (d->addr) {
        if (bs[d->bus].own)
            hc_dev(s, HC_CLOSE, 0, 0);
        else
            bs[d->bus].amap[d->addr >> 3] &= (unsigned char)~(1 << (d->addr & 7));
    }
    d->used = 0;
    d->gen++;
    if (d->pi < NPORT && pt[d->pi].dev == s)
        pt[d->pi].dev = 0;
}

static unsigned hub_done(void __far *p)
{
    struct usb_req __far *r = p;
    if (r->user < NHUB)
        hubs[r->user].chg = 1;
    return 0;
}

/* Hub einrichten: Anschluesse einschalten, Wechselbits abonnieren */
static void hub_setup(unsigned s)
{
    unsigned char __far *b = D(O_DESC);
    struct dev *d = &dv[s];
    unsigned h, n, k, i, ep = 0, mps = 0, iv = 0, ss = d->speed == USB_SUPER;

    for (h = 0; h < NHUB && hubs[h].dev; h++)
        ;
    line[0] = 0;
    if (h == NHUB)
        scat(line, "  USB: zu viele Hubs\n");
    else if (d->level >= 5)
        scat(line, "  USB: Hubs zu tief geschachtelt\n");
    if (line[0]) {
        say();
        return;
    }
    if (ctrl(s, 0xA0, 6, ss ? 0x2A00 : 0x2900, 0, 8, O_DESC) < 7)
        return;
    n = b[2];
    if (n > NHP)
        n = NHP;
    k = b[5];                           /* Einschaltzeit / 2 ms            */
    if (bs[d->bus].own && hc_dev(s, HC_HUB, n, (b[3] >> 5) & 3))
        return;
    if (ss && ctrl(s, 0x20, 12, d->level - 1, 0, 0, O_HST) < 0)
        return;                         /* SET_HUB_DEPTH                   */
    for (i = 0; i < d->nif; i++)
        if (d->ifc[i].cls == 9 && d->ifc[i].nep) {
            ep = d->ifc[i].ep[0].addr;
            mps = d->ifc[i].ep[0].mps;
            iv = d->ifc[i].ep[0].interval;
            d->ifc[i].owner = 0xFE;     /* gehoert USBD                    */
        }
    for (i = 1; i <= n; i++)
        ctrl(s, 0x23, 3, 8, i, 0, O_HST);   /* PORT_POWER                  */
    bwait((k * 2) / 10 + 2);
    d->hubix = (unsigned char)h;
    hubs[h].dev = (unsigned char)s;
    hubs[h].np = (unsigned char)n;
    hubs[h].chg = 1;
    hubs[h].rp = 0;
    hubs[h].last = ticks();
    for (i = 0; i < NHP; i++) {
        pt[NROOT + h * NHP + i].st = P_EMPTY;
        pt[NROOT + h * NHP + i].dev = 0;
        pt[NROOT + h * NHP + i].tries = 0;
    }
    if (ep && mps) {
        struct usb_req *r = &hubs[h].ir;
        unsigned char *z = (unsigned char *)r;
        for (i = 0; i < sizeof(*r); i++)
            z[i] = 0;
        r->version = USB_DDI_VER;
        r->size = sizeof(*r);
        r->dev = hdl(s);
        r->type = UT_INTR;
        r->ep = (unsigned char)ep;
        r->flags = UF_SHORTOK;
        r->len = (n + 8) >> 3;
        if (r->len > mps)
            r->len = mps;
        r->buf = dphys + O_HUBI + h * 16;
        r->interval = d->speed >= USB_HIGH ? 8 : (iv ? iv : 255);
        r->done.ip = self_hub.ip;
        r->done.cs = self_hub.cs;
        r->done.ds = self_hub.ds;
        r->user = h;
        xfer(r);
    }
    {
        char *p = scat(line, "  USB-Hub mit ");
        p = udec(p, n);
        p = scat(p, " Anschl\x81ssen an ");
        p = pname(p, d->pi);
        scat(p, "\n");
        say();
    }
}

static const char *cls_name(unsigned c, unsigned pr)
{
    if (c == 8)
        return "Massenspeicher";
    if (c == 9)
        return "Hub";
    if (c == 3)
        return pr == 1 ? "Tastatur" : pr == 2 ? "Maus\0" : "Eingabeger\x84t";
    if (c == 1)
        return "Audio";
    if (c == 7)
        return "Drucker";
    return 0;
}

/* Hat eine Schnittstelle mehrere Fassungen, 0 ausdruecklich waehlen: in
   einer VM hat der Wirt ein UAS-Laufwerk vielleicht schon auf 1 gestellt,
   und SET_CONFIGURATION mit derselben Nummer kommt dort nicht an. Ein
   Geraet, das ablehnt, steht schon auf 0 */
static void set_alt0(unsigned s)
{
    unsigned i;
    for (i = 0; i < dv[s].nif; i++)
        if (dv[s].alts >> i & 1)
            ctrl(s, 0x01, 11, 0, dv[s].ifc[i].num, 0, O_DESC);
}

/* Geraet an pi (Reset ist durch, Anschluss an) anmelden -> Platz, 0 */
static unsigned enum_dev(unsigned pi, unsigned speed, unsigned parent, unsigned port)
{
    unsigned char __far *b = D(O_DESC);
    unsigned s, a, bus, tot, i, k, w, ni = 0, alts = 0;
    struct dev *d;
    struct ifc *f = 0;
    char *p;
    const char *cn;

    bus = ROOT(pi) ? pt[pi].bus : dv[parent].bus;
    for (s = 1; s < NDEV && dv[s].used; s++)
        ;
    for (a = 1; a < 128 && (bs[bus].amap[a >> 3] & (1 << (a & 7))); a++)
        ;
    if (bs[bus].own)
        a = 1;                          /* bekommt es von HC_OPEN          */
    if (s == NDEV || a == 128) {
        scat(line, "  USB: zu viele Ger\x84te\n");
        say();
        return 0;
    }
    d = &dv[s];
    {
        unsigned char *z = (unsigned char *)d + 2;  /* used/gen bleiben  */
        for (k = 2; k < sizeof(*d); k++)
            *z++ = 0;
    }
    d->used = 1;
    d->bus = (unsigned char)bus;
    d->speed = (unsigned char)speed;
    d->hub = (unsigned char)parent;
    d->port = (unsigned char)port;
    d->level = (unsigned char)(parent ? dv[parent].level + 1 : 1);
    d->pi = (unsigned char)pi;
    d->hubix = 0xFF;
    d->mps0 = speed == USB_SUPER ? 512 : speed == USB_HIGH ? 64 : 8;
    for (i = 0; i < NIF; i++)
        d->ifc[i].owner = 0xFF;
    if (bs[bus].own) {                  /* Adresse vom Controller          */
        if (!hc_dev(s, HC_OPEN, 0, 0))
            goto bad;
        bwait(2);
    }
    if (ctrl(s, 0x80, 6, 0x0100, 0, 8, O_DESC) < 8)
        goto bad;
    w = b[7];                           /* USB 3 nennt den Zweierlogarithmus */
    if (speed != USB_SUPER && (w == 8 || w == 16 || w == 32 || w == 64))
        d->mps0 = w;
    if (!bs[bus].own) {
        if (ctrl(s, 0x00, 5, a, 0, 0, O_DESC) < 0)
            goto bad;
        bwait(2);                       /* 2 ms Erholung (USB 9.2.6.3)     */
        d->addr = (unsigned char)a;
        bs[bus].amap[a >> 3] |= (unsigned char)(1 << (a & 7));
    }
    if (ctrl(s, 0x80, 6, 0x0100, 0, 18, O_DESC) < 18)
        goto bad;
    d->dcls = b[4];
    d->vid = b[8] | (b[9] << 8);
    d->pid = b[10] | (b[11] << 8);
    d->rel = b[12] | (b[13] << 8);
    if (ctrl(s, 0x80, 6, 0x0200, 0, 9, O_DESC) < 9)
        goto bad;
    tot = b[2] | (b[3] << 8);
    if (tot > DESCSZ)
        tot = DESCSZ;
    if ((int)(tot = ctrl(s, 0x80, 6, 0x0200, 0, tot, O_DESC)) < 9)
        goto bad;
    d->cfg = b[5];
    for (i = 0; i + 2 <= tot && b[i] >= 2; i += b[i]) {
        if (b[i + 1] == 4) {            /* Schnittstelle (nur Alternative 0) */
            f = 0;
            if (b[i + 3] && ni && d->ifc[ni - 1].num == b[i + 2])
                alts |= 1U << (ni - 1);
            if (b[i + 3] || ni >= NIF)
                continue;
            f = &d->ifc[ni++];
            f->num = b[i + 2];
            f->cls = b[i + 5];
            f->sub = b[i + 6];
            f->proto = b[i + 7];
            f->owner = 0xFF;
        } else if (b[i + 1] == 5 && f && f->nep < USB_NEP) {
            k = f->nep++;
            f->ep[k].addr = b[i + 2];
            f->ep[k].attr = b[i + 3] & 3;
            f->ep[k].mps = (b[i + 4] | (b[i + 5] << 8)) & 0x7FF;
            f->ep[k].interval = b[i + 6];
        } else if (b[i + 1] == 0x30 && b[i] >= 6 && f && f->nep)
            f->burst[f->nep - 1] = b[i + 2] & 15;   /* zum Endpunkt davor  */
    }
    d->nif = (unsigned char)ni;
    if (ctrl(s, 0x00, 9, d->cfg, 0, 0, O_DESC) < 0)
        goto bad;
    d->alts = (unsigned char)alts;
    set_alt0(s);
    pt[pi].dev = (unsigned char)s;
    p = scat(line, "  USB: ");
    p = hex(p, d->vid, 4);
    p = scat(p, ":");
    p = hex(p, d->pid, 4);
    cn = cls_name(d->dcls, 0);
    for (i = 0; !cn && i < ni; i++)
        cn = cls_name(d->ifc[i].cls, d->ifc[i].proto);
    p = scat(p, " ");
    if (cn)
        p = scat(p, cn);
    else {
        p = scat(p, "Klasse ");
        p = hex(p, ni ? d->ifc[0].cls : d->dcls, 2);
        p = scat(p, "h");
    }
    p = scat(p, speed == USB_SUPER ? " (5000" : speed == USB_HIGH ? " (480" : speed == USB_LOW ? " (1,5" : " (12");
    p = scat(p, " Mbit/s) an ");
    p = pname(p, pi);
    scat(p, "\n");
    say();
    if (d->dcls == 9 || (ni && d->ifc[0].cls == 9))
        hub_setup(s);
    offer(s);
    return dv[s].used ? s : 0;
bad:
    if (d->addr && bs[bus].own)
        hc_dev(s, HC_CLOSE, 0, 0);
    else if (d->addr)
        bs[bus].amap[d->addr >> 3] &= (unsigned char)~(1 << (d->addr & 7));
    d->used = 0;
    d->gen++;
    return 0;
}

static unsigned speed_of(unsigned st)
{
    return st & UP_SUPER ? USB_SUPER : st & UP_HIGH ? USB_HIGH : st & UP_LOW ? USB_LOW : USB_FULL;
}

/* Anschluss einen Schritt weiter. -> 1, wenn er noch in Bewegung ist */
static int step(unsigned pi)
{
    struct prt *q = &pt[pi];
    unsigned st = pstat(pi), sp, now = ticks();
    char *p;

    if (st == 0xFFFF)
        return 0;
    switch (q->st) {
    case P_EMPTY:
        if (st & UP_CHG)
            pop(pi, PO_CLRCHG);
        if (!(st & UP_CONN)) {
            q->tries = 0;
            return 0;
        }
        q->st = P_DEB;
        q->t = now;
        return 1;
    case P_DEB:
        if (st & UP_CHG)
            pop(pi, PO_CLRCHG);
        if (!(st & UP_CONN)) {
            q->st = P_EMPTY;
            return 0;
        }
        if ((unsigned)(now - q->t) < 10)        /* 100 ms (USB 7.1.7.3)  */
            return 1;
        pop(pi, PO_RESET);
        q->st = P_RST;
        q->t = now;
        return 1;
    case P_RST:
        if (st & UP_RESET) {
            if ((unsigned)(now - q->t) > 50)
                goto fail;
            return 1;
        }
        if ((unsigned)(now - q->t) < 2)         /* Erholung 10 ms          */
            return 1;
        if (!(st & UP_CONN) || (st & UP_OTHER)) {
            q->st = P_EMPTY;            /* weg bzw. an den Begleiter       */
            return 0;
        }
        if (!(st & UP_ENABLE))
            goto fail;
        if (st & UP_CHG)
            pop(pi, PO_CLRCHG);
        sp = speed_of(st);
        if (enum_dev(pi, sp, ROOT(pi) ? 0 : hubs[HUBOF(pi)].dev, ROOT(pi) ? RPORT(pi) : HPORT(pi))) {
            q->st = P_DEV;
            q->tries = 0;
            return 0;
        }
    fail:
        pop(pi, PO_DISABLE);
        if (++q->tries < 3) {
            q->st = P_EMPTY;            /* nochmal von vorn                */
            return 1;
        }
        q->st = P_FAIL;
        p = scat(line, "  USB: Ger\x84t meldet sich nicht an, ");
        p = pname(p, pi);
        scat(p, "\n");
        say();
        return 0;
    default:                            /* P_DEV, P_FAIL, P_OFF            */
        if ((st & UP_CONN) && !(st & UP_CHG))
            return 0;
        if (q->dev)
            detach(q->dev);
        if (q->st == P_DEV) {
            p = scat(line, "  USB: abgezogen, ");
            p = pname(p, pi);
            scat(p, "\n");
            say();
        }
        q->dev = 0;
        q->st = P_EMPTY;
        q->tries = 0;
        if (st & UP_CHG)
            pop(pi, PO_CLRCHG);
        return (st & UP_CONN) != 0;
    }
}

/* alle Anschluesse einen Schritt; all = 1: auch Hubs ohne Wechselbit.
   -> Zahl der Anschluesse in Bewegung */
static unsigned scan(int all)
{
    unsigned b, k, h, n = 0, mv, pi;

    for (b = 0; b < NBUS; b++) {
        if (!bs[b].used || bs[b].active)
            continue;
        for (k = 0; k < bs[b].np; k++)
            n += step(bs[b].p0 + k);
    }
    for (h = 0; h < NHUB; h++) {
        if (!hubs[h].dev || bs[dv[hubs[h].dev].bus].active)
            continue;
        mv = 0;
        for (k = 0; k < hubs[h].np; k++) {
            pi = NROOT + h * NHP + k;
            if (pt[pi].st == P_DEB || pt[pi].st == P_RST)
                mv = 1;
        }
        if (!all && !mv && !hubs[h].chg) {
            /* Nichts gemeldet: trotzdem nachsehen, jeden Anschluss etwa alle
               2 s, aber je Durchgang nur einen und mit kurzer Frist - solange
               steht das ganze System. In VMware Fusion antwortet der Hub gut
               2 s nach dem Anmelden eine Weile nicht; mit allen Anschluessen
               am Stueck und 0,5 s Frist stand die Tastatur kurz nach dem
               Start 0,5 bis 2,5 s (01.01.2027) */
            if (!hubs[h].np || (unsigned)(ticks() - hubs[h].last) < 200 / hubs[h].np)
                continue;
            hubs[h].last = ticks();
            if (hubs[h].rp >= hubs[h].np)
                hubs[h].rp = 0;
            quick = 1;
            n += step(NROOT + h * NHP + hubs[h].rp++);
            quick = 0;
            continue;
        }
        hubs[h].chg = 0;
        hubs[h].last = ticks();
        for (k = 0; k < hubs[h].np && hubs[h].dev; k++)
            n += step(NROOT + h * NHP + k);
    }
    return n;
}

/* aus einer Aufgabe: laufen lassen, bis alles steht (hoechstens 3 s) */
static unsigned scan_wait(void)
{
    unsigned t0 = ticks(), n = 0;
    if (busy)
        return 0;
    busy = 1;
    while (scan(1) && (unsigned)(ticks() - t0) < 300) {
        n++;
        delay(1);
    }
    busy = 0;
    return n;
}

/* Haengt ein Geraet: Anschluss zuruecksetzen, Adresse und Konfiguration
   wie vorher, die Kennung bleibt. Nur aus einer Aufgabe, nicht fuer Hubs.
   Ist es danach nicht dasselbe, wird es abgemeldet und neu gesucht */
static unsigned port_reset(unsigned s, unsigned fl)
{
    struct dev *d = &dv[s];
    unsigned char __far *b = D(O_DESC);
    unsigned pi = d->pi, a = d->addr, st, t0, sp;
    char *p;

    if (busy || d->hubix != 0xFF)
        return 1;
    busy = 1;                           /* Nachlauf fasst nichts an       */
    p = scat(line, "  USB: Ger\x84t antwortet nicht, Reset an ");
    p = pname(p, pi);
    scat(p, "\n");
    if (!(fl & 1))                      /* URF_QUIET                      */
        say();
    pop(pi, PO_RESET);
    t0 = ticks();
    do {
        delay(2);
        st = pstat(pi);
    } while ((st == 0xFFFF || (st & UP_RESET)) && (unsigned)(ticks() - t0) < 50);
    delay(2);                           /* Erholung 10 ms                 */
    sp = speed_of(st);
    if (st == 0xFFFF || (st & (UP_CONN | UP_ENABLE | UP_RESET | UP_OTHER)) != (UP_CONN | UP_ENABLE) ||
        sp != d->speed)
        goto gone;
    if (st & UP_CHG)
        pop(pi, PO_CLRCHG);
    if (bs[d->bus].own) {               /* neue Adresse vom Controller     */
        hc_dev(s, HC_CLOSE, 0, 0);
        if (!hc_dev(s, HC_OPEN, 0, 0))
            goto gone;
    } else {
        d->addr = 0;
        st = ctrl(s, 0x00, 5, a, 0, 0, O_DESC);
        d->addr = (unsigned char)a;
        if ((int)st < 0)
            goto gone;
    }
    delay(2);
    if (ctrl(s, 0x80, 6, 0x0100, 0, 18, O_DESC) < 18 ||
        (b[8] | (b[9] << 8)) != d->vid || (b[10] | (b[11] << 8)) != d->pid ||
        (b[12] | (b[13] << 8)) != d->rel || ctrl(s, 0x00, 9, d->cfg, 0, 0, O_DESC) < 0)
        goto gone;
    /* VMware Fusion richtet das Geraet beim Wirt nur neu ein, wenn sich die
       Nummer der Konfiguration aendert - also ueber 0. Ohne das blieb die
       Bruecke 2109:0715 nach dem Reset stumm, auch mit SET_INTERFACE 0 */
    if ((fl & 2) && d->alts) {          /* URF_ALT                        */
        ctrl(s, 0x00, 9, 0, 0, 0, O_DESC);
        if (ctrl(s, 0x00, 9, d->cfg, 0, 0, O_DESC) < 0)
            goto gone;
        set_alt0(s);
    }
    busy = 0;
    return 0;
gone:
    if (dv[s].used)
        detach(s);
    pop(pi, PO_DISABLE);
    pt[pi].st = P_EMPTY;
    pt[pi].dev = 0;
    pt[pi].tries = 0;
    busy = 0;
    scan_wait();
    return 1;
}

/* Nachlauf (DH_POLL, jeder Takt, darf nicht schlafen) */
static unsigned poll(void __far *p)
{
    unsigned b, k, now = ticks(), mv = 0;
    (void)p;
    for (b = 0; b < NBUS; b++)          /* Host-Treiber ohne IRQ          */
        if (bs[b].used && !bs[b].irq) {
            pc_c.fn = HC_POLL;
            pc_c.hc = bs[b].hc;
            IDC(&bs[b].ent, &pc_c);
        }
    if (busy)
        return 0;
    for (k = 0; k < NPORT; k++)
        if (pt[k].st == P_DEB || pt[k].st == P_RST)
            mv = 1;
    for (k = 0; k < NHUB; k++)
        if (hubs[k].dev && hubs[k].chg)
            mv = 1;
    if (!mv && (int)(now - next_scan) < 0)
        return 0;
    next_scan = now + 25;               /* Root-Hubs alle 250 ms           */
    busy = 1;
    nosleep = 1;
    scan(0);
    nosleep = 0;
    busy = 0;
    return 0;
}

/* --- IDC-Einsprung ---------------------------------------------------- */

static unsigned idc(void __far *p)
{
    struct usb_call __far *c = p;
    unsigned i, s, r = 0;

    switch (c->fn) {
    case UD_HCREG: {
        struct usb_hcreg __far *h = c->p;
        if (h->version != USB_DDI_VER || h->size < sizeof(struct usb_hcreg))
            return 0xFFFF;
        for (i = 0; i < NBUS && bs[i].used; i++)
            ;
        if (i == NBUS)
            return 0xFFFF;
        bs[i].ent.ip = h->ent.ip;
        bs[i].ent.cs = h->ent.cs;
        bs[i].ent.ds = h->ent.ds;
        bs[i].hc = h->hc;
        bs[i].p0 = i ? bs[i - 1].p0 + bs[i - 1].np : 0;
        bs[i].np = h->nports > NROOT - bs[i].p0 ? NROOT - bs[i].p0 : h->nports;
        for (s = 0; s < bs[i].np; s++)
            pt[bs[i].p0 + s].bus = (unsigned char)i;
        bs[i].kind = h->kind;
        bs[i].own = (h->speeds & HCS_OPEN) != 0;
        bs[i].irq = h->irq;
        bs[i].io = h->io;
        bs[i].pci = h->pci;
        bs[i].active = 0;
        for (s = 0; s < 16; s++)
            bs[i].amap[s] = 0;
        bs[i].amap[0] = 1;              /* Adresse 0 nie vergeben          */
        bs[i].used = 1;
        in_init = 1;
        scan_wait();
        in_init = 0;
        return i;
    }
    case UD_HCRESET:
        i = c->arg;
        if (i >= NBUS || !bs[i].used)
            return 1;
        for (s = 1; s < NDEV; s++)
            if (dv[s].used && dv[s].bus == i && !dv[s].hub)
                detach(s);
        for (s = 0; s < bs[i].np; s++) {
            pt[bs[i].p0 + s].st = P_EMPTY;
            pt[bs[i].p0 + s].dev = 0;
        }
        bs[i].active = 0;
        return 0;
    case UD_CLREG: {
        struct usb_clreg __far *g = c->p;
        unsigned k;
        if (g->version != USB_DDI_VER || g->size < sizeof(struct usb_clreg))
            return 1;
        for (i = 0; i < NCL && cls[i].used; i++)
            ;
        if (i == NCL)
            return 1;
        {
            unsigned char *z = (unsigned char *)&cls[i].r;
            const unsigned char __far *y = (const unsigned char __far *)g;
            for (k = 0; k < sizeof(struct usb_clreg); k++)
                z[k] = y[k];
        }
        cls[i].used = 1;
        in_init = 1;
        busy++;                         /* Nachlauf haelt still            */
        for (s = 1; s < NDEV; s++)
            if (dv[s].used)
                offer(s);
        busy--;
        in_init = 0;
        return 0;
    }
    case UD_XFER:
        return xfer(c->p);
    case UD_CANCEL:
        return cancel(c->p);
    case UD_SCAN:
        return scan_wait();
    case UD_PORTOFF:
        s = slot_of(c->arg);
        if (!s)
            return 1;
        i = dv[s].pi;
        detach(s);
        pop(i, PO_DISABLE);
        pt[i].st = P_OFF;
        pt[i].dev = 0;
        return 0;
    case UD_RESET:
        s = slot_of(c->arg);
        return s ? port_reset(s, (unsigned)(unsigned long)c->p) : 1;
    case UD_RELEASE:
        s = slot_of(c->arg);
        if (!s)
            return 1;
        for (i = 0; i < dv[s].nif; i++)
            if (dv[s].ifc[i].owner < NCL)
                dv[s].ifc[i].owner = 0xFF;
        return 0;
    case UD_INFO:
        s = slot_of(c->arg);
        if (!s)
            return 1;
        fill_info(s, 0);
        {
            unsigned char __far *z = (unsigned char __far *)c->p;
            unsigned char *y = (unsigned char *)&di;
            for (i = 0; i < sizeof(di); i++)
                z[i] = y[i];
        }
        return 0;
    }
    return r ? r : 0xFFFF;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    static char nm[] = USBD_IDC;
    unsigned i;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    dsel = devhlp(DH_DMABUF, 0, 0x1000, (unsigned)&dphys);
    if (!dsel) {
        dputs("  USBD.SYS: kein Speicher\n");
        return;
    }
    for (i = 0; i < NDEV; i++)
        dv[i].hubix = 0xFF;
    idc_self(&self_hub, 1, hub_done);
    if (devhlp(DH_IDCREG, 0, (unsigned)nm, fent(0, idc))) {
        dputs("  USBD.SYS: schon geladen\n");
        return;
    }
    devhlp(DH_POLL, 0, fent(2, poll), 1);
    dputs("  USB-Kern (USBD.SYS, USB-DDI 1.1)\n");
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

/* Geraeteliste fuer Programme (DEVMGR): liest nur, wartet nicht */
static void ioctl(struct drv_ioc __far *o)
{
    struct usb_item __far *u = MK_FP(o->sel, o->off);
    unsigned s, i, n, any;

    o->status = DRV_ERR_CMD;
    if (o->fn != UQ_LIST || o->len < sizeof(*u))
        return;
    o->status = DRV_ERR_NOTREADY;
    n = u->index;
    for (s = 1; s < NDEV; s++) {
        if (!dv[s].used)
            continue;
        for (i = any = 0; i < dv[s].nif && i < NIF; i++)
            any |= dv[s].ifc[i].owner != 0xFF;
        for (i = 0; i < dv[s].nif && i < NIF; i++)
            if ((!any || dv[s].ifc[i].owner != 0xFF) && !n--) {
                struct ifc *f = &dv[s].ifc[i];
                u->vid = dv[s].vid;
                u->pid = dv[s].pid;
                u->cls = f->cls;
                u->sub = f->sub;
                u->proto = f->proto;
                u->owned = f->owner != 0xFF;
                o->len = sizeof(*u);
                o->status = DRV_OK;
                return;
            }
    }
}

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_OTHER, DRVB_USB, DRVF_IOCTL, "USB-Kern", 0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
