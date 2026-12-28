/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UHCI.SYS - Host-Treiber fuer UHCI-Controller (Intel PIIX3/PIIX4, VIA)
 * - AT-DOS 6.7, braucht einen 386, USB-DDI 1.0 (include/usbddi.h)
 *
 * CONFIG.SYS:  DEVICE=USBD.SYS
 *              DEVICE=UHCI.SYS [/NOIRQ]
 *              DEVICE=USBSTOR.SYS      (Sticks), DEVICE=USBHID.SYS (Tastatur, Maus)
 *
 * Bis 6.6 war UHCI.SYS Host und Massenspeicher in einem; seit 6.7 kennt
 * er nur noch den Controller (wie USBUHCD.SYS bei OS/2): Uebertragungen
 * und die beiden Anschluesse des Root-Hubs. Geraete meldet USBD.SYS an,
 * Sticks bedient USBSTOR.SYS (docs/USB.md).
 *
 * Aufbau (nach der UHCI-Beschreibung von Intel, Rev. 1.1 - eigener Code):
 * Rahmenliste mit 1024 Zeigern. Jeder achte Rahmen beginnt mit der
 * Interrupt-Kette (Anker-QH, 8 QHs mit je einem TD fuer Dauerauftraege),
 * alle enden im Async-QH, an den ein Steuer- oder Massenauftrag als
 * TD-Kette gehaengt wird (einer zur Zeit je Controller). Der Treiber
 * wartet am letzten TD auf den Interrupt (sonst Abfrage) und wertet aus.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"

void outl(unsigned port, unsigned lo, unsigned hi);
#pragma aux outl = "push ebx" "mov bx,cx" "shl ebx,16" "mov bx,ax" \
    "mov eax,ebx" "out dx,eax" "pop ebx" \
    __parm [__dx] [__ax] [__cx] __modify [__ax];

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
#define O_ASYNC     0x1000              /* QH fuer Steuer-/Massenauftraege */
#define O_IANCH     0x1010              /* Anker der Interrupt-Kette       */
#define NIS         8                   /* Dauerauftraege je Controller    */
#define NFAST       2                   /* davon die letzten in jedem Rahmen
                                           (interval = 1), sonst jeder 8.  */
#define O_IQH       0x1020              /* NIS QHs zu 16 Byte              */
#define O_ITD       0x10A0              /* NIS TDs zu 32 Byte              */
#define O_SETUP     0x11A0
#define O_TD        0x1200
#define NTD         240
#define MEMSZ       0x3000

#define NCTL        4
#define EV(c)       (0x40 + (c))

static unsigned ctl_io[NCTL], ctl_sel[NCTL], ctl_irq[NCTL], ctl_np[NCTL], ctl_pci[NCTL];
static unsigned long ctl_phys[NCTL];
static unsigned char ctl_bus[NCTL], ctl_busy[NCTL];
static unsigned char rst_on[NCTL][2];
static unsigned rst_t[NCTL][2];
static struct usb_req __far *is_req[NCTL][NIS];
static unsigned char is_tog[NCTL][NIS];
static unsigned nctl;
static volatile unsigned char irq_on;
static struct idc_ent usbd;
static struct usb_call uc;
static struct usb_hcreg hr;

/* gerade benutzter Controller */
static unsigned cc;
static unsigned td_done;                /* fertige TDs des letzten Laufs  */
static unsigned long xgot;              /* uebertragene Bytes             */
static unsigned char sleep_ok;
static char line[100];

#define MEM         ((unsigned char __far *)MK_FP(ctl_sel[cc], 0))
#define MEMC(c)     ((unsigned char __far *)MK_FP(ctl_sel[c], 0))
#define PH(o)       (ctl_phys[cc] + (o))
#define TDP(i)      (MEM + O_TD + ((i) << 5))

static unsigned long tok(unsigned pid, unsigned addr, unsigned ep, unsigned tog, unsigned len)
{
    return pid | ((unsigned long)addr << 8) | ((unsigned long)(ep & 15) << 15) |
           ((unsigned long)tog << 19) | ((unsigned long)((len - 1) & 0x7FF) << 21);
}

/* fertige Dauerauftraege von Controller c melden und neu stellen (IF aus) */
static void intr_done(unsigned c)
{
    unsigned k, n;
    unsigned long st;
    unsigned char __far *t, __far *q;
    struct usb_req __far *r;
    unsigned ip, cs, ds;

    for (k = 0; k < NIS; k++) {
        if (!(r = is_req[c][k]))
            continue;
        t = MEMC(c) + O_ITD + (k << 5);
        st = rd32(t + 4);
        if (st & T_ACTIVE)
            continue;
        q = MEMC(c) + O_IQH + (k << 4);
        if (st & T_ERRS) {              /* Fehler: Auftrag endet           */
            wl(q + 4, 1UL);
            is_req[c][k] = 0;
            r->status = (st & T_STALL) ? US_STALL : US_ERR;
            r->actual = 0;
            r->toggle = is_tog[c][k];
        } else {
            n = ((unsigned)st + 1) & 0x7FF;
            r->actual = n == 0x800 ? 0 : n;
            r->status = US_OK;
            is_tog[c][k] ^= 1;
            r->toggle = is_tog[c][k];
        }
        ip = r->done.ip;
        cs = r->done.cs;
        ds = r->done.ds;
        if (cs)
            idc_call(cs, ip, ds, FP_SEG(r), FP_OFF(r));
        if (is_req[c][k] == r) {        /* nicht abgebrochen: neu stellen  */
            st = rd32(t + 8);
            wl(t + 8, (st & ~(1UL << 19)) | ((unsigned long)is_tog[c][k] << 19));
            st = rd32(t + 4);
            wl(t + 4, (st & T_LS) | T_ACTIVE | T_CERR3 | T_IOC | T_SPD);
            wl(q + 4, ctl_phys[c] + O_ITD + (k << 5));
        }
    }
}

static void u_irq(unsigned n)
{
    unsigned c, s;
    for (c = 0; c < nctl; c++)
        if (ctl_irq[c] == n && ((s = inw(ctl_io[c] + STS)) & 0x1F)) {
            outw(ctl_io[c] + STS, s & 0x1F);
            intr_done(c);
            proc_run(EV(c));
        }
}

/* TD i: naechster folgt (oder letzter), Token, Pufferadresse, Zusatzbits */
static void td_set(unsigned i, int last, unsigned long tk, unsigned long buf, unsigned long fl)
{
    unsigned char __far *t = TDP(i);
    if (last)
        wl(t, 1UL);
    else
        wl(t, PH(O_TD + ((i + 1) << 5)) | 4);   /* Vf: Tiefe zuerst       */
    wl(t + 8, tk);
    wl(t + 12, buf);
    wl(t + 4, fl | T_ACTIVE | T_CERR3 | (last ? T_IOC : 0));
}

/* Kette TD 0..n-1 laufen lassen. 0 = alle fertig, 1 = kurzes Paket
   (Rest weggelassen), 2 = STALL, 3 = Fehler, 4 = Zeit um. td_done = Zahl
   der erfolgreichen TDs (das kurze mitgezaehlt), xgot += Bytes */
static int run(unsigned n, unsigned lim)
{
    unsigned char __far *qh = MEM + O_ASYNC;
    unsigned long e, st, base = PH(O_TD);
    unsigned t0 = ticks(), i, k, k0 = 0;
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
                   noch nicht weitergestellt (ohne IRQ sichtbar) */
            }
        }
        if (rc >= 0) {
            sti();
            break;
        }
        if (irq_on && sleep_ok)
            proc_block(EV(cc), 2);      /* kehrt mit STI zurueck          */
        else {
            sti();
            if (!irq_on)
                intr_done(cc);          /* Dauerauftraege nebenher         */
        }
        if (k != k0) {                  /* die Frist gilt ab dem letzten  */
            k0 = k;                     /* Paket: langsame Drucker        */
            t0 = ticks();
        }
        if ((unsigned)(ticks() - t0) > lim) {
            rc = 4;
            break;
        }
    }
    if (rc == 4) {
        /* Zeit um (Drucker nimmt nichts mehr): anhalten, das laufende Paket
           ausklingen lassen und erst dann zaehlen - es kann noch angekommen
           sein, und der Rufer schickt den Rest spaeter noch einmal. Setzt der
           Controller den QH dabei selbst weiter, noch einmal anhalten */
        for (i = 0; i < 3; i++) {
            wl(qh + 4, 1UL);
            spin(2);
            if (rd32(qh + 4) & 1)
                break;
        }
        for (k = 0; k < n; k++) {
            st = rd32(TDP(k) + 4);
            if (st & (T_ACTIVE | T_ERRS))
                break;
        }
    }
    if (rc) {
        wl(qh + 4, 1UL);                /* Schlange leer                  */
        for (i = 0; i < n; i++) {       /* Reste abschalten               */
            st = rd32(TDP(i) + 4);
            wl(TDP(i) + 4, st & ~T_ACTIVE);
        }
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

static unsigned code(int rc)
{
    return rc <= 1 ? US_OK : rc == 2 ? US_STALL : rc == 3 ? US_ERR : US_TIMEOUT;
}

/* Steuerauftrag (Setup, Daten bis NTD-2 Pakete, Status) */
static unsigned ctrl(struct usb_req __far *r)
{
    unsigned char __far *s = MEM + O_SETUP;
    unsigned n = 0, off = 0, l, tog = 1, in = r->setup[0] & 0x80, len = r->len, k;
    unsigned long ls = r->speed == USB_LOW ? T_LS : 0;
    unsigned lim = r->timeout ? r->timeout : 100;
    int rc;

    for (k = 0; k < 8; k++)
        s[k] = r->setup[k];
    td_set(0, !len, tok(PID_SETUP, r->addr, 0, 0, 8), PH(O_SETUP), ls);
    while (off < len && n < NTD - 2) {
        l = len - off > r->mps ? r->mps : len - off;
        n++;
        td_set(n, off + l >= len, tok(in ? PID_IN : PID_OUT, r->addr, 0, tog, l),
               r->buf + off, ls | (in ? T_SPD : 0));
        tog ^= 1;
        off += l;
    }
    xgot = 0;
    rc = run(n + 1, lim);
    if (rc > 1)
        return code(rc);
    xgot -= 8;                          /* SETUP zaehlt nicht             */
    r->actual = (unsigned)xgot;
    /* Statusstufe: andere Richtung, Toggle 1, ohne Daten */
    td_set(0, 1, tok(in && len ? PID_OUT : PID_IN, r->addr, 0, 1, 0), 0, ls);
    return code(run(1, lim));
}

/* Massenauftrag in Stuecken zu NTD Paketen; Toggle in r->toggle */
static unsigned bulk(struct usb_req __far *r)
{
    unsigned n, i, l, mps = r->mps, in = (r->ep & 0x80) != 0, len = r->len, need;
    unsigned long ph = r->buf;
    unsigned long ls = r->speed == USB_LOW ? T_LS : 0;
    unsigned lim = r->timeout ? r->timeout : 500;
    unsigned char tg = r->toggle;
    int rc = 0;

    xgot = 0;
    while (len) {
        need = len / mps + (len % mps != 0);
        n = need > NTD ? NTD : need;
        for (i = 0; i < n; i++) {
            l = len > mps ? mps : len;
            td_set(i, i == n - 1, tok(in ? PID_IN : PID_OUT, r->addr, r->ep, tg, l),
                   ph, ls | (in ? T_SPD : 0));
            tg ^= 1;
            ph += l;
            len -= l;
        }
        rc = run(n, lim);
        if (rc) {
            tg ^= (unsigned char)((n - td_done) & 1);   /* nach den fertigen */
            break;
        }
    }
    r->actual = (unsigned)xgot;
    r->toggle = tg;
    return code(rc);
}

/* Dauerauftrag in einen freien Platz der Interrupt-Kette */
static unsigned intr_start(unsigned c, struct usb_req __far *r)
{
    unsigned k, l = r->len;
    unsigned char __far *t;
    unsigned long ls = r->speed == USB_LOW ? T_LS : 0;

    for (k = r->interval == 1 ? NIS - NFAST : 0; k < NIS && is_req[c][k]; k++)
        ;
    if (k == NIS)                       /* schnelle Plaetze belegt        */
        for (k = 0; k < NIS && is_req[c][k]; k++)
            ;
    if (k == NIS)
        return US_NOMEM;
    if (l > r->mps)
        l = r->mps;
    if (!l || !(r->ep & 0x80))
        return US_BAD;                  /* nur IN                         */
    t = MEMC(c) + O_ITD + (k << 5);
    is_tog[c][k] = r->toggle;
    cli();
    is_req[c][k] = r;
    wl(t, 1UL);
    wl(t + 8, tok(PID_IN, r->addr, r->ep, r->toggle, l));
    wl(t + 12, r->buf);
    wl(t + 4, ls | T_ACTIVE | T_CERR3 | T_IOC | T_SPD);
    wl(MEMC(c) + O_IQH + (k << 4) + 4, ctl_phys[c] + O_ITD + (k << 5));
    sti();
    return US_PENDING;
}

static void intr_stop(unsigned c, struct usb_req __far *r)
{
    unsigned k;
    cli();
    for (k = 0; k < NIS; k++)
        if (is_req[c][k] == r) {
            wl(MEMC(c) + O_IQH + (k << 4) + 4, 1UL);
            is_req[c][k] = 0;
            r->toggle = is_tog[c][k];
        }
    sti();
    spin(1);                            /* laufender Rahmen ist durch      */
}

static void port_wr(unsigned p, unsigned set)
{
    outw(p, (inw(p) & P_RW) | set);
}

/* Anschluss: Reset nach 50-60 ms beenden und einschalten */
static unsigned port_op(unsigned c, unsigned n, unsigned op)
{
    unsigned p = ctl_io[c] + PORTSC + 2 * n, s, k, j, r = 0;

    if (n >= ctl_np[c])
        return 0;
    if (op == PO_RESET) {
        port_wr(p, 0x0200);
        rst_on[c][n] = 1;
        rst_t[c][n] = ticks();
    } else if (op == PO_DISABLE)
        outw(p, inw(p) & P_RW & ~4);
    else if (op == PO_CLRCHG)
        port_wr(p, 0x000A);
    if (rst_on[c][n] && (unsigned)(ticks() - rst_t[c][n]) >= 6) {
        outw(p, inw(p) & P_RW & ~0x0200);
        for (k = 0; k < 10 && !(inw(p) & 4); k++) {
            for (j = 0; j < 200; j++)   /* ein paar Mikrosekunden          */
                inw(p);
            port_wr(p, 0x0004);         /* einschalten (Merker bleiben)    */
        }
        rst_on[c][n] = 0;
    }
    s = inw(p);
    if (s & 1)
        r |= UP_CONN;
    if (s & 4)
        r |= UP_ENABLE;
    if (s & 2)
        r |= UP_CHG;
    if (s & 0x100)
        r |= UP_LOW;
    if (rst_on[c][n])
        r |= UP_RESET;
    return r;
}

/* IDC-Einsprung (USBD -> Host-Treiber) */
static unsigned hc(void __far *p)
{
    struct usb_call __far *c = p;
    struct usb_req __far *r;
    unsigned h = c->hc, st, k;

    if (h >= nctl)
        return US_BAD;
    switch (c->fn) {
    case HC_XFER:
        r = c->p;
        if (r->type == UT_INTR)
            return intr_start(h, r);
        if (ctl_busy[h]) {
            if (r->flags & UF_NOSLEEP)
                return US_BUSY;
            for (k = 0; k < 500 && ctl_busy[h]; k++)
                delay(1);
            if (ctl_busy[h])
                return US_BUSY;
        }
        {
            /* Nachlauf kann mitten in einen schlafenden Auftrag (anderer
               Controller) fallen: Laufzustand sichern */
            unsigned occ = cc, otd = td_done;
            unsigned long oxg = xgot;
            unsigned char osl = sleep_ok;
            ctl_busy[h] = 1;
            cc = h;
            sleep_ok = !(r->flags & UF_NOSLEEP);
            st = r->type == UT_CTRL ? ctrl(r) : bulk(r);
            ctl_busy[h] = 0;
            cc = occ;
            td_done = otd;
            xgot = oxg;
            sleep_ok = osl;
        }
        return st;
    case HC_CANCEL:
        intr_stop(h, c->p);
        return US_OK;
    case HC_PORT:
        return port_op(h, c->port, c->arg);
    case HC_POLL:
        cli();
        intr_done(h);
        sti();
        return 0;
    }
    return US_BAD;
}

/* Controller einrichten (Start und nach dem Aufwachen) */
static void hc_start(unsigned c)
{
    unsigned io = ctl_io[c], k;
    unsigned char __far *m = MEMC(c);
    unsigned long ph = ctl_phys[c];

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
    for (k = 0; k < 1024; k++)          /* jeder 8. Rahmen: ganze Kette    */
        wl(m + 4 * k, (ph + ((k & 7) ? O_IQH + ((NIS - NFAST) << 4) : O_IANCH)) | 2);
    wl(m + O_ASYNC, 1UL);
    wl(m + O_ASYNC + 4, 1UL);
    wl(m + O_IANCH, (ph + O_IQH) | 2);
    wl(m + O_IANCH + 4, 1UL);
    for (k = 0; k < NIS; k++) {
        wl(m + O_IQH + (k << 4), (ph + (k + 1 < NIS ? O_IQH + ((k + 1) << 4) : O_ASYNC)) | 2);
        wl(m + O_IQH + (k << 4) + 4, 1UL);
        is_req[c][k] = 0;
    }
    rst_on[c][0] = rst_on[c][1] = 0;
    outl(io + FRBASE, (unsigned)ph, (unsigned)(ph >> 16));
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
    unsigned loc, i, k, io, np, c, firq = 0;
    unsigned long v;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if (usbd_find(&usbd)) {
        dputs("  UHCI.SYS: USBD.SYS fehlt (DEVICE=USBD.SYS davor)\n");
        return;
    }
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
        ctl_pci[c] = loc;
        ctl_irq[c] = (unsigned)pci_rd(loc, 0x3C) & 0xFF;
        for (np = 0; np < 8; np++) {
            k = inw(io + PORTSC + 2 * np);
            if (!(k & 0x80) || k == 0xFFFF)
                break;
        }
        if (np > 2)
            np = 2;                     /* UHCI: zwei Anschluesse          */
        ctl_np[c] = np;
        p = scat(line, "  USB-Host UHCI (PCI ");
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
            if (k == c && set_irq(ctl_irq[c] | IRQ_SHARE, u_irq)) {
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
    r->status = DRV_OK;                 /* auch wenn USBD einen nicht nimmt */
    for (c = 0; c < nctl; c++) {
        hr.version = USB_DDI_VER;
        hr.size = sizeof(hr);
        idc_self(&hr.ent, 0, hc);
        hr.hc = (unsigned char)c;
        hr.nports = (unsigned char)ctl_np[c];
        hr.kind = HCK_UHCI;
        hr.speeds = (1 << USB_FULL) | (1 << USB_LOW);
        hr.irq = irq_on ? ctl_irq[c] : 0;
        hr.io = ctl_io[c];
        hr.pci = ctl_pci[c];
        uc.fn = UD_HCREG;
        uc.p = &hr;
        ctl_bus[c] = (unsigned char)IDC(&usbd, &uc);
    }
}
#pragma code_seg("_TEXT", "CODE")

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
        drv_info_put(r, DRVC_OTHER, DRVB_PCI, (irq_on ? DRVF_IRQ : 0) | DRVF_DMA |
                     DRVF_SUSPEND, "USB-Host (UHCI)", ctl_io[0],
                     irq_on ? ctl_irq[0] : 0, 0xFF, nctl ? ctl_pci[0] : 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_SUSPEND:
        stop_all();
        r->status = DRV_OK;
        break;
    case DRV_RESUME:                    /* alles neu anmelden              */
        for (n = 0; n < nctl; n++) {
            hc_start(n);
            uc.fn = UD_HCRESET;
            uc.arg = ctl_bus[n];
            IDC(&usbd, &uc);
        }
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
