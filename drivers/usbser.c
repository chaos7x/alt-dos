/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * USBSER.SYS - USB-seriell-Adapter mit FTDI-Chip (FT232, FT2232, FT4232,
 * FT-X) - AT-DOS 6.7, braucht einen 386, Klassentreiber der USB-DDI 1.0,
 * erster Treiber der Seriell-DDI (include/comddi.h)
 *
 * CONFIG.SYS:  DEVICE=USBD.SYS, ein Host-Treiber (UHCI.SYS ...), dann
 *              DEVICE=USBSER.SYS
 *
 * Jeder Anschluss wird beim Stecken COM5, COM6 ... (bis 4) und
 * verschwindet beim Abziehen wieder. Einstellen mit MODE COM5:9600,N,8,1.
 *
 * Empfang: Dauerauftrag (UT_INTR, jeder Rahmen) am Massen-Endpunkt - auf
 * der Leitung ist das dasselbe, und der Controller sammelt im Hintergrund
 * ein, ohne dass jemand liest. Jedes Paket beginnt mit zwei Zustandsbytes
 * (MSR, LSR), der Rest kommt in einen Ring von 2 KB; laeuft er ueber,
 * geht der Rest verloren und LSR meldet Bit 1. Senden: Massenauftrag je
 * CM_WRITE, der Treiber schlaeft solange.
 *
 * Die Herstellerbefehle (RESET, MODEM_CTRL, SET_BAUD, SET_DATA) und der
 * Teiler (3 MHz in Achteln) folgen den FTDI-Anwendungshinweisen AN232B-05
 * und dem, was der Linux-Treiber ftdi_sio (GPL-2.0-or-later) tut; eigener
 * Code. 7 oder 8 Datenbits, ab 184 Baud - mehr kann der Chip nicht.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"
#include "../include/comddi.h"

#define NUNIT       4
#define PMAX        512                 /* groesstes Paket (High-Speed)    */
#define O_RX(u)     ((u) * 1024)
#define O_TX(u)     ((u) * 1024 + PMAX)
#define RING        2048                /* Zweierpotenz                    */
#define O_RING(u)   (NUNIT * 1024 + (u) * RING)
#define MEMSZ       (NUNIT * (1024 + RING))

struct unit {
    unsigned short dev;                 /* Kennung von USBD, 0 = leer      */
    unsigned char  eout, idx;           /* idx: Anschluss im Chip (0, 1..) */
    unsigned char  lcr, msr, lsr, over;
    unsigned short port;                /* von DH_COMREG                   */
    unsigned long  baud;
    volatile unsigned head, tail;       /* Ring: head schreibt der IRQ     */
    struct usb_req ir;
};
static struct unit un[NUNIT];

static struct idc_ent usbd, self_rep;
static struct usb_call uc, uca;         /* Aufgabe, Anmelden (Nachlauf)    */
static struct usb_req q, qa;
static struct usb_clreg cr;
static struct com_reg reg;
static unsigned com_ent;
static unsigned msel;
static unsigned long mphys;
static unsigned char busy, booting;     /* busy: q/uc von einer schlafenden
                                           Aufgabe belegt                  */
static char line[80];

#define M(o)    ((unsigned char __far *)MK_FP(msel, (o)))

static void say(void)
{
    unsigned n;
    if (booting) {
        dputs(line);
        return;
    }
    for (n = 0; line[n]; n++)
        ;
    devhlp(DH_KLOG, 0, (unsigned)line, n);
}

static unsigned ud(struct usb_call *c, unsigned fn, void __far *p)
{
    c->fn = fn;
    c->arg = 0;
    c->p = p;
    return IDC(&usbd, c);
}

static void clr(void *p, unsigned n)
{
    unsigned char *z = p;
    while (n--)
        *z++ = 0;
}

/* Herstellerbefehl ohne Daten; at = 1: beim Anmelden, nicht schlafen */
static unsigned ctl(struct unit *u, unsigned rq, unsigned val, unsigned hi, int at)
{
    struct usb_req *r = at ? &qa : &q;
    clr(r, sizeof(*r));
    r->version = USB_DDI_VER;
    r->size = sizeof(*r);
    r->dev = u->dev;
    r->type = UT_CTRL;
    r->flags = at ? UF_NOSLEEP : 0;
    r->setup[0] = 0x40;                 /* Hersteller, Geraet              */
    r->setup[1] = (unsigned char)rq;
    r->setup[2] = (unsigned char)val;
    r->setup[3] = (unsigned char)(val >> 8);
    r->setup[4] = u->idx;
    r->setup[5] = (unsigned char)hi;
    if (!u->idx) {                      /* ein Anschluss: Zusatz unten     */
        r->setup[4] = (unsigned char)hi;
        r->setup[5] = 0;
    }
    return ud(at ? &uca : &uc, UD_XFER, r);
}

/* a / b, b ungleich 0 (386) */
unsigned long udiv(unsigned long a, unsigned long b);
#pragma aux udiv = \
    "shl edx,16" "mov dx,ax" "mov eax,edx" "shl ecx,16" "mov cx,bx" \
    "xor edx,edx" "div ecx" "mov edx,eax" "shr edx,16" \
    __parm [__dx __ax] [__cx __bx] __value [__dx __ax] __modify [__cx];

/* Baud, Datenformat, DTR/RTS -> CS_* */
static unsigned set(struct unit *u, unsigned long baud, unsigned lcr, unsigned mcr, int at)
{
    static const unsigned char frac[8] = { 0, 3, 2, 4, 1, 5, 6, 7 };
    unsigned long d;
    unsigned v, hi, st;

    if (!baud || baud > 3000000UL || (lcr & 3) < 2)
        return CS_BAD;
    d = udiv(24000000UL + (baud >> 1), baud);
    if (d >= 0x20000UL)                 /* Teiler hat 14 Bit + Achtel      */
        return CS_BAD;
    v = (unsigned)(d >> 3) | ((unsigned)(frac[(unsigned)d & 7] & 3) << 14);
    hi = frac[(unsigned)d & 7] >> 2;
    if (d == 8)                         /* 3 MBaud, 2 MBaud: Sonderwerte   */
        v = hi = 0;
    else if (d == 12) {
        v = 1;
        hi = 0;
    }
    st = ctl(u, 3, v, hi, at);
    if (st == US_OK) {
        /* Datenbits; Paritaet 0 keine, 1 ungerade, 2 gerade, 3 Markierung,
           4 leer; Stoppbits 0 eins, 2 zwei */
        v = (lcr & 3) + 5;
        if (lcr & 8)
            v |= ((lcr >> 4) & 3) + 1 << 8;
        if (lcr & 4)
            v |= 2 << 11;
        if (lcr & 0x40)                 /* Break                         */
            v |= 0x4000;
        st = ctl(u, 4, v, 0, at);
    }
    if (st == US_OK)
        st = ctl(u, 1, 0x0300 | (mcr & 3), 0, at);
    if (st != US_OK)
        return st == US_BUSY ? CS_BUSY : CS_GONE;
    u->baud = baud;
    u->lcr = (unsigned char)lcr;
    return CS_OK;
}

/* Paket da (aus dem Interrupt des Host-Treibers, IF aus) */
static unsigned rep(void __far *p)
{
    struct usb_req __far *r = p;
    struct unit *u;
    unsigned char __far *d, __far *b;
    unsigned i, h;

    if (r->user >= NUNIT)
        return 0;
    u = &un[r->user];
    if (!u->dev || r->status != US_OK || r->actual < 2)
        return 0;
    d = M(O_RX(r->user));
    b = M(O_RING(r->user));
    u->msr = d[0] & 0xF0;
    u->lsr = d[1];
    if (d[1] & 0x02)
        u->over = 1;
    h = u->head;
    for (i = 2; i < r->actual; i++) {
        if (h - u->tail >= RING) {
            u->over = 1;
            break;
        }
        b[h++ & (RING - 1)] = d[i];
    }
    u->head = h;
    return 0;
}

/* Seriell-DDI: Aufruf des Kernels (Aufgabe, darf schlafen) */
static unsigned com(void __far *p)
{
    struct com_io __far *c = p;
    struct unit *u;
    unsigned char __far *a, __far *b;
    unsigned n, k, t;

    if (c->unit >= NUNIT)
        return CS_GONE;
    u = &un[c->unit];
    if (!u->dev)
        return CS_GONE;
    switch (c->cmd) {
    case CM_READ:
        a = MK_FP(c->sel, c->off);
        b = M(O_RING(c->unit));
        t = u->tail;
        n = u->head - t;
        if (n > c->len)
            n = c->len;
        for (k = 0; k < n; k++)
            a[k] = b[t++ & (RING - 1)];
        u->tail = t;
        c->count = n;
        return CS_OK;
    case CM_STAT:
        c->baud = u->baud;
        c->lcr = u->lcr;
        c->msr = u->msr;
        c->lsr = (unsigned char)((u->lsr & 0x1C) | (busy ? 0 : 0x60) |
                                 (u->head != u->tail ? 1 : 0) | (u->over ? 2 : 0));
        u->over = 0;
        return CS_OK;
    case CM_SET:
        if (busy)
            return CS_BUSY;
        busy = 1;
        n = set(u, c->baud, c->lcr, c->mcr, 0);
        busy = 0;
        return n;
    case CM_WRITE:
        if (busy)
            return CS_BUSY;
        busy = 1;
        n = c->len < PMAX ? c->len : PMAX;
        a = MK_FP(c->sel, c->off);
        b = M(O_TX(c->unit));
        for (k = 0; k < n; k++)
            b[k] = a[k];
        clr(&q, sizeof(q));
        q.version = USB_DDI_VER;
        q.size = sizeof(q);
        q.dev = u->dev;
        q.type = UT_BULK;
        q.ep = u->eout;
        q.len = n;
        q.buf = mphys + O_TX(c->unit);
        q.timeout = 3000;               /* 512 Byte bei 184 Baud: 28 s     */
        k = ud(&uc, UD_XFER, &q);
        c->count = k == US_OK ? n : k == US_BUSY ? 0 : q.actual;
        busy = 0;
        return k == US_OK || c->count ? CS_OK : k == US_BUSY ? CS_BUSY : CS_GONE;
    }
    return CS_BAD;
}

static char *txt(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    *p = 0;
    return p;
}

static void meld(unsigned port, const char *s)
{
    char *p = txt(line, "  USB-seriell (FTDI): COM");
    *p++ = (char)('1' + port);
    txt(p, s);
    say();
}

/* IDC: USBD teilt zu bzw. meldet ab (darf nicht schlafen) */
static unsigned cl(void __far *p)
{
    struct usb_call __far *c = p;
    struct usb_dev __far *d;
    struct usb_req *r;
    struct unit *u;
    unsigned i, k, ein = 0, mps = 0;

    if (c->fn == CL_DETACH) {
        for (i = 0; i < NUNIT; i++)
            if (un[i].dev && un[i].dev == c->arg) {
                un[i].dev = 0;
                devhlp(DH_COMREG, 0, 0, un[i].port);
                meld(un[i].port, " abgezogen\n");
            }
        return 0;
    }
    if (c->fn != CL_ATTACH)
        return 1;
    d = c->p;
    for (i = 0; i < NUNIT && un[i].dev; i++)
        ;
    if (i == NUNIT)
        return 1;
    u = &un[i];
    clr(u, sizeof(*u));
    for (k = 0; k < d->nep && k < USB_NEP; k++) {
        if (d->ep[k].attr != UT_BULK)
            continue;
        if (d->ep[k].addr & 0x80) {
            ein = d->ep[k].addr;
            mps = d->ep[k].mps;
        } else
            u->eout = d->ep[k].addr;
    }
    if (!ein || !u->eout || !mps || mps > PMAX)
        return 1;
    /* FT2232/FT4232: mehrere Anschluesse, ab 1 gezaehlt */
    if (d->pid == 0x6010 || d->pid == 0x6011)
        u->idx = (unsigned char)(d->iface + 1);
    u->dev = d->dev;
    ctl(u, 0, 0, 0, 1);                 /* RESET, Puffer leeren            */
    ctl(u, 2, 0, 0, 1);                 /* keine Flusssteuerung            */
    if (set(u, 9600UL, 3, 3, 1) != CS_OK) {
        u->dev = 0;
        return 1;
    }
    r = &u->ir;
    r->version = USB_DDI_VER;
    r->size = sizeof(*r);
    r->dev = u->dev;
    r->type = UT_INTR;
    r->ep = (unsigned char)ein;
    r->flags = UF_SHORTOK;
    r->len = mps;
    r->buf = mphys + O_RX(i);
    r->interval = 1;
    r->done.ip = self_rep.ip;
    r->done.cs = self_rep.cs;
    r->done.ds = self_rep.ds;
    r->user = i;
    if (ud(&uca, UD_XFER, r) != US_PENDING) {
        u->dev = 0;
        return 1;
    }
    reg.version = COM_DDI_VER;
    reg.size = sizeof(reg);
    reg.io_off = com_ent;
    reg.unit = i;
    u->port = devhlp(DH_COMREG, 0, (unsigned)&reg, 0);
    if (u->port == 0xFFFF) {
        ud(&uca, UD_CANCEL, r);
        u->dev = 0;
        return 1;
    }
    meld(u->port, "\n");
    return 0;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if (usbd_find(&usbd)) {
        dputs("  USBSER.SYS: USBD.SYS fehlt (DEVICE=USBD.SYS davor)\n");
        return;
    }
    msel = devhlp(DH_DMABUF, 0, MEMSZ, (unsigned)&mphys);
    if (!msel) {
        dputs("  USBSER.SYS: kein Speicher\n");
        return;
    }
    idc_self(&self_rep, 1, rep);
    com_ent = fent(2, com);
    cr.version = USB_DDI_VER;
    cr.size = sizeof(cr);
    idc_self(&cr.ent, 0, cl);
    cr.cls = 0xFF;
    cr.sub = cr.proto = 0xFF;
    cr.vid = 0x0403;                    /* FTDI                            */
    cr.pid = 0xFFFF;
    dputs("  USB-seriell-Adapter (USBSER.SYS), FTDI, ab COM5\n");
    booting = 1;
    ud(&uca, UD_CLREG, &cr);
    booting = 0;
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_SERIAL, DRVB_USB, 0, "USB-seriell (FTDI)", 0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
