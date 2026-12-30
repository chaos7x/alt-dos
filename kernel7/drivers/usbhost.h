/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - gemeinsame Huelle um die Kartenkerne uhci.h, ohci.h und ehci.h
 * (drivers/chip/), die sich 6.x und 7.x teilen. Davor setzt der Treiber
 *   CHIP    Struktur des Kerns (struct uhci)
 *   K(f)    Name seiner Funktion f (uhci_##f)
 * Hier stehen Auftraege, Fristen und Dauerauftraege; Anschluesse und
 * Einrichten bleiben im Treiber. Hinein in jeden Treiber fuer sich: ein
 * Umweg ueber Zeiger kostet bei jedem Paket mehr als die paar Bytes. */
#ifndef USBHOST_H
#define USBHOST_H
#include "usb.h"
#include "pci.h"

struct host {
    struct usbhc h;                     /* muss vorn stehen */
    struct CHIP c;
    struct usb_xfer x;
    struct usbep *in[USBX_NINT];
};
#define HOST(h)     ((struct host *)(h))

/* usb_xfer nimmt dieselben Stuecke, die auch die Platten benutzen */
_Static_assert(sizeof(struct dmaseg) == sizeof(struct usb_seg) &&
               offsetof(struct dmaseg, len) == offsetof(struct usb_seg, len),
               "dmaseg");
_Static_assert(US_FULL == UX_FULL && US_LOW == UX_LOW && US_HIGH == UX_HIGH, "Tempo");

static int host_poll(struct usbhc *h)
{
    struct host *u = HOST(h);
    uint8_t s = K(irq)(&u->c);
    unsigned k;

    if (s & UI_PORT)
        usb_wake();
    if (!(s & UI_DONE))
        return 0;
    while ((k = K(inext)(&u->c)) < USBX_NINT) {
        struct usbep *e = u->in[k];
        if (u->c.ist == UX_STALL) {     /* bis usb.c ihn beendet */
            usb_halted(e);
            continue;
        }
        if (!u->c.ist)
            usb_report(e, u->c.ilen);
        K(iarm)(&u->c, (uint8_t)k);
    }
    return 1;
}

static int host_done(void *arg)
{
    return K(done)(&((struct host *)arg)->c);
}

/* Bis der Controller nichts mehr davon anfasst; ein toter nie */
static void settle(struct host *u)
{
    unsigned i;
    for (i = 0; i < 20 && !K(still)(&u->c); i++)
        thread_sleep(1);
}

static void fill(struct usb_xfer *x, const struct usbdev *d,
                 const struct usbep *ep, const struct usb_seg *s, unsigned ns)
{
    usbx_begin(x);
    x->addr = d->addr;
    x->speed = d->speed;
    x->mps = ep ? ep->mps : d->mps0;
    if (ep) {
        x->ep = ep->addr;
        x->toggle = ep->toggle;
        x->fast = ep->interval == 1;
    }
    if (d->tt) {
        x->tt = d->tt->addr;
        x->ttport = d->ttport;
    }
    x->seg = s;
    x->nseg = (uint8_t)ns;
}

static int host_xfer(struct usbdev *d, struct usbep *ep, const uint8_t *setup,
                     const struct dmaseg *s, unsigned ns, uint32_t ms)
{
    struct host *u = HOST(d->hc);
    struct usb_xfer *x = &u->x;
    unsigned i;

    fill(x, d, ep, (const struct usb_seg *)s, ns);
    x->setup = setup;
    for (i = 0; K(go)(&u->c, x); i++) {
        if (i == 30)
            return UE_FAIL;
        if (i > 10)
            thread_sleep(1);
    }
    do {
        if (usb_wait(&u->h, host_done, u, ms)) {
            K(halt)(&u->c);
            settle(u);
        }
    } while (K(end)(&u->c));
    if (ep) {
        ep->toggle = x->toggle;
        ep->sent = (uint16_t)x->actual;
    }
    return !x->status ? (int)x->actual :
           x->status == UX_STALL ? UE_STALL : UE_FAIL;
}

static int host_intr(struct usbdev *d, struct usbep *ep, int on)
{
    struct host *u = HOST(d->hc);
    struct usb_seg s = { hal_v2p(ep->buf), ep->len };
    uint32_t f;
    unsigned k, i;

    if (on) {
        fill(&u->x, d, ep, &s, 1);
        for (i = 0; ; i++) {
            f = hal_irq_save();
            k = K(ion)(&u->c, &u->x);
            if (k < USBX_NINT)
                u->in[k] = ep;
            hal_irq_restore(f);
            if (k != USBX_WAIT || i == 20)
                return k < USBX_NINT ? 0 : UE_FAIL;
            thread_sleep(1);
        }
    }
    for (k = 0; k < USBX_NINT && u->in[k] != ep; k++)
        ;
    if (k == USBX_NINT)
        return UE_FAIL;
    f = hal_irq_save();
    ep->toggle = K(ioff)(&u->c, (uint8_t)k);
    u->in[k] = 0;
    hal_irq_restore(f);
    settle(u);
    return 0;
}

/* die Merker heissen in usb.h fast wie im Kern */
static uint32_t upstate(uint16_t v)
{
    return (v & (UP_CONN | UP_ENABLE | UP_CHG)) | (v & UXP_MISC ? UP_MISC : 0) |
           UP_OF(v & UXP_HIGH ? US_HIGH : v & UXP_LOW ? US_LOW : US_FULL);
}
_Static_assert(UXP_CONN == UP_CONN && UXP_ENABLE == UP_ENABLE && UXP_CHG == UP_CHG, "Merker");

#endif
