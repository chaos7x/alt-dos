/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OHCI.SYS - Host-Treiber fuer OHCI-Controller (SiS, ALi, OPTi, NEC,
 * Apple, QEMU pci-ohci) - AT-DOS 6.7, braucht einen 386, USB-DDI 1.0
 * (include/usbddi.h, docs/USB.md)
 *
 * CONFIG.SYS:  DEVICE=USBD.SYS
 *              DEVICE=OHCI.SYS [/NOIRQ]
 *              DEVICE=USBSTOR.SYS, DEVICE=USBHID.SYS
 *
 * Wie UHCI.SYS kennt der Treiber nur seinen Controller: Uebertragungen
 * und die Anschluesse des Root-Hubs; Geraete meldet USBD.SYS an.
 *
 * Aufbau (nach der OpenHCI-Beschreibung 1.0a - eigener Code): Register
 * im Speicher (BAR 0, DH_PHYSMAP), HCCA mit 32 Zeigern fuer die
 * Interrupt-Liste. Je ein Endpunkt-Deskriptor (ED) fuer Steuer- und
 * Massenauftraege, die fuer jeden Auftrag neu beschrieben werden (einer
 * zur Zeit je Controller); jeder vierte Rahmen laeuft durch NIS
 * Interrupt-EDs fuer die Dauerauftraege. Fertig ist ein Auftrag, wenn
 * der Kopf des ED auf dem leeren Schluss-TD steht oder der ED anhaelt.
 * Kurze Pakete: TDs ohne "Rounding" -> der Controller meldet Data
 * Underrun und haelt den ED an; das gilt als kurzes Paket (wie Linux).
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"

/* Register (OpenHCI 1.0a, Kap. 7) */
#define HCREV       0x00
#define HCCTL       0x04                /* CBSR 3, PLE 4, IE 8, CLE 10h, BLE 20h,
                                           HCFS C0h (0 Reset, 80h laeuft), IR 100h */
#define HCCMD       0x08                /* HCR 1, CLF 2, BLF 4, OCR 8      */
#define HCISTS      0x0C                /* WDH 2, SF 4, UE 10h, RHSC 40h   */
#define HCIEN       0x10                /* MIE 80000000h                   */
#define HCIDIS      0x14
#define HCHCCA      0x18
#define HCCTLHEAD   0x20
#define HCCTLCUR    0x24
#define HCBLKHEAD   0x28
#define HCBLKCUR    0x2C
#define HCFMINT     0x34
#define HCPERST     0x40
#define HCLSTH      0x44
#define HCRHA       0x48                /* NDP FFh, NPS 200h, POTPGT << 24 */
#define HCRHB       0x4C
#define HCRHS       0x50                /* LPSC 10000h: Strom fuer alle    */
#define HCPORT      0x54                /* + 4 * n                         */
/* Anschluss lesen: CCS 1, PES 2, POCI 8, PRS 10h, PPS 100h, LSDA 200h,
   CSC 10000h, PESC 20000h ... PRSC 100000h;
   schreiben: 1 aus, 2 an, 10h Reset, 100h Strom, ab 10000h Merker loeschen */

/* Felder */
#define ED_K        0x4000UL            /* ueberspringen                   */
#define ED_LS       0x2000UL
#define ED_H        1UL                 /* HeadP: angehalten               */
#define ED_C        2UL                 /* HeadP: Datenumschaltbit         */
#define TD_DP_SETUP 0x00000000UL
#define TD_DP_OUT   0x00080000UL
#define TD_DP_IN    0x00100000UL
#define TD_DI_NONE  0x00E00000UL        /* kein Interrupt                  */
#define TD_T0       0x02000000UL        /* DATA0 fest                      */
#define TD_T1       0x03000000UL        /* DATA1 fest                      */
#define TD_CCNONE   0xF0000000UL        /* noch nicht bearbeitet           */
#define CC(w)       ((unsigned)((w) >> 28))
#define CC_STALL    4
#define CC_UNDERRUN 9

/* Lage im DMA-Speicher eines Controllers (1 Seite) */
#define O_HCCA      0x000               /* 256 Byte                       */
#define O_CED       0x100               /* Steuer-ED                       */
#define O_BED       0x110               /* Massen-ED                       */
#define NIS         8
#define NFAST       2                   /* davon die letzten in jedem Rahmen
                                           (interval = 1), sonst jeder 4.  */
#define O_IED       0x120               /* NIS EDs zu 16 Byte              */
#define O_SETUP     0x1A0
#define O_ITD       0x200               /* NIS x 2 TDs zu 16 Byte          */
#define O_TD        0x300
#define NTD         48                  /* allgemeine TDs (Schluss-TD dazu) */
#define MEMSZ       0x1000

#define NCTL        4
#define EV(c)       (0x40 + (c))

static unsigned ctl_mm[NCTL], ctl_sel[NCTL], ctl_irq[NCTL], ctl_np[NCTL], ctl_pci[NCTL];
static unsigned long ctl_phys[NCTL], ctl_bar[NCTL];
static unsigned char ctl_bus[NCTL], ctl_busy[NCTL];
static struct usb_req __far *is_req[NCTL][NIS];
static unsigned char is_tail[NCTL][NIS];
static unsigned nctl;
static volatile unsigned char irq_on;
static struct idc_ent usbd;
static struct usb_call uc;
static struct usb_hcreg hr;

/* gerade benutzter Controller */
static unsigned cc;
static unsigned long xgot;
static unsigned char sleep_ok;
static char line[100];

#define MEM         ((unsigned char __far *)MK_FP(ctl_sel[cc], 0))
#define MEMC(c)     ((unsigned char __far *)MK_FP(ctl_sel[c], 0))
#define PH(o)       (ctl_phys[cc] + (o))
#define TDP(i)      (MEM + O_TD + ((i) << 4))
#define REG(c, r)   ((unsigned char __far *)MK_FP(ctl_mm[c], r))
#define rd(c, r)    rd32(REG(c, r))
#define wr(c, r, v) wl(REG(c, r), v)

/* ED-Kopfwort: Adresse, Endpunkt, Richtung aus dem TD, Tempo, Paketgroesse */
static unsigned long ed_w0(struct usb_req __far *r, unsigned ep)
{
    return r->addr | ((unsigned long)(ep & 15) << 7) |
           (r->speed == USB_LOW ? ED_LS : 0) | ((unsigned long)r->mps << 16);
}

/* Interrupt-TD des Platzes k (Schluss-TD bleibt leer) stellen (IF aus) */
static void intr_arm(unsigned c, unsigned k)
{
    struct usb_req __far *r = is_req[c][k];
    unsigned char __far *m = MEMC(c);
    unsigned t = is_tail[c][k], o = t ^ 1, l = r->len;
    unsigned char __far *td = m + O_ITD + (k << 5) + (t << 4);
    unsigned long pt = ctl_phys[c] + O_ITD + (k << 5);

    if (l > r->mps)
        l = r->mps;
    wl(td + 4, r->buf);
    wl(td + 8, pt + (o << 4));
    wl(td + 12, r->buf + l - 1);
    /* DI 0, Umschaltbit aus dem ED; Bit 18: kurze Pakete sind kein Fehler
       (sonst haelt das ED an und CBP zaehlt nicht ueberall mit)          */
    wl(td, TD_CCNONE | TD_DP_IN | 0x40000UL);
    wl(m + O_ITD + (k << 5) + (o << 4) + 8, 0UL);
    is_tail[c][k] = (unsigned char)o;
    wl(m + O_IED + (k << 4) + 4, pt + (o << 4));    /* TailP              */
}

/* fertige Dauerauftraege von Controller c melden und neu stellen (IF aus) */
static void intr_done(unsigned c)
{
    unsigned k, cd;
    unsigned long hp, w, cbp;
    unsigned char __far *m = MEMC(c), __far *ed, __far *td;
    struct usb_req __far *r;
    unsigned ip, cs, ds;

    for (k = 0; k < NIS; k++) {
        if (!(r = is_req[c][k]))
            continue;
        ed = m + O_IED + (k << 4);
        hp = rd32(ed + 8);
        if ((hp & ~15UL) != rd32(ed + 4) && !(hp & ED_H))
            continue;                   /* laeuft noch                    */
        td = m + O_ITD + (k << 5) + ((is_tail[c][k] ^ 1) << 4);
        w = rd32(td);
        cd = CC(w);
        cbp = rd32(td + 4);
        r->toggle = (unsigned char)((hp & ED_C) ? 1 : 0);
        if (cd == 0 || cd == CC_UNDERRUN) {
            r->status = US_OK;
            r->actual = cbp ? (unsigned)(cbp - r->buf) : r->len < r->mps ? r->len : r->mps;
        } else {                        /* Fehler: Auftrag endet           */
            r->status = cd == CC_STALL ? US_STALL : US_ERR;
            r->actual = 0;
            is_req[c][k] = 0;
            wl(ed, rd32(ed) | ED_K);
        }
        if (hp & ED_H)                  /* Anhalten aufheben, Bit bleibt  */
            wl(ed + 8, hp & ~ED_H);
        ip = r->done.ip;
        cs = r->done.cs;
        ds = r->done.ds;
        if (cs)
            idc_call(cs, ip, ds, FP_SEG(r), FP_OFF(r));
        if (is_req[c][k] == r)          /* nicht abgebrochen: neu stellen  */
            intr_arm(c, k);
    }
}

static void o_irq(unsigned n)
{
    unsigned c;
    unsigned long s;
    for (c = 0; c < nctl; c++)
        if (ctl_irq[c] == n && (s = rd(c, HCISTS) & rd(c, HCIEN) & 0x7FUL) != 0) {
            wr(c, HCISTS, s);
            intr_done(c);
            proc_run(EV(c));
        }
}

/* TD i (naechster ist i + 1), Steuerwort, Puffer, Laenge */
static unsigned td_len[NTD];
static unsigned long td_buf[NTD];
static unsigned char tog_out;           /* Umschaltbit nach run()         */

static void td_set(unsigned i, unsigned long fl, unsigned long buf, unsigned len)
{
    unsigned char __far *t = TDP(i);
    td_len[i] = len;
    td_buf[i] = buf;
    wl(t, fl | TD_CCNONE);
    wl(t + 4, len ? buf : 0UL);
    wl(t + 8, PH(O_TD + ((i + 1) << 4)));
    wl(t + 12, len ? buf + len - 1 : 0UL);
}

/* TDs 0..n-1 am ED o (Schluss-TD n) laufen lassen, cmdbit = CLF/BLF,
   tog = Umschaltbit fuer TDs ohne festes (Massen).
   0 = fertig, 1 = kurzes Paket, 2 = STALL, 3 = Fehler, 4 = Zeit um.
   xgot += Bytes bis zum ersten offenen TD, tog_out = Bit danach. */
static int run(unsigned o, unsigned n, unsigned cmdbit, unsigned lim, unsigned long w0,
               unsigned tog)
{
    unsigned char __far *ed = MEM + o;
    unsigned long hp, tail = PH(O_TD + (n << 4)), cbp, p0 = 0;
    unsigned t0 = ticks(), i, cd;
    int rc;

    wl(TDP(n), 0UL);
    wl(TDP(n) + 8, 0UL);
    wl(ed, w0 | ED_K);
    wl(ed + 4, tail);
    wl(ed + 8, PH(O_TD) | (tog ? ED_C : 0));
    wl(ed, w0);
    wr(cc, HCCMD, (unsigned long)cmdbit);
    for (;;) {
        cli();
        hp = rd32(ed + 8);
        if ((hp & ~15UL) == tail || (hp & ED_H)) {
            sti();
            rc = 0;
            break;
        }
        if (irq_on && sleep_ok)
            proc_block(EV(cc), 2);      /* kehrt mit STI zurueck          */
        else {
            sti();
            if (!irq_on)
                intr_done(cc);          /* Dauerauftraege nebenher         */
        }
        /* die Frist gilt ab dem letzten Paket: langsame Drucker */
        cbp = (hp & ~15UL) + rd32(TDP((unsigned)((hp & ~15UL) - PH(O_TD)) >> 4) + 4);
        if (cbp != p0) {
            p0 = cbp;
            t0 = ticks();
        }
        if ((unsigned)(ticks() - t0) > lim) {
            rc = 4;
            break;
        }
    }
    wl(ed, w0 | ED_K);                  /* Reste nicht mehr anfassen      */
    if (rc == 4)
        spin(1);                        /* laufender Rahmen ist durch      */
    for (i = 0; i < n; i++) {
        cd = CC(rd32(TDP(i)));
        cbp = rd32(TDP(i) + 4);
        if (cd >= 14) {                 /* nicht fertig: was von ihm schon */
            if (cbp > td_buf[i] && cbp < td_buf[i] + td_len[i])
                xgot += cbp - td_buf[i];    /* uebertragen ist, zaehlt (das
                                           Umschaltbit steht auch danach) */
            break;
        }
        if (cd == 0 || cd == CC_UNDERRUN) {
            xgot += cbp ? cbp - td_buf[i] : td_len[i];
            if (cd == CC_UNDERRUN) {
                rc = 1;
                break;
            }
        } else {
            rc = cd == CC_STALL ? 2 : 3;
            break;
        }
    }
    hp = rd32(ed + 8);
    tog_out = (unsigned char)((hp & ED_C) ? 1 : 0);
    wl(ed + 8, tail | (hp & ED_C));     /* Kopf auf den Schluss, Anhalten weg */
    return rc;
}

static unsigned code(int rc)
{
    return rc <= 1 ? US_OK : rc == 2 ? US_STALL : rc == 3 ? US_ERR : US_TIMEOUT;
}

/* Steuerauftrag: Setup, Daten (ein TD je Seitenpaar), Status */
static unsigned ctrl(struct usb_req __far *r)
{
    unsigned char __far *s = MEM + O_SETUP;
    unsigned n = 1, off = 0, l, in = r->setup[0] & 0x80, len = r->len, k, tg = 1;
    unsigned lim = r->timeout ? r->timeout : 100;
    unsigned long w0 = ed_w0(r, 0), dp = in ? TD_DP_IN : TD_DP_OUT, ph;
    int rc;

    for (k = 0; k < 8; k++)
        s[k] = r->setup[k];
    td_set(0, TD_DP_SETUP | TD_T0 | TD_DI_NONE, PH(O_SETUP), 8);
    while (off < len && n < NTD - 2) {
        ph = r->buf + off;
        l = 0x2000 - ((unsigned)ph & 0xFFF);
        if (l > len - off)
            l = len - off;
        else
            l -= l % r->mps;
        td_set(n, dp | (tg ? TD_T1 : TD_T0) | TD_DI_NONE, ph, l);
        tg ^= ((l + r->mps - 1) / r->mps) & 1;
        n++;
        off += l;
    }
    /* Status: andere Richtung, DATA1 */
    td_set(n, (in && len ? TD_DP_OUT : TD_DP_IN) | TD_T1, 0, 0);
    xgot = 0;
    rc = run(O_CED, n + 1, 2, lim, w0, 0);
    if (rc > 1)
        return code(rc);
    if (rc == 1) {                      /* kurz: Status nachholen          */
        td_set(0, (in ? TD_DP_OUT : TD_DP_IN) | TD_T1, 0, 0);
        k = (unsigned)xgot;
        rc = run(O_CED, 1, 2, lim, w0, 0);
        xgot = k + 8;
        if (rc > 1)
            return code(rc);
    }
    r->actual = (unsigned)(xgot - 8);
    return US_OK;
}

/* Massenauftrag; Umschaltbit traegt der ED (r->toggle) */
static unsigned bulk(struct usb_req __far *r)
{
    unsigned n = 0, l, len = r->len, mps = r->mps;
    unsigned long ph = r->buf, dp = (r->ep & 0x80) ? TD_DP_IN : TD_DP_OUT;
    unsigned lim = r->timeout ? r->timeout : 500;
    int rc;

    if (!len)
        return US_OK;
    while (len && n < NTD - 1) {
        l = 0x2000 - ((unsigned)ph & 0xFFF);
        if (l >= len)
            l = len;
        else
            l -= l % mps;
        td_set(n, dp | (len == l ? 0 : TD_DI_NONE), ph, l);
        n++;
        ph += l;
        len -= l;
    }
    if (len)
        return US_BAD;                  /* zu gross fuer einen Lauf       */
    xgot = 0;
    rc = run(O_BED, n, 4, lim, ed_w0(r, r->ep), r->toggle);
    r->actual = (unsigned)xgot;
    r->toggle = tog_out;
    return code(rc);
}

/* Dauerauftrag in einen freien Platz der Interrupt-Liste */
static unsigned intr_start(unsigned c, struct usb_req __far *r)
{
    unsigned k;
    unsigned char __far *ed;
    unsigned long pt;

    for (k = r->interval == 1 ? NIS - NFAST : 0; k < NIS && is_req[c][k]; k++)
        ;
    if (k == NIS)                       /* schnelle Plaetze belegt        */
        for (k = 0; k < NIS && is_req[c][k]; k++)
            ;
    if (k == NIS)
        return US_NOMEM;
    if (!r->len || !(r->ep & 0x80))
        return US_BAD;                  /* nur IN                         */
    ed = MEMC(c) + O_IED + (k << 4);
    pt = ctl_phys[c] + O_ITD + (k << 5);
    cli();
    is_req[c][k] = r;
    is_tail[c][k] = 0;
    wl(ed, ed_w0(r, r->ep) | ED_K);
    wl(ed + 4, pt);
    wl(ed + 8, pt | (r->toggle ? ED_C : 0));
    intr_arm(c, k);
    wl(ed, ed_w0(r, r->ep));
    sti();
    return US_PENDING;
}

static void intr_stop(unsigned c, struct usb_req __far *r)
{
    unsigned k;
    unsigned char __far *ed;
    cli();
    for (k = 0; k < NIS; k++)
        if (is_req[c][k] == r) {
            ed = MEMC(c) + O_IED + (k << 4);
            wl(ed, rd32(ed) | ED_K);
            is_req[c][k] = 0;
            r->toggle = (unsigned char)((rd32(ed + 8) & ED_C) ? 1 : 0);
        }
    sti();
    spin(1);                            /* laufender Rahmen ist durch      */
}

/* Anschluss: den Reset (10 ms) haelt der Controller selbst */
static unsigned port_op(unsigned c, unsigned n, unsigned op)
{
    unsigned p = HCPORT + 4 * n, r = 0;
    unsigned long s;

    if (n >= ctl_np[c])
        return 0;
    if (op == PO_RESET)
        wr(c, p, 0x10UL);
    else if (op == PO_DISABLE)
        wr(c, p, 0x01UL);
    else if (op == PO_CLRCHG)
        wr(c, p, 0x001F0000UL);
    s = rd(c, p);
    if ((s & 0x00100000UL) && !(s & 0x10))
        wr(c, p, 0x00100000UL);         /* Reset fertig: Merker weg        */
    if (s & 1)
        r |= UP_CONN;
    if (s & 2)
        r |= UP_ENABLE;
    if (s & 0x00010000UL)
        r |= UP_CHG;
    if (s & 0x200)
        r |= UP_LOW;
    if (s & 0x10)
        r |= UP_RESET;
    if (s & 8)
        r |= UP_OVERCUR;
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
    unsigned long ph = ctl_phys[c], fi, v;

    v = rd(c, HCCTL);
    if (v & 0x100) {                    /* BIOS (SMM) hat ihn: abgeben lassen */
        wr(c, HCCMD, 8UL);
        for (k = 0; k < 100 && (rd(c, HCCTL) & 0x100); k++)
            delay(1);
    } else if ((v & 0xC0) && (v & 0xC0) != 0x80) {
        wr(c, HCCTL, 0x40UL);           /* aus dem Schlaf: Resume          */
        delay(3);
    }
    wr(c, HCIDIS, 0xC000007FUL);
    fi = rd(c, HCFMINT) & 0x3FFF;
    if (fi < 11000 || fi > 13000)
        fi = 11999;
    wr(c, HCCMD, 1UL);                  /* Controller-Reset (unter 10 us)  */
    for (k = 0; k < 1000 && (rd(c, HCCMD) & 1); k++)
        ;
    for (k = 0; k < MEMSZ; k++)
        m[k] = 0;
    for (k = 0; k < 32; k++)            /* jeder 4. Rahmen: alle EDs       */
        wl(m + O_HCCA + 4 * k, ph + O_IED + ((k & 3) ? (NIS - NFAST) << 4 : 0));
    for (k = 0; k < NIS; k++) {
        wl(m + O_IED + (k << 4), ED_K);
        if (k + 1 < NIS)
            wl(m + O_IED + (k << 4) + 12, ph + O_IED + ((k + 1) << 4));
        is_req[c][k] = 0;
    }
    wl(m + O_CED, ED_K);
    wl(m + O_BED, ED_K);
    wr(c, HCHCCA, ph + O_HCCA);
    wr(c, HCCTLHEAD, ph + O_CED);
    wr(c, HCBLKHEAD, ph + O_BED);
    wr(c, HCCTLCUR, 0UL);
    wr(c, HCBLKCUR, 0UL);
    k = (unsigned)fi;
    wr(c, HCFMINT, fi | ((unsigned long)((k - 210) / 7 * 6) << 16) | 0x80000000UL);
    wr(c, HCPERST, (unsigned long)(k - k / 10));
    wr(c, HCLSTH, 0x628UL);
    wr(c, HCISTS, 0x7FUL);
    if (irq_on)
        wr(c, HCIEN, 0x80000002UL);     /* MIE, WDH                        */
    wr(c, HCCTL, 0x80UL | 0x3C | 3);    /* laufen, Listen an, 4:1         */
    v = rd(c, HCRHA);
    if (!(v & 0x200)) {                 /* Strom schalten                  */
        wr(c, HCRHS, 0x10000UL);
        for (k = 0; k < ctl_np[c]; k++)
            wr(c, HCPORT + 4 * k, 0x100UL);
        delay((unsigned)(v >> 24) / 5 + 2);     /* POTPGT * 2 ms          */
    }
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc, i, k, np, c, firq = 0;
    unsigned long v;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if (usbd_find(&usbd)) {
        dputs("  OHCI.SYS: USBD.SYS fehlt (DEVICE=USBD.SYS davor)\n");
        return;
    }
    for (i = 0; nctl < NCTL && (loc = devhlp(DH_PCICLASS, i, 0x0C03, 0)) != 0xFFFF; i++) {
        if (((pci_rd(loc, 8) >> 8) & 0xFF) != 0x10)
            continue;                   /* nicht OHCI                     */
        v = pci_rd(loc, 0x10);
        if ((v & 1) || ((v & 6) == 4 && pci_rd(loc, 0x14)) || !(v & ~0xFFFUL))
            continue;                   /* E/A oder ueber 4 GB             */
        c = nctl;
        ctl_bar[c] = v & ~0xFFFUL;
        ctl_mm[c] = devhlp(DH_PHYSMAP, (unsigned)(ctl_bar[c] >> 16), 0x1000,
                           (unsigned)ctl_bar[c]);
        if (!ctl_mm[c]) {
            dputs("  OHCI.SYS: kein Platz zum Einblenden der Register\n");
            break;
        }
        ctl_sel[c] = devhlp(DH_DMABUF, 0, MEMSZ, (unsigned)&ctl_phys[c]);
        if (!ctl_sel[c]) {
            dputs("  OHCI.SYS: kein Speicher\n");
            break;
        }
        v = pci_rd(loc, 4);
        pci_wr(loc, 4, ((unsigned)v & 0xFBFF) | 6, 2);  /* Speicher, Busmaster, INTx */
        ctl_pci[c] = loc;
        ctl_irq[c] = (unsigned)pci_rd(loc, 0x3C) & 0xFF;
        np = (unsigned)rd(c, HCRHA) & 0xFF;
        if (np > 8)
            np = 8;
        ctl_np[c] = np;
        p = scat(line, "  USB-Host OHCI (PCI ");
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
        if (rd(c, HCCTL) & 0x100)
            p = scat(p, " (vom BIOS \x81" "bernommen)");
        scat(p, "\n");
        dputs(line);
        nctl++;
    }
    if (!nctl) {
        dputs("  OHCI.SYS: kein OHCI-Controller gefunden\n");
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
            if (k == c && set_irq(ctl_irq[c] | IRQ_SHARE, o_irq)) {
                firq = 1;
                for (k = 0; k < c; k++)
                    unset_irq(ctl_irq[k]);
                break;
            }
        }
        if (firq)
            dputs("  OHCI.SYS: IRQ belegt, Abfragebetrieb\n");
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
        hr.kind = HCK_OHCI;
        hr.speeds = (1 << USB_FULL) | (1 << USB_LOW);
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
        wr(c, HCIDIS, 0xC000007FUL);
        wr(c, HCCTL, 0UL);              /* Reset-Zustand: Bus still        */
    }
}

void strategy(void)
{
    struct drv_req __far *r = REQ;      /* REQ gilt nur bis zum Schlafen  */
    unsigned n;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_OTHER, DRVB_PCI, (irq_on ? DRVF_IRQ : 0) | DRVF_DMA |
                     DRVF_SUSPEND, "USB-Host (OHCI)", 0,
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
