/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * USBHID.SYS - USB-Tastatur und USB-Maus (HID, Boot-Protokoll)
 * - AT-DOS 6.7, braucht einen 386, Klassentreiber der USB-DDI 1.0
 *
 * CONFIG.SYS:  DEVICE=USBD.SYS, ein Host-Treiber (UHCI.SYS ...), dann
 *              DEVICE=USBHID.SYS
 *
 * Nimmt HID-Schnittstellen mit Boot-Unterklasse (01h) an: Protokoll 1
 * Tastatur, 2 Maus. Schaltet sie aufs Boot-Protokoll (SET_PROTOCOL 0),
 * Tastaturen melden nur Aenderungen (SET_IDLE 0), und liest die Berichte
 * als Dauerauftrag am Interrupt-Endpunkt (USB-DDI UT_INTR).
 *
 * Tastatur: jede Aenderung des 8-Byte-Berichts wird zu Scancodes Satz 1
 * (Druecken/Loslassen, Umschalttasten aus Byte 0) und geht mit
 * DH_KBDEVENT an den Kernel - Belegung, Sitzungswechsel, Strg+Alt+Entf
 * und die DOS-Boxen sehen dasselbe wie von IRQ 1. USB-Tastaturen
 * wiederholen nicht selbst: der Nachlauf (DH_POLL, jeder Takt) wiederholt
 * die zuletzt gedrueckte Taste mit Verzoegerung und Rate des Kernels
 * (Antwort von DH_KBDEVENT, wie Befehl F3h) und zieht die LEDs nach
 * (SET_REPORT, wenn Num/Feststell/Rollen sich aendern).
 * Maus: Tasten und Bewegung des 3-Byte-Berichts mit DH_MOUEVENT; beim
 * ersten Anstecken meldet sich der Treiber mit DH_MOUREG als Maus an.
 * Mausrad (6.8): Im Boot-Bericht fehlt es. Der Treiber liest darum die
 * Berichtsbeschreibung (GET_DESCRIPTOR 22h) und sucht darin Tasten, X, Y und
 * Rad; stehen alle vier als relative Felder im selben Bericht, bleibt die
 * Maus im Berichtsprotokoll, sonst wie bisher im Boot-Protokoll.
 *
 * Eigener Code nach "Device Class Definition for HID 1.11", Anhang B
 * (Boot-Berichte) und den HID Usage Tables (Tastatur-Seite 07h).
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"

#define NHID        4
#define RLEN        8                   /* Bericht der Tastatur            */
#define MLEN        16                  /* Bericht einer Maus hoechstens   */
#define O_REP       0x000               /* NHID x 16 Byte                  */
#define O_LED       0x100               /* LED-Bericht, Beschreibung       */
#define DLEN        0x100               /* ... davon so viel               */

/* HID-Nutzung (Seite 07h, 04h..65h) -> Scancode Satz 1, Bit 7 = E0-Vorsatz */
static const unsigned char u2s[0x66] = {
    0, 0, 0, 0,
    0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23,     /* a-h            */
    0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18, 0x19,     /* i-p            */
    0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D,     /* q-x            */
    0x15, 0x2C,                                         /* y z            */
    0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,     /* 1-0 */
    0x1C, 0x01, 0x0E, 0x0F, 0x39,                       /* Enter Esc BS Tab Leer */
    0x0C, 0x0D, 0x1A, 0x1B, 0x2B, 0x2B, 0x27, 0x28, 0x29, 0x33, 0x34, 0x35,
    0x3A,                                               /* Feststell      */
    0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x57, 0x58, /* F1-F12 */
    0xB7, 0x46, 0x00,                                   /* Druck Rollen Pause */
    0xD2, 0xC7, 0xC9, 0xD3, 0xCF, 0xD1,                 /* Einfg Pos1 BildAuf Entf Ende BildAb */
    0xCD, 0xCB, 0xD0, 0xC8,                             /* rechts links runter hoch */
    0x45, 0xB5, 0x37, 0x4A, 0x4E, 0x9C,                 /* Num / * - + Enter */
    0x4F, 0x50, 0x51, 0x4B, 0x4C, 0x4D, 0x47, 0x48, 0x49, 0x52, 0x53,   /* 1-9 0 , */
    0x56, 0xDD                                          /* <> Anwendung   */
};
/* Umschalttasten (Byte 0, Bit 0..7): Strg Umsch Alt Win links, rechts */
static const unsigned char m2s[8] = { 0x1D, 0x2A, 0x38, 0xDB, 0x9D, 0x36, 0xB8, 0xDC };

/* Felder im Bericht der Maus */
#define F_BTN       0
#define F_X         1
#define F_Y         2
#define F_W         3
#define F_N         4

struct hid {
    unsigned short dev;                 /* 0 = frei                       */
    unsigned char  kind;                /* 1 Tastatur, 2 Maus             */
    unsigned char  iface, ledok;
    unsigned char  last[RLEN];
    unsigned char  rid;                 /* Maus: Nummer des Berichts, 0 = keine */
    unsigned char  fsz[F_N];            /* Felder: Bits (fsz[F_W] 0 = Boot) */
    unsigned short fpos[F_N];           /* ... ab Bit                      */
    struct usb_req ir;
};
static struct hid hd[NHID];

static struct idc_ent usbd;
static struct usb_call uc;
static struct usb_clreg cr;
static struct usb_req q;
static struct idc_ent self_rep;
static unsigned msel;
static unsigned long mphys;
static unsigned char mou_reg, led_sent = 0xFF;
static unsigned char rep_key;           /* Taste fuer die Wiederholung     */
static unsigned rep_next;               /* Takt der naechsten              */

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

/* Feld f des Berichts d, mit Vorzeichen */
static int fld(struct hid *h, unsigned char __far *d, unsigned f)
{
    unsigned p = h->fpos[f], n = h->fsz[f], i, v = 0;
    for (i = 0; i < n; i++, p++)
        if (d[p >> 3] & (1 << (p & 7)))
            v |= 1u << i;
    if (n < 16 && (v & (1u << (n - 1))))
        v |= 0xFFFFu << n;
    return (int)v;
}

/* Berichtsbeschreibung (HID 1.11, 6.2.2) der Laenge n bei O_LED: Felder der
   Maus nach h -> 1 = Tasten, X, Y und Rad gefunden */
static int parse(struct hid *h, unsigned n)
{
    static unsigned us[8];              /* Nutzungen des naechsten Felds   */
    unsigned char __far *d = M(O_LED);
    unsigned i = 0, k, t, l, v, page = 0, size = 0, cnt = 0, nu = 0, umin = 0;
    unsigned pos = 0, f, u, seen = 0;
    unsigned char id = 0;

    while (i < n) {
        t = d[i++];
        l = t & 3;
        if (l == 3)
            l = 4;
        if (t == 0xFE || i + l > n)     /* langes Element, abgeschnitten   */
            break;
        v = l ? d[i] : 0;
        if (l > 1)
            v |= (unsigned)d[i + 1] << 8;
        i += l;
        switch (t & 0xFC) {
        case 0x04: page = v; break;
        case 0x74: size = v; break;
        case 0x94: cnt = v; break;
        case 0x84:                      /* Nummer: neuer Bericht, sie steht */
            id = (unsigned char)v;      /* im ersten Byte                  */
            pos = 8;
            break;
        case 0xA4: case 0xB4:           /* Push/Pop: hat keine Maus        */
            return 0;
        case 0x08:
            if (nu < 8)
                us[nu++] = v;
            break;
        case 0x18: umin = v; break;
        case 0x80:                      /* Input                           */
            for (k = 0; k < cnt && !(v & 1); k++) {
                u = nu ? us[k < nu ? k : nu - 1] : umin + k;
                f = page == 9 && u == 1 ? F_BTN : page != 1 ? F_N :
                    u == 0x30 ? F_X : u == 0x31 ? F_Y : u == 0x38 ? F_W : F_N;
                if (f == F_N || (seen & (1 << f)) || (seen && id != h->rid))
                    continue;
                if (f != F_BTN && (!(v & 4) || size < 2 || size > 16))
                    return 0;           /* nicht relativ                   */
                h->rid = id;
                h->fpos[f] = pos + k * size;
                h->fsz[f] = (unsigned char)(f == F_BTN ? cnt < 3 ? cnt : 3 : size);
                if (h->fpos[f] + h->fsz[f] > MLEN * 8)
                    return 0;
                seen |= 1 << f;
            }
            pos += cnt * size;
            /* fallthrough */
        case 0x90: case 0xB0: case 0xA0: case 0xC0:     /* Hauptelemente   */
            nu = umin = 0;
            break;
        }
    }
    return seen == 15;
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

static int has(unsigned char __far *r, unsigned char u)
{
    unsigned i;
    for (i = 2; i < 8; i++)
        if (r[i] == u)
            return 1;
    return 0;
}

/* Takte (10 ms) bis zur ersten bzw. naechsten Wiederholung */
static unsigned rate_t(unsigned v, int del)
{
    if (del)                            /* 250/500/750/1000 ms             */
        return (((v >> 5) & 3) + 1) * 25;
    /* Periode = (8 + A) * 2^B * 4,17 ms (wie die AT-Tastatur) */
    return ((8 + (v & 7)) * (1u << ((v >> 3) & 3)) * 417u) / 1000u;
}

/* neuer Tastaturbericht r gegen den alten o */
static void kbd_rep(struct hid *h, unsigned char __far *r)
{
    unsigned char *o = h->last;
    unsigned i, u, b;

    if (r[2] == 1)                      /* zu viele Tasten (Rollover)      */
        return;
    for (b = 0; b < 8; b++)             /* Umschalttasten                  */
        if ((r[0] ^ o[0]) & (1 << b))
            send(m2s[b], (r[0] >> b) & 1);
    for (i = 2; i < 8; i++) {           /* losgelassen                     */
        u = o[i];
        if (u >= 4 && u < 0x66 && !has(r, (unsigned char)u) && u != 0x48)
            send(u2s[u], 0);
        if (u == rep_key && !has(r, (unsigned char)u))
            rep_key = 0;
    }
    for (i = 2; i < 8; i++) {           /* neu gedrueckt                   */
        u = r[i];
        if (u < 4 || u >= 0x66)
            continue;
        for (b = 2; b < 8 && o[b] != u; b++)
            ;
        if (b < 8)
            continue;
        if (u == 0x48) {                /* Pause: E1 1D 45 E1 9D C5        */
            key(0xE1); key(0x1D); key(0x45); key(0xE1); key(0x9D); key(0xC5);
            continue;
        }
        if (!u2s[u])
            continue;
        send(u2s[u], 1);
        if (u != 0x39 && u != 0x47 && u != 0x53) {  /* Feststell/Rollen/Num nicht */
            rep_key = (unsigned char)u;
            rep_next = ticks() + rate_t(key(0) >> 8, 1);
        }
    }
    for (i = 0; i < RLEN; i++)
        o[i] = r[i];
}

/* Bericht da (aus dem Interrupt des Host-Treibers, IF aus) */
static unsigned rep(void __far *p)
{
    struct usb_req __far *r = p;
    struct hid *h;
    unsigned char __far *d;
    int dx, dy, w;

    if (r->user >= NHID)
        return 0;
    h = &hd[r->user];
    if (!h->dev || r->status != US_OK)
        return 0;
    d = M(O_REP + r->user * 16);
    if (h->kind == 1) {
        if (r->actual >= 8)
            kbd_rep(h, d);
    } else if (h->fsz[F_W]) {           /* Berichtsprotokoll, mit Rad      */
        for (dx = r->actual; dx < MLEN; dx++)
            d[dx] = 0;
        if (h->rid && d[0] != h->rid)
            return 0;
        w = -fld(h, d, F_W);            /* HID: > 0 vom Benutzer weg       */
        w = w > 15 ? 15 : w < -15 ? -15 : w;
        devhlp(DH_MOUEVENT2, (unsigned)fld(h, d, F_Y),
               fld(h, d, F_BTN) & ((1 << h->fsz[F_BTN]) - 1) | (w << 8),
               (unsigned)fld(h, d, F_X));
    } else if (r->actual >= 3) {
        dx = (signed char)d[1];
        dy = (signed char)d[2];
        devhlp(DH_MOUEVENT, (unsigned)dy, d[0] & 7, (unsigned)dx);
    }
    return 0;
}

/* Nachlauf, jeder Takt: Wiederholung und LEDs */
static unsigned poll(void __far *p)
{
    unsigned st, i, v, now = ticks();
    unsigned char led;
    (void)p;
    for (i = 0; i < NHID && !(hd[i].dev && hd[i].kind == 1); i++)
        ;
    if (i == NHID)
        return 0;
    st = key(0);
    if (rep_key && (int)(now - rep_next) >= 0) {
        cli();
        if (rep_key)
            send(u2s[rep_key], 1);
        sti();
        v = rate_t(st >> 8, 0);
        rep_next = now + (v ? v : 1);
    }
    /* Kernel: 1 Rollen, 2 Num, 4 Feststell -> HID: 1 Num, 2 Feststell, 4 Rollen */
    led = (unsigned char)(((st & 2) ? 1 : 0) | ((st & 4) ? 2 : 0) | ((st & 1) ? 4 : 0));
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
                    for (k = 0; k < 8; k++)
                        if (hd[i].last[0] & (1 << k))
                            send(m2s[k], 0);
                    sti();
                    rep_key = 0;
                }
                hd[i].dev = 0;
            }
        return 0;
    }
    if (c->fn != CL_ATTACH)
        return 1;
    d = c->p;
    if (d->sub != 1 || (d->proto != 1 && d->proto != 2))
        return 1;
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
    h->kind = d->proto;
    h->iface = d->iface;
    h->dev = d->dev;
    if (h->kind == 2 && (ctl(h->dev, 0x106, 0x2200, h->iface, DLEN) != US_OK ||
                         !parse(h, q.actual)))
        h->fsz[F_W] = 0;
    ctl(h->dev, 0x0B, h->fsz[F_W] ? 1 : 0, h->iface, 0);    /* SET_PROTOCOL */
    if (h->kind == 1)
        h->ledok = ctl(h->dev, 0x0A, 0, h->iface, 0) != US_GONE;    /* SET_IDLE 0 */
    r = &h->ir;
    r->version = USB_DDI_VER;
    r->size = sizeof(*r);
    r->dev = h->dev;
    r->type = UT_INTR;
    r->ep = (unsigned char)ep;
    r->flags = UF_SHORTOK;
    k = h->fsz[F_W] ? MLEN : RLEN;
    r->len = mps < k ? mps : k;
    r->buf = mphys + O_REP + i * 16;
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
    msel = devhlp(DH_DMABUF, 0, 0x200, (unsigned)&mphys);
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
