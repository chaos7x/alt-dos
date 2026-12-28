/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - USB-Tastaturen im Boot-Protokoll (HID 1.11, Anhang B)
 *
 * Jeder Bericht nennt alle gedrueckten Tasten. Verglichen mit dem vorigen
 * werden daraus Tastencodes, wie sie der 8042 liefert (kbd.c): Belegung und
 * Systemtasten gelten so fuer beide Arten. Die Wiederholung macht bei USB
 * der Rechner. */
#include "usb.h"


/* Usage 04h-65h -> Code Satz 1, Bit 7 = mit E0h davor; aus der 6.x
 * (drivers/usbhid.c) */
static const uint8_t code[] = {
    0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26,
    0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D,
    0x15, 0x2C,                                         /* A-Z */
    0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,     /* 1-0 */
    0x1C, 0x01, 0x0E, 0x0F, 0x39, 0x0C, 0x0D, 0x1A, 0x1B, 0x2B, 0x2B,
    0x27, 0x28, 0x29, 0x33, 0x34, 0x35, 0x3A,
    0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x57, 0x58,
    0xB7, 0x46, 0,                      /* Druck, Rollen, Pause */
    0xD2, 0xC7, 0xC9, 0xD3, 0xCF, 0xD1, 0xCD, 0xCB, 0xD0, 0xC8,
    0x45, 0xB5, 0x37, 0x4A, 0x4E, 0x9C,
    0x4F, 0x50, 0x51, 0x4B, 0x4C, 0x4D, 0x47, 0x48, 0x49, 0x52, 0x53,
    0x56, 0xDD
};
static const uint8_t mod[8] = { 0x1D, 0x2A, 0x38, 0xDB, 0x9D, 0x36, 0xB8, 0xDC };

struct hid {
    struct timer t;                     /* muss vorn stehen */
    struct hid *next;
    struct usbdev *d;
    struct usbif *f;
    uint8_t last[8];
    uint8_t rep;                        /* Taste, die wiederholt wird */
    uint8_t *buf;
};
static struct hid *all;
static uint8_t sent = 0xFF;

static uint32_t period(void)            /* ms, wie die Tastatur am 8042 */
{
    return ((8U + (kbd_rate & 7)) << (kbd_rate >> 3 & 3)) * 25 / 6;
}
static void repeat(struct timer *t)
{
    struct hid *k = (struct hid *)t;
    if (!k->rep)
        return;
    kbd_event(k->rep, 0);
    timer_set(t, hal_clock() + hal_ms(period()));
}

static int has(const uint8_t *r, uint8_t c)
{
    unsigned i;
    for (i = 2; i < 8; i++)
        if (r[i] == c)
            return 1;
    return 0;
}

static uint8_t to_code(uint8_t u)
{
    return u >= 4 && u - 4U < sizeof code ? code[u - 4] : 0;
}

/* Interrupts aus */
static void report(struct hid *k, const uint8_t *r)
{
    uint8_t *l = k->last, c, x = r[0] ^ l[0];
    unsigned i;

    if (r[2] == 1)                      /* zu viele auf einmal */
        return;
    for (i = 0; i < 8; i++)
        if (x >> i & 1)
            kbd_event(mod[i], !(r[0] >> i & 1));
    for (i = 2; i < 8; i++)
        if ((c = to_code(l[i])) != 0 && !has(r, l[i])) {
            kbd_event(c, 1);
            if (k->rep == c)
                k->rep = 0;
        }
    for (i = 2; i < 8; i++)
        if ((c = to_code(r[i])) != 0 && !has(l, r[i])) {
            kbd_event(c, 0);
            k->rep = c;
            timer_set(&k->t, hal_clock() + hal_ms(250 + 250U * (kbd_rate >> 5)));
        }
    if (!k->rep)
        timer_cancel(&k->t);
    memcpy(l, r, 8);
}

static void kbd_irq(struct usbep *e, int n)
{
    if (n >= 8)
        report(e->arg, e->buf);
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
    static const uint8_t none[8];
    struct hid *k = f->data, **p;
    uint32_t i;

    usb_intr(d, &d->ep[f->ep], 0);
    i = hal_irq_save();
    report(k, none);                    /* nichts bleibt gedrueckt */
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
    /* der 8042 zaehlt Rollen, Num, Feststell, HID Num, Feststell, Rollen */
    *b = (uint8_t)((now >> 1 & 3) | (now & 1) << 2);
    for (k = all; k; k = k->next)       /* aendert nur dieser Thread */
        usb_ctl(k->d, 0x21, 9, 0x200, k->f->num, b, 1);
    kfree(b);
}

const struct usbclass usb_kbd = { 3, 1, 1, UT_INTR, 1, NKDC_KEYBOARD, 0, "USBHID", kbd_attach, kbd_detach };
