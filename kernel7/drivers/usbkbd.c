/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - USB-Tastaturen im Boot-Protokoll (HID 1.11, Anhang B)
 *
 * Jeder Bericht nennt alle gedrueckten Tasten. Verglichen mit dem vorigen
 * werden daraus Tastencodes, wie sie der 8042 liefert (drivers/chip/hid.h,
 * gemeinsam mit der 6.x; kbd.c): Belegung und Systemtasten gelten so fuer
 * beide Arten. Die Wiederholung macht bei USB der Rechner. */
#include "usb.h"
#include "../../drivers/chip/hid.h"

struct hid {
    struct timer t;                     /* muss vorn stehen */
    struct hid *next;
    struct usbdev *d;
    struct usbif *f;
    struct hid_kbd k;
    uint8_t *buf;
};
static struct hid *all;
static uint8_t sent = 0xFF;

static void repeat(struct timer *t)
{
    struct hid *k = (struct hid *)t;
    if (!k->k.rep)
        return;
    kbd_event(k->k.rep, 0);
    timer_set(t, hal_clock() + hal_ms(hid_kperiod(kbd_rate)));
}

/* k->k hat einen Bericht; Interrupts aus */
static void report(struct hid *k)
{
    uint8_t old = k->k.rep;
    uint16_t c;

    while ((c = hid_knext(&k->k)) != 0)
        if (c != HK_PAUSE)
            kbd_event((uint8_t)c, (c & HK_UP) != 0);
    if (!k->k.rep)
        timer_cancel(&k->t);
    else if (k->k.rep != old)
        timer_set(&k->t, hal_clock() + hal_ms(hid_kdelay(kbd_rate)));
}

static void kbd_irq(struct usbep *e, int n)
{
    struct hid *k = e->arg;
    if (n >= 8 && hid_kput(&k->k, e->buf))
        report(k);
}

static int kbd_attach(struct usbdev *d, struct usbif *f)
{
    struct usbep *e = &d->ep[f->ep];
    struct hid *k = kmalloc(sizeof *k);
    uint32_t i;

    if (!k)
        return -1;
    memset(k, 0, sizeof *k);
    k->buf = kmalloc(16);
    k->t.fn = repeat;
    k->d = d;
    k->f = f;
    /* SET_PROTOCOL: Boot, SET_IDLE: nur Aenderungen melden (darf fehlen) */
    if (!k->buf || usb_ctl(d, 0x21, 11, 0, f->num, 0, 0) == UE_FAIL) {
        kfree(k->buf);
        kfree(k);
        return -1;
    }
    usb_ctl(d, 0x21, 10, 0, f->num, 0, 0);
    f->data = k;
    i = hal_irq_save();
    k->next = all;
    all = k;
    hal_irq_restore(i);
    sent = 0xFF;
    e->buf = k->buf;
    e->len = e->mps < 8 ? (uint8_t)e->mps : 8;
    e->fn = kbd_irq;
    e->arg = k;
    usb_intr(d, e, 1);
    if (!quiet)
        kprintf("USB-Tastatur\n");
    return 0;
}

static void kbd_detach(struct usbdev *d, struct usbif *f)
{
    struct hid *k = f->data, **p;
    uint32_t i;

    usb_intr(d, &d->ep[f->ep], 0);
    i = hal_irq_save();
    hid_knone(&k->k);                   /* nichts bleibt gedrueckt */
    report(k);
    timer_cancel(&k->t);
    for (p = &all; *p != k; p = &(*p)->next)
        ;
    *p = k->next;
    hal_irq_restore(i);
    kfree(k->buf);
    kfree(k);
}

void usb_leds(void)
{
    uint8_t now = kbd_leds(), *b;
    struct hid *k;
    if (now == sent || !all || !(b = kmalloc(8)))
        return;
    sent = now;
    *b = hid_kleds(now);
    for (k = all; k; k = k->next)       /* aendert nur dieser Thread */
        usb_ctl(k->d, 0x21, 9, 0x200, k->f->num, b, 1);
    kfree(b);
}

const struct usbclass usb_kbd = { 3, 1, 1, UT_INTR, 1, NKDC_KEYBOARD, 0, "USBHID", kbd_attach, kbd_detach, 0 };
