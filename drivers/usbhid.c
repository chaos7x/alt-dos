/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * USBHID.SYS - USB-Tastatur und USB-Maus (HID, Boot-Protokoll)
 * - AT-DOS 6.7, braucht einen 386, Klassentreiber der USB-DDI 1.0
 *
 * CONFIG.SYS:  DEVICE=USBD.SYS, ein Host-Treiber (UHCI.SYS ...), dann
 *              DEVICE=USBHID.SYS
 *
 * Nimmt HID-Schnittstellen an: Tastaturen im Boot-Protokoll (Unterklasse
 * 01h, Protokoll 1) und alles, was sich als Maus beschreibt, auch
 * Funkempfaenger ohne Boot-Protokoll (6.9). Zeiger, die Stellen statt
 * Schritten melden (Tablett), kennt der Kernel der 6.x nicht. Die Berichte
 * kommen als Dauerauftrag am Interrupt-Endpunkt (USB-DDI UT_INTR); was darin
 * steht, liest seit 6.9 der gemeinsame Kern drivers/chip/hid.h.
 *
 * Tastatur: jede Aenderung geht mit DH_KBDEVENT an den Kernel - Belegung,
 * Sitzungswechsel, Strg+Alt+Entf und die DOS-Boxen sehen dasselbe wie von
 * IRQ 1. USB-Tastaturen wiederholen nicht selbst: der Nachlauf (DH_POLL,
 * jeder Takt) wiederholt die zuletzt gedrueckte Taste mit Verzoegerung und
 * Rate des Kernels (Antwort von DH_KBDEVENT, wie Befehl F3h) und zieht die
 * LEDs nach (SET_REPORT, wenn Num/Feststell/Rollen sich aendern).
 * Maus: DH_MOUEVENT2, mit Rad (6.8); beim ersten Anstecken meldet sich der
 * Treiber mit DH_MOUREG als Maus an. Ist die Beschreibung unbrauchbar,
 * bleibt das Boot-Protokoll.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"
#include "chip/hid.h"

#define NHID        4
#define O_REP       0x000               /* NHID x HR_MAX Byte              */
#define O_LED       0x100               /* LED-Bericht, Beschreibung       */
#define DLEN        0x300               /* ... davon so viel               */

struct hid {
    unsigned short dev;                 /* 0 = frei                       */
    unsigned char  kind;                /* 1 Tastatur, 2 Maus             */
    unsigned char  iface, ledok;
    unsigned char  boot;                /* Maus im Boot-Protokoll          */
    unsigned char  rep;                 /* Taste laut rep_next             */
    unsigned       rep_next;            /* Takt der naechsten Wiederholung */
    struct hid_kbd k;
    struct hid_mouse m;
    struct usb_req ir;
};
static struct hid hd[NHID];
static struct hid_work work;

static struct idc_ent usbd;
static struct usb_call uc;
static struct usb_clreg cr;
static struct usb_req q;
static struct idc_ent self_rep;
static unsigned msel;
static unsigned long mphys;
static unsigned char mou_reg, led_sent = 0xFF;

#define M(o)    ((unsigned char __far *)MK_FP(msel, (o)))

static unsigned ud(unsigned fn, unsigned arg, void __far *p)
{
    uc.fn = fn;
    uc.arg = arg;
    uc.p = p;
    return IDC(&usbd, &uc);
}

/* rq: Bit 8 = Standardanfrage lesen (GET_DESCRIPTOR der Schnittstelle) */
static unsigned ctl(unsigned dev, unsigned rq, unsigned val, unsigned idx, unsigned len)
{
    unsigned char *z = (unsigned char *)&q;
    unsigned i;
    for (i = 0; i < sizeof(q); i++)
        z[i] = 0;
    q.version = USB_DDI_VER;
    q.size = sizeof(q);
    q.dev = dev;
    q.type = UT_CTRL;
    q.flags = UF_NOSLEEP;
    q.len = len;
    q.buf = mphys + O_LED;
    q.setup[0] = 0x21;                  /* Klasse, Schnittstelle          */
    if (rq & 0x100) {
        q.setup[0] = 0x81;
        q.ep = 0x80;
        q.flags |= UF_SHORTOK;
    }
    q.setup[1] = (unsigned char)rq;
    q.setup[2] = (unsigned char)val;
    q.setup[3] = (unsigned char)(val >> 8);
    q.setup[4] = (unsigned char)idx;
    q.setup[6] = (unsigned char)len;
    q.setup[7] = (unsigned char)(len >> 8);
    return ud(UD_XFER, 0, &q);
}

static unsigned key(unsigned sc)
{
    return devhlp(DH_KBDEVENT, 0, sc, 0);
}

/* Scancode aus der Tabelle (Bit 7 = E0), make = 1 druecken */
static void send(unsigned char t, int make)
{
    unsigned sc = t & 0x7F;
    if (!make)
        sc |= 0x80;
    if (t & 0x80)
        sc |= 0xE000;
    key(sc);
}

/* Takte (10 ms) */
static unsigned wait_t(unsigned ms)
{
    return ms < 10 ? 1 : ms / 10;
}

/* melden, was der letzte Bericht geaendert hat (IF aus) */
static void kbd_rep(struct hid *h)
{
    unsigned c;

    while ((c = hid_knext(&h->k)) != 0) {
        if (c == HK_PAUSE) {
            key(0xE1); key(0x1D); key(0x45); key(0xE1); key(0x9D); key(0xC5);
            continue;
        }
        send((unsigned char)c, !(c & HK_UP));
        if (c == h->k.rep)
            h->rep_next = ticks() + wait_t(hid_kdelay((unsigned char)(key(0) >> 8)));
    }
}

/* Tasten aller Maeuse zusammen: die eine hebt das Halten auf der anderen
   nicht auf (der Kernel tut dasselbe zwischen den Treibern) */
static unsigned mbtns(void)
{
    unsigned i, b = 0;
    for (i = 0; i < NHID; i++)
        if (hd[i].dev && hd[i].kind == 2)
            b |= hd[i].m.buttons;
    return b;
}

/* Bericht da (aus dem Interrupt des Host-Treibers, IF aus) */
static unsigned rep(void __far *p)
{
    struct usb_req __far *r = p;
    struct hid *h;
    unsigned char __far *d;
    int w;

    if (r->user >= NHID)
        return 0;
    h = &hd[r->user];
    if (!h->dev || r->status != US_OK)
        return 0;
    d = M(O_REP + r->user * HR_MAX);
    if (h->kind == 1) {
        if (r->actual >= 8 && hid_kput(&h->k, d))
            kbd_rep(h);
    } else if (h->boot ? hid_boot(&h->m, d, r->actual) : hid_report(&h->m, d, r->actual)) {
        w = -h->m.wheel;                /* HID: > 0 vom Benutzer weg       */
        w = w > 15 ? 15 : w < -15 ? -15 : w;
        devhlp(DH_MOUEVENT2, (unsigned)h->m.y, mbtns() | (w << 8), (unsigned)h->m.x);
    }
    return 0;
}

/* Nachlauf, jeder Takt: Wiederholung und LEDs */
static unsigned poll(void __far *p)
{
    unsigned st, i, now = ticks();
    unsigned char led;
    (void)p;
    for (i = 0; i < NHID && !(hd[i].dev && hd[i].kind == 1); i++)
        ;
    if (i == NHID)
        return 0;
    st = key(0);
    for (i = 0; i < NHID; i++) {
        cli();
        if (hd[i].dev && hd[i].k.rep && (int)(now - hd[i].rep_next) >= 0) {
            send(hd[i].k.rep, 1);
            hd[i].rep_next = now + wait_t(hid_kperiod((unsigned char)(st >> 8)));
        }
        sti();
    }
    /* Kernel: 1 Rollen, 2 Num, 4 Feststell -> HID: 1 Num, 2 Feststell, 4 Rollen */
    led = hid_kleds((unsigned char)st);
    if (led != led_sent) {
        for (i = 0; i < NHID; i++)
            if (hd[i].dev && hd[i].kind == 1 && hd[i].ledok) {
                *M(O_LED) = led;
                if (ctl(hd[i].dev, 9, 0x0200, hd[i].iface, 1) == US_BUSY)
                    return 0;           /* spaeter nochmal                 */
            }
        led_sent = led;
    }
    return 0;
}

/* IDC: USBD teilt zu bzw. meldet ab (darf nicht schlafen) */
static unsigned cl(void __far *p)
{
    struct usb_call __far *c = p;
    struct usb_dev __far *d;
    struct usb_req *r;
    struct hid *h;
    unsigned i, k, ep = 0, mps = 0, iv = 10;
    unsigned char *z;

    if (c->fn == CL_DETACH) {
        for (i = 0; i < NHID; i++)
            if (hd[i].dev == c->arg) {
                if (hd[i].kind == 1) {  /* gedrueckte Tasten loslassen     */
                    cli();
                    hid_knone(&hd[i].k);
                    kbd_rep(&hd[i]);
                    sti();
                }
                hd[i].dev = 0;
                if (hd[i].kind == 2 && hd[i].m.buttons)
                    devhlp(DH_MOUEVENT2, 0, mbtns(), 0);    /* Tasten los */
            }
        return 0;
    }
    if (c->fn != CL_ATTACH)
        return 1;
    d = c->p;
    for (k = 0; k < d->nep && k < USB_NEP; k++)
        if (d->ep[k].attr == UT_INTR && (d->ep[k].addr & 0x80)) {
            ep = d->ep[k].addr;
            mps = d->ep[k].mps;
            iv = d->ep[k].interval;
            break;
        }
    if (!ep)
        return 1;
    for (i = 0; i < NHID && hd[i].dev; i++)
        ;
    if (i == NHID)
        return 1;
    h = &hd[i];
    z = (unsigned char *)h;
    for (k = 0; k < sizeof(*h); k++)
        z[k] = 0;
    h->kind = d->sub == 1 && d->proto == 1 ? 1 : 2;
    h->iface = d->iface;
    h->dev = d->dev;
    if (h->kind == 2 && (ctl(h->dev, 0x106, 0x2200, h->iface, DLEN) != US_OK ||
                         !hid_parse(&h->m, &work, M(O_LED), q.actual) || h->m.at)) {
        if (d->sub != 1 || d->proto != 2) {
            h->dev = 0;                 /* keine Maus: Zusatztasten u. a.  */
            return 1;
        }
        h->boot = 1;
        h->m.buttons = 0;
    }
    if (d->sub == 1)                    /* SET_PROTOCOL                    */
        ctl(h->dev, 0x0B, h->kind == 2 && !h->boot, h->iface, 0);
    if (h->kind == 1)
        h->ledok = ctl(h->dev, 0x0A, 0, h->iface, 0) != US_GONE;    /* SET_IDLE 0 */
    r = &h->ir;
    r->version = USB_DDI_VER;
    r->size = sizeof(*r);
    r->dev = h->dev;
    r->type = UT_INTR;
    r->ep = (unsigned char)ep;
    r->flags = UF_SHORTOK;
    k = h->kind == 1 ? 8 : HR_MAX;
    r->len = mps < k ? mps : k;
    r->buf = mphys + O_REP + i * HR_MAX;
    r->interval = iv ? iv : 10;
    r->done.ip = self_rep.ip;
    r->done.cs = self_rep.cs;
    r->done.ds = self_rep.ds;
    r->user = i;
    if (ud(UD_XFER, 0, r) != US_PENDING) {
        h->dev = 0;
        return 1;
    }
    if (h->kind == 2 && !mou_reg) {
        mou_reg = 1;
        devhlp(DH_MOUREG, 0, 3 | 0x400, 0);     /* 3 Tasten, wie PS/2      */
    }
    led_sent = 0xFF;                    /* LEDs neu setzen                 */
    return 0;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if (usbd_find(&usbd)) {
        dputs("  USBHID.SYS: USBD.SYS fehlt (DEVICE=USBD.SYS davor)\n");
        return;
    }
    msel = devhlp(DH_DMABUF, 0, O_LED + DLEN, (unsigned)&mphys);
    if (!msel) {
        dputs("  USBHID.SYS: kein Speicher\n");
        return;
    }
    idc_self(&self_rep, 1, rep);
    devhlp(DH_POLL, 0, fent(2, poll), 1);
    cr.version = USB_DDI_VER;
    cr.size = sizeof(cr);
    idc_self(&cr.ent, 0, cl);
    cr.cls = 3;
    cr.sub = cr.proto = 0xFF;
    cr.vid = cr.pid = 0xFFFF;
    ud(UD_CLREG, 0, &cr);
    dputs("  USB-Tastatur und -Maus (USBHID.SYS)\n");
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_INPUT, DRVB_USB, 0, "USB-Tastatur/-Maus (HID)", 0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
