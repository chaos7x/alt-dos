/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - USB-Maeuse und Zeigegeraete
 *
 * Wie ihre Berichte aussehen, sagen sie selbst (drivers/chip/hid.h): so gehen das Rad,
 * Funkempfaenger, die sich als mehrere Geraete melden, und Zeiger, die Stellen
 * statt Schritten nennen (usb-tablet von QEMU, das Proxmox von sich aus
 * einbaut). Ist die Beschreibung unbrauchbar, bleibt das Boot-Protokoll (HID
 * 1.11, Anhang B). Im Textmodus verwirft cons.c, was sie melden. */
#include "usb.h"
#include "../../drivers/chip/hid.h"
#include "mouse.h"

struct mouse {
    uint8_t buf[HR_MAX];                /* liest der Controller */
    struct hid_mouse m;
};

static void moved(struct usbep *e, int n)
{
    struct mouse *k = e->arg;
    if (n > 0 && hid_report(&k->m, e->buf, (uint16_t)n))
        mouse_event(k->m.buttons, k->m.x, k->m.y, k->m.wheel, k->m.at);
}

static void boot(struct usbep *e, int n)
{
    struct mouse *k = e->arg;
    if (n > 0 && hid_boot(&k->m, e->buf, (uint16_t)n))
        mouse_event(k->m.buttons, k->m.x, k->m.y, k->m.wheel, 0);
}

/* 1 = etwas anderes (Zusatztasten, Joystick ...), niemand bedient es */
static int attach(struct usbdev *d, struct usbif *f)
{
    struct usbep *e = &d->ep[f->ep];
    unsigned len = f->hidlen < 1024 ? f->hidlen : 1024;
    uint8_t *b = len ? kmalloc(len) : 0;
    struct mouse *k = kmalloc(sizeof *k);
    struct hid_work *w = kmalloc(sizeof *w);
    int r = 0;

    if (!k || !w)
        goto raus;
    e->fn = moved;
    if (b)
        r = usb_ctl(d, 0x81, 6, 0x2200, f->num, b, (uint16_t)len);
    if (r <= 0 || !hid_parse(&k->m, w, b, (uint16_t)r)) {
        r = f->sub == 1 && f->proto == 2 ? 0 : 1;
        if (r || usb_ctl(d, 0x21, 11, 0, f->num, 0, 0) == UE_FAIL)
            goto raus;
        k->m.at = 0;
        e->fn = boot;
    } else if (f->sub == 1)             /* Bericht wie beschrieben */
        usb_ctl(d, 0x21, 11, 1, f->num, 0, 0);
    kfree(w);
    kfree(b);
    usb_ctl(d, 0x21, 10, 0, f->num, 0, 0);      /* SET_IDLE, darf fehlen */
    f->data = k;
    e->buf = k->buf;
    e->arg = k;
    e->len = e->mps < HR_MAX ? (uint8_t)e->mps : HR_MAX;
    usb_intr(d, e, 1);
    mouse_there = 1;
    if (!quiet)
        kprintf(k->m.at ? "USB-Zeigegerät\n" : "USB-Maus\n");
    return 0;
raus:
    kfree(w);
    kfree(b);
    kfree(k);
    return r == 1 ? 1 : -1;
}

static void detach(struct usbdev *d, struct usbif *f)
{
    usb_intr(d, &d->ep[f->ep], 0);
    kfree(f->data);
}

/* nach usb_kbd: alles, was keine Tastatur im Boot-Protokoll ist */
const struct usbclass usb_mouse = {
    3, 0xFF, 0xFF, UT_INTR, 1, NKDC_MOUSE, 0, "USBHID", attach, detach, 0
};
