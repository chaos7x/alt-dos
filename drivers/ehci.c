/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EHCI.SYS - Host-Treiber fuer USB 2.0 (EHCI: Intel ICH4 und neuer, VIA,
 * NEC, QEMU usb-ehci) - AT-DOS 6.7, braucht einen 386, USB-DDI 1.0
 * (include/usbddi.h, docs/USB.md)
 *
 * CONFIG.SYS:  DEVICE=USBD.SYS
 *              DEVICE=EHCI.SYS [/NOIRQ]        (vor UHCI.SYS/OHCI.SYS)
 *              DEVICE=UHCI.SYS bzw. OHCI.SYS   (Begleit-Controller)
 *              DEVICE=USBSTOR.SYS, DEVICE=USBHID.SYS
 *
 * EHCI bedient nur High-Speed-Geraete (480 Mbit/s). Steckt an einem
 * Anschluss ein Full- oder Low-Speed-Geraet, gibt der Treiber den
 * Anschluss an den Begleit-Controller (UHCI/OHCI) ab (Port Owner), wie
 * Linux und OS/2. Ohne EHCI.SYS laufen alle Geraete wie bisher ueber
 * die Begleiter mit 12 Mbit/s. Nicht unterstuetzt: Full/Low-Speed hinter
 * einem USB-2.0-Hub (Split-Transaktionen), isochrone Uebertragungen.
 *
 * Aufbau (nach der EHCI-Beschreibung von Intel, Rev. 1.0 - eigener Code):
 * Register im Speicher (BAR 0, DH_PHYSMAP), Rahmenliste mit 1024
 * Zeigern; jeder achte Rahmen laeuft durch NIS Interrupt-QHs (Mikrorahmen
 * 0). Fuer Steuer- und Massenauftraege ein QH in der Async-Liste, die
 * fuer jeden Auftrag angehalten, neu beschrieben und wieder gestartet
 * wird (einer zur Zeit je Controller). Kurze Pakete laufen ueber den
 * "Alternate Next" auf einen leeren qTD und beenden den Auftrag.
 * Beim Start holt der Treiber den Controller vom BIOS (USBLEGSUP).
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"

/* Register (EHCI 1.0, Kap. 2) */
#define HCSPARAMS   0x04                /* N_PORTS Fh, PPC 10h            */
#define HCCPARAMS   0x08                /* 64 Bit 1, EECP FF00h           */
/* Betriebsregister ab CAPLENGTH */
#define USBCMD      0x00                /* RS 1, HCRESET 2, PSE 10h, ASE 20h */
#define USBSTS      0x04                /* INT 1, ERR 2, PCD 4, HSE 10h, HCH 1000h,
                                           PSS 4000h, ASS 8000h           */
#define USBINTR     0x08
#define FRINDEX     0x0C
#define CTRLDSSEG   0x10
#define PERLIST     0x14
#define ASYNCLIST   0x18
#define CONFIGFLAG  0x40
#define PORTSC      0x44                /* + 4 * n                         */
/* PORTSC: CCS 1, CSC 2, PE 4, PEC 8, OCA 10h, OCC 20h, PR 100h,
   LS C00h (1 = Low-Speed), PP 1000h, PO 2000h */
#define P_W1C       0x2AUL
#define P_PE        0x4UL
#define P_PR        0x100UL
#define P_PO        0x2000UL

/* qTD-Wort 2 */
#define Q_ACTIVE    0x80UL
#define Q_HALTED    0x40UL
#define Q_ERRS      0x38UL              /* Puffer, Babble, Uebertragung    */
#define Q_OUT       0x000UL
#define Q_IN        0x100UL
#define Q_SETUP     0x200UL
#define Q_CERR3     0xC00UL
#define Q_IOC       0x8000UL
#define Q_DT        0x80000000UL

/* Lage im DMA-Speicher eines Controllers (2 Seiten) */
#define O_FL        0x0000              /* Rahmenliste                     */
#define O_AQH       0x1000              /* Async-QH (QHs je 128 Byte)      */
#define O_DUMMY     0x1080              /* leerer qTD (qTDs je 64 Byte)    */
#define O_SETUP     0x10C0
#define NIS         8
#define O_IQH       0x1100              /* NIS QHs                         */
#define O_ITD       0x1500              /* NIS x 2 qTDs                    */
#define O_TD        0x1900
#define NTD         16                  /* je bis 16 KB                    */
#define MEMSZ       0x2000

#define NCTL        4
#define NPORT       8
#define EV(c)       (0x48 + (c))

static unsigned ctl_mm[NCTL], ctl_base[NCTL], ctl_op[NCTL], ctl_sel[NCTL], ctl_irq[NCTL], ctl_np[NCTL], ctl_pci[NCTL];
static unsigned long ctl_phys[NCTL], ctl_bar[NCTL];
static unsigned char ctl_bus[NCTL], ctl_busy[NCTL], ctl_ppc[NCTL];
static unsigned char rst_on[NCTL][NPORT];
static unsigned rst_t[NCTL][NPORT];
static struct usb_req __far *is_req[NCTL][NIS];
static unsigned char is_cur[NCTL][NIS];
static unsigned nctl;
static volatile unsigned char irq_on;
static struct idc_ent usbd;
static struct usb_call uc;
static struct usb_hcreg hr;

/* gerade benutzter Controller */
static unsigned cc;
static unsigned long xgot;
static unsigned char sleep_ok, tog_out;
static unsigned td_len[NTD];
static char line[100];

#define MEM         ((unsigned char __far *)MK_FP(ctl_sel[cc], 0))
#define MEMC(c)     ((unsigned char __far *)MK_FP(ctl_sel[c], 0))
#define PH(o)       (ctl_phys[cc] + (o))
#define TDP(i)      (MEM + O_TD + ((i) << 6))
#define REG(c, r)   ((unsigned char __far *)MK_FP(ctl_mm[c], ctl_base[c] + (r)))
#define rd(c, r)    rd32(REG(c, r))
#define wr(c, r, v) wl(REG(c, r), v)
#define ord(c, r)   rd32(REG(c, ctl_op[c] + (r)))
#define owr(c, r, v) wl(REG(c, ctl_op[c] + (r)), v)

/* QH-Wort 1: Adresse, Endpunkt, Tempo, Umschaltbit, Paketgroesse */
static unsigned long qh_w1(struct usb_req __far *r, unsigned ep, int ctl)
{
    unsigned long w = r->addr | ((unsigned long)(ep & 15) << 8) |
                      ((unsigned long)r->mps << 16);
    w |= r->speed == USB_HIGH ? 0x2000UL : r->speed == USB_LOW ? 0x1000UL : 0;
    if (ctl)
        w |= 0x4000UL;                  /* DTC: Umschaltbit aus dem qTD    */
    if (ctl && r->speed != USB_HIGH)
        w |= 0x08000000UL;
    return w;
}

/* qTD t mit Puffer fuellen (Seitenzeiger), Wort 2 zuletzt */
static void td_fill(unsigned char __far *t, unsigned long nx, unsigned long alt,
                    unsigned long tk, unsigned long buf, unsigned len)
{
    unsigned k;
    wl(t, nx);
    wl(t + 4, alt);
    for (k = 0; k < 5; k++)
        wl(t + 12 + 4 * k, len ? (k ? (buf & ~0xFFFUL) + ((unsigned long)k << 12) : buf) : 0UL);
    for (k = 0; k < 5; k++)             /* obere Haelften (64-Bit-Controller) */
        wl(t + 32 + 4 * k, 0UL);
    wl(t + 8, tk | ((unsigned long)len << 16));
}

/* Dauerauftrag k: qTD i stellen, der andere ist der leere Nachfolger */
static void intr_arm(unsigned c, unsigned k, unsigned i)
{
    struct usb_req __far *r = is_req[c][k];
    unsigned char __far *m = MEMC(c);
    unsigned long base = ctl_phys[c] + O_ITD + (k << 7);
    unsigned o = i ^ 1, l = r->len;

    if (l > r->mps)
        l = r->mps;
    wl(m + O_ITD + (k << 7) + (o << 6) + 8, 0UL);   /* Nachfolger leer    */
    wl(m + O_ITD + (k << 7) + (o << 6), 1UL);
    td_fill(m + O_ITD + (k << 7) + (i << 6), base + (o << 6), 1UL,
            Q_ACTIVE | Q_IN | Q_CERR3 | Q_IOC, r->buf, l);
    is_cur[c][k] = (unsigned char)i;
}

/* fertige Dauerauftraege von Controller c melden und neu stellen (IF aus) */
static void intr_done(unsigned c)
{
    unsigned k, l;
    unsigned long tk;
    unsigned char __far *m = MEMC(c), __far *q;
    struct usb_req __far *r;
    unsigned ip, cs, ds;

    for (k = 0; k < NIS; k++) {
        if (!(r = is_req[c][k]))
            continue;
        tk = rd32(m + O_ITD + (k << 7) + (is_cur[c][k] << 6) + 8);
        if (tk & Q_ACTIVE)
            continue;
        q = m + O_IQH + (k << 7);
        l = r->len < r->mps ? r->len : r->mps;
        r->toggle = (unsigned char)((rd32(q + 24) & Q_DT) ? 1 : 0);
        if (tk & Q_HALTED) {            /* Fehler: Auftrag endet           */
            r->status = (tk & Q_ERRS) ? US_ERR : US_STALL;
            r->actual = 0;
            is_req[c][k] = 0;
            wl(q + 8, 0x40000000UL);    /* S-Maske 0: nicht mehr bedienen  */
        } else {
            r->status = US_OK;
            r->actual = l - ((unsigned)(tk >> 16) & 0x7FFF);
        }
        ip = r->done.ip;
        cs = r->done.cs;
        ds = r->done.ds;
        if (cs)
            idc_call(cs, ip, ds, FP_SEG(r), FP_OFF(r));
        if (is_req[c][k] == r)          /* nicht abgebrochen: neu stellen  */
            intr_arm(c, k, is_cur[c][k] ^ 1);
    }
}

static void e_irq(unsigned n)
{
    unsigned c;
    unsigned long s;
    for (c = 0; c < nctl; c++)
        if (ctl_irq[c] == n && (s = ord(c, USBSTS) & 0x3FUL) != 0) {
            owr(c, USBSTS, s);
            intr_done(c);
            proc_run(EV(c));
        }
}

static void async_off(void)
{
    unsigned long v = ord(cc, USBCMD);
    unsigned k;
    if (v & 0x20) {
        owr(cc, USBCMD, v & ~0x20UL);
        for (k = 0; k < 2000 && (ord(cc, USBSTS) & 0x8000UL); k++)
            inw(0x80);                  /* ~1 us je Lesen                  */
    }
}

static void td_set(unsigned i, int last, unsigned long tk, unsigned long buf, unsigned len)
{
    td_len[i] = len;
    td_fill(TDP(i), last ? 1UL : PH(O_TD + ((i + 1) << 6)), PH(O_DUMMY),
            tk | Q_ACTIVE | Q_CERR3 | (last ? Q_IOC : 0), buf, len);
}

/* qTDs 0..n-1 am Async-QH laufen lassen; w1 = QH-Wort 1, tog = DT fuer
   Massenauftraege. 0 = fertig, 1 = kurzes Paket, 2 = STALL, 3 = Fehler,
   4 = Zeit um. xgot += Bytes, tog_out = DT danach */
static int run(unsigned n, unsigned lim, unsigned long w1, unsigned tog)
{
    unsigned char __far *q = MEM + O_AQH;
    unsigned long tk, dummy = PH(O_DUMMY);
    unsigned t0 = ticks(), i, k;
    int rc = -1;

    async_off();
    wl(q, PH(O_AQH) | 2);               /* auf sich selbst, Kopf der Liste */
    wl(q + 4, w1 | 0x8000UL);
    wl(q + 8, 0x40000000UL);            /* Mult 1                          */
    wl(q + 12, 0UL);
    wl(q + 16, PH(O_TD));
    wl(q + 20, dummy);
    wl(q + 24, tog ? Q_DT : 0UL);
    for (k = 28; k < 68; k += 4)
        wl(q + k, 0UL);
    owr(cc, ASYNCLIST, PH(O_AQH));
    owr(cc, USBCMD, ord(cc, USBCMD) | 0x20UL);
    for (;;) {
        cli();
        for (i = 0; i < n; i++) {
            tk = rd32(TDP(i) + 8);
            if (tk & Q_HALTED) {
                rc = 0;
                break;
            }
            if (tk & Q_ACTIVE)
                break;
        }
        if (i == n || rd32(q + 12) == dummy)
            rc = 0;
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
        if ((unsigned)(ticks() - t0) > lim) {
            rc = 4;
            break;
        }
    }
    async_off();
    for (i = 0; i < n; i++) {
        tk = rd32(TDP(i) + 8);
        if (tk & Q_ACTIVE) {            /* nicht fertig: Stand im QH      */
            if (rd32(q + 12) == PH(O_TD + (i << 6)))
                xgot += td_len[i] - ((unsigned)(rd32(q + 24) >> 16) & 0x7FFF);
            break;
        }
        k = (unsigned)(tk >> 16) & 0x7FFF;
        xgot += td_len[i] - k;
        if (tk & Q_HALTED) {
            rc = (tk & Q_ERRS) ? 3 : 2;
            break;
        }
        if (k) {                        /* kurzes Paket                   */
            if (rc != 4)
                rc = 1;
            break;
        }
    }
    tog_out = (unsigned char)((rd32(q + 24) & Q_DT) ? 1 : 0);
    return rc < 0 ? 0 : rc;
}

static unsigned code(int rc)
{
    return rc <= 1 ? US_OK : rc == 2 ? US_STALL : rc == 3 ? US_ERR : US_TIMEOUT;
}

/* Laenge eines qTD ab ph: bis 5 Seiten, ganze Pakete ausser dem letzten */
static unsigned chunk(unsigned long ph, unsigned rest, unsigned mps)
{
    unsigned long l = 0x5000UL - ((unsigned)ph & 0xFFF);
    unsigned v;
    if (l > 0x4000)
        l = 0x4000;                     /* 16 KB je qTD                    */
    v = (unsigned)l;
    if (v >= rest)
        return rest;
    return v - v % mps;
}

/* Steuerauftrag: Setup, Daten, Status */
static unsigned ctrl(struct usb_req __far *r)
{
    unsigned char __far *s = MEM + O_SETUP;
    unsigned n = 1, off = 0, l, in = r->setup[0] & 0x80, len = r->len, k, tg = 1;
    unsigned lim = r->timeout ? r->timeout : 100;
    unsigned long w1 = qh_w1(r, 0, 1);
    int rc;

    for (k = 0; k < 8; k++)
        s[k] = r->setup[k];
    td_set(0, 0, Q_SETUP, PH(O_SETUP), 8);
    while (off < len && n < NTD - 1) {
        l = chunk(r->buf + off, len - off, r->mps);
        td_set(n, 0, (in ? Q_IN : Q_OUT) | (tg ? Q_DT : 0), r->buf + off, l);
        tg ^= ((l + r->mps - 1) / r->mps) & 1;
        n++;
        off += l;
    }
    td_set(n, 1, (in && len ? Q_OUT : Q_IN) | Q_DT, 0, 0);
    xgot = 0;
    rc = run(n + 1, lim, w1, 0);
    if (rc > 1)
        return code(rc);
    if (rc == 1) {                      /* kurz: Status nachholen          */
        k = (unsigned)xgot;
        td_set(0, 1, (in ? Q_OUT : Q_IN) | Q_DT, 0, 0);
        rc = run(1, lim, w1, 0);
        xgot = k;
        if (rc > 1)
            return code(rc);
    }
    r->actual = (unsigned)(xgot - 8);
    return US_OK;
}

/* Massenauftrag; DT traegt der QH (r->toggle) */
static unsigned bulk(struct usb_req __far *r)
{
    unsigned n = 0, l, len = r->len;
    unsigned long ph = r->buf, pid = (r->ep & 0x80) ? Q_IN : Q_OUT;
    unsigned lim = r->timeout ? r->timeout : 500;
    int rc;

    if (!len)
        return US_OK;
    while (len && n < NTD) {
        l = chunk(ph, len, r->mps);
        td_set(n, len == l, pid, ph, l);
        n++;
        ph += l;
        len -= l;
    }
    if (len)
        return US_BAD;
    xgot = 0;
    rc = run(n, lim, qh_w1(r, r->ep, 0), r->toggle);
    r->actual = (unsigned)xgot;
    r->toggle = tog_out;
    return code(rc);
}

/* Dauerauftrag in einen freien Platz der Interrupt-Liste */
static unsigned intr_start(unsigned c, struct usb_req __far *r)
{
    unsigned k, j;
    unsigned char __far *q;

    for (k = 0; k < NIS && is_req[c][k]; k++)
        ;
    if (k == NIS)
        return US_NOMEM;
    if (!r->len || !(r->ep & 0x80))
        return US_BAD;                  /* nur IN                         */
    q = MEMC(c) + O_IQH + (k << 7);
    cli();
    is_req[c][k] = r;
    wl(q + 8, 0x40000000UL);
    wl(q + 4, qh_w1(r, r->ep, 0));
    intr_arm(c, k, 0);
    wl(q + 12, 0UL);
    wl(q + 16, ctl_phys[c] + O_ITD + (k << 7));
    wl(q + 20, 1UL);
    wl(q + 24, r->toggle ? Q_DT : 0UL);
    for (j = 28; j < 68; j += 4)
        wl(q + j, 0UL);
    wl(q + 8, 0x40000001UL);            /* Mikrorahmen 0                   */
    sti();
    return US_PENDING;
}

static void intr_stop(unsigned c, struct usb_req __far *r)
{
    unsigned k;
    unsigned char __far *q;
    cli();
    for (k = 0; k < NIS; k++)
        if (is_req[c][k] == r) {
            q = MEMC(c) + O_IQH + (k << 7);
            wl(q + 8, 0x40000000UL);
            is_req[c][k] = 0;
            r->toggle = (unsigned char)((rd32(q + 24) & Q_DT) ? 1 : 0);
        }
    sti();
    spin(1);                            /* laufender Rahmen ist durch      */
}

/* Anschluss. Reset 50 ms; Full/Low-Speed geht an den Begleiter (UP_OTHER) */
static unsigned port_op(unsigned c, unsigned n, unsigned op)
{
    unsigned p = PORTSC + 4 * n, r = 0, k;
    unsigned long s;

    if (n >= ctl_np[c])
        return 0;
    s = ord(c, p);
    if (s & P_PO)
        return UP_OTHER;                /* gehoert dem Begleiter           */
    s &= ~P_W1C;
    if (op == PO_RESET) {
        if (((unsigned)s & 0xC00) == 0x400) {   /* Low-Speed: abgeben       */
            owr(c, p, s | P_PO);
            return UP_OTHER;
        }
        owr(c, p, (s & ~P_PE) | P_PR);
        rst_on[c][n] = 1;
        rst_t[c][n] = ticks();
    } else if (op == PO_DISABLE)
        owr(c, p, s & ~P_PE);
    else if (op == PO_CLRCHG)
        owr(c, p, s | P_W1C);
    if (rst_on[c][n] && (unsigned)(ticks() - rst_t[c][n]) >= 6) {
        owr(c, p, ord(c, p) & ~(P_W1C | P_PR));
        for (k = 0; k < 2000 && (ord(c, p) & P_PR); k++)
            inw(0x80);
        rst_on[c][n] = 0;
        s = ord(c, p);
        if ((s & 1) && !(s & P_PE)) {   /* kein High-Speed: abgeben        */
            owr(c, p, (s & ~P_W1C) | P_PO);
            return UP_OTHER;
        }
    }
    s = ord(c, p);
    if (s & 1)
        r |= UP_CONN;
    if (s & P_PE)
        r |= UP_ENABLE | UP_HIGH;
    if (s & 2)
        r |= UP_CHG;
    if (s & 0x10)
        r |= UP_OVERCUR;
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
            unsigned occ = cc;
            unsigned long oxg = xgot;
            unsigned char osl = sleep_ok, otg = tog_out;
            ctl_busy[h] = 1;
            cc = h;
            sleep_ok = !(r->flags & UF_NOSLEEP);
            st = r->type == UT_CTRL ? ctrl(r) : bulk(r);
            ctl_busy[h] = 0;
            cc = occ;
            xgot = oxg;
            sleep_ok = osl;
            tog_out = otg;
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
    unsigned k;
    unsigned char __far *m = MEMC(c);
    unsigned long ph = ctl_phys[c];

    owr(c, USBINTR, 0UL);
    owr(c, USBCMD, ord(c, USBCMD) & ~1UL);
    for (k = 0; k < 20 && !(ord(c, USBSTS) & 0x1000UL); k++)
        delay(1);
    owr(c, USBCMD, 2UL);                /* Controller-Reset               */
    for (k = 0; k < 50 && (ord(c, USBCMD) & 2); k++)
        delay(1);
    for (k = 0; k < MEMSZ; k++)
        m[k] = 0;
    for (k = 0; k < 1024; k++)          /* jeder 8. Rahmen: Interrupt-QHs  */
        wl(m + O_FL + 4 * k, (k & 7) ? 1UL : (ph + O_IQH) | 2);
    for (k = 0; k < NIS; k++) {
        wl(m + O_IQH + (k << 7), k + 1 < NIS ? (ph + O_IQH + ((k + 1) << 7)) | 2 : 1UL);
        wl(m + O_IQH + (k << 7) + 8, 0x40000000UL);
        wl(m + O_IQH + (k << 7) + 16, 1UL);
        wl(m + O_IQH + (k << 7) + 20, 1UL);
        is_req[c][k] = 0;
    }
    wl(m + O_DUMMY, 1UL);
    wl(m + O_DUMMY + 4, 1UL);
    wl(m + O_AQH, (ph + O_AQH) | 2);
    wl(m + O_AQH + 4, 0x8000UL);
    wl(m + O_AQH + 16, 1UL);
    wl(m + O_AQH + 20, 1UL);
    for (k = 0; k < NPORT; k++)
        rst_on[c][k] = 0;
    owr(c, CTRLDSSEG, 0UL);
    owr(c, PERLIST, ph + O_FL);
    owr(c, ASYNCLIST, ph + O_AQH);
    owr(c, FRINDEX, 0UL);
    owr(c, USBSTS, 0x3FUL);
    owr(c, USBINTR, irq_on ? 3UL : 0UL);        /* fertig, Fehler        */
    owr(c, USBCMD, 0x00080011UL);       /* 8 Mikrorahmen, periodisch, laufen */
    owr(c, CONFIGFLAG, 1UL);            /* Anschluesse gehoeren EHCI       */
    delay(1);
    if (ctl_ppc[c]) {
        for (k = 0; k < ctl_np[c]; k++)
            owr(c, PORTSC + 4 * k, (ord(c, PORTSC + 4 * k) & ~P_W1C) | 0x1000UL);
        delay(3);
    }
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* Controller vom BIOS holen (USBLEGSUP) -> 1 = BIOS gab ihn nicht her */
static int handoff(unsigned loc, unsigned c)
{
    unsigned e = (unsigned)(rd(c, HCCPARAMS) >> 8) & 0xFF, k, n;
    unsigned long v;

    for (n = 0; e >= 0x40 && n < 8; n++) {
        v = pci_rd(loc, e);
        if ((v & 0xFF) == 1) {
            if (!(v & 0x10000UL))
                return 0;
            pci_wr(loc, e + 3, 1UL, 1);
            for (k = 0; k < 100 && (pci_rd(loc, e) & 0x10000UL); k++)
                delay(1);
            pci_wr(loc, e + 4, 0xE0000000UL, 4);    /* SMI aus, Merker weg */
            return (pci_rd(loc, e) & 0x10000UL) != 0;
        }
        e = (unsigned)(v >> 8) & 0xFF;
    }
    return 0;
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc, i, k, np, c, firq = 0, bios;
    unsigned long v;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if (usbd_find(&usbd)) {
        dputs("  EHCI.SYS: USBD.SYS fehlt (DEVICE=USBD.SYS davor)\n");
        return;
    }
    for (i = 0; nctl < NCTL && (loc = devhlp(DH_PCICLASS, i, 0x0C03, 0)) != 0xFFFF; i++) {
        if (((pci_rd(loc, 8) >> 8) & 0xFF) != 0x20)
            continue;                   /* nicht EHCI                     */
        v = pci_rd(loc, 0x10);
        if ((v & 1) || ((v & 6) == 4 && pci_rd(loc, 0x14)) || !(v & ~0xFFUL))
            continue;                   /* E/A oder ueber 4 GB             */
        c = nctl;
        ctl_bar[c] = v & ~0xFFUL;
        ctl_mm[c] = devhlp(DH_PHYSMAP, (unsigned)(ctl_bar[c] >> 16), 0x1000,
                           (unsigned)ctl_bar[c] & 0xF000);
        if (!ctl_mm[c]) {
            dputs("  EHCI.SYS: kein Platz zum Einblenden der Register\n");
            break;
        }
        ctl_sel[c] = devhlp(DH_DMABUF, 0, MEMSZ, (unsigned)&ctl_phys[c]);
        if (!ctl_sel[c]) {
            dputs("  EHCI.SYS: kein Speicher\n");
            break;
        }
        v = pci_rd(loc, 4);
        pci_wr(loc, 4, ((unsigned)v & 0xFBFF) | 6, 2);  /* Speicher, Busmaster, INTx */
        ctl_base[c] = (unsigned)ctl_bar[c] & 0xFFF;     /* Lage im Fenster */
        ctl_op[c] = (unsigned)rd(c, 0) & 0xFF;          /* CAPLENGTH        */
        ctl_pci[c] = loc;
        ctl_irq[c] = (unsigned)pci_rd(loc, 0x3C) & 0xFF;
        v = rd(c, HCSPARAMS);
        np = (unsigned)v & 15;
        ctl_ppc[c] = (unsigned char)((v & 0x10) != 0);
        if (np > NPORT)
            np = NPORT;
        ctl_np[c] = np;
        bios = handoff(loc, c);
        p = scat(line, "  USB-Host EHCI (PCI ");
        p = hex(p, loc >> 8, 2);
        p = scat(p, ":");
        p = hex(p, (loc >> 3) & 31, 2);
        p = scat(p, ") an ");
        p = hex(p, (unsigned)(ctl_bar[c] >> 16), 4);
        p = hex(p, (unsigned)ctl_bar[c], 4);
        p = scat(p, "h, IRQ ");
        p = udec(p, ctl_irq[c]);
        p = scat(p, ", ");
        p = udec(p, np);
        p = scat(p, " Anschl\x81sse");
        if (bios)
            p = scat(p, " (BIOS gibt ihn nicht frei)");
        scat(p, "\n");
        dputs(line);
        nctl++;
    }
    if (!nctl) {
        dputs("  EHCI.SYS: kein EHCI-Controller gefunden\n");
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
            if (k == c && set_irq(ctl_irq[c] | IRQ_SHARE, e_irq)) {
                firq = 1;
                for (k = 0; k < c; k++)
                    unset_irq(ctl_irq[k]);
                break;
            }
        }
        if (firq)
            dputs("  EHCI.SYS: IRQ belegt, Abfragebetrieb\n");
        else
            irq_on = 1;
    }
    for (c = 0; c < nctl; c++)
        hc_start(c);
    r->status = DRV_OK;                 /* auch wenn USBD einen nicht nimmt */
    for (c = 0; c < nctl; c++) {
        hr.version = USB_DDI_VER;
        hr.size = sizeof(hr);
        idc_self(&hr.ent, 0, hc);
        hr.hc = (unsigned char)c;
        hr.nports = (unsigned char)ctl_np[c];
        hr.kind = HCK_EHCI;
        hr.speeds = 1 << USB_HIGH;
        hr.irq = irq_on ? ctl_irq[c] : 0;
        hr.io = 0;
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
        owr(c, USBINTR, 0UL);
        owr(c, USBCMD, 0UL);
        owr(c, CONFIGFLAG, 0UL);        /* Anschluesse an die Begleiter    */
    }
}

void strategy(void)
{
    struct drv_req __far *r = REQ;      /* REQ gilt nur bis zum Schlafen  */
    unsigned n;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_OTHER, DRVB_PCI, (irq_on ? DRVF_IRQ : 0) | DRVF_DMA |
                     DRVF_SUSPEND, "USB-2.0-Host (EHCI)", 0,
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
