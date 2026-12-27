/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - USB-Maeuse im Boot-Protokoll (HID 1.11, Anhang B) und das
 * Zeigegeraet von QEMU (usb-tablet), das Proxmox von sich aus einbaut: es
 * meldet Stellen statt Schritten, der Zeiger liegt damit genau unter dem des
 * Fensters. Im Textmodus verwirft cons.c, was sie melden. */
#include "usb.h"
#include "mouse.h"

static void moved(struct usbep *e, int n)
{
    const uint8_t *b = e->buf;
    if (n >= 3)                         /* das vierte Byte ist das Rad */
        mouse_event(b[0] & 7, (int8_t)b[1], (int8_t)b[2],
                    n == 4 ? (int8_t)b[3] : 0, 0);
}

static void placed(struct usbep *e, int n)
{
    const uint8_t *b = e->buf;
    if (n >= 6)
        mouse_event(b[0] & 7, b[1] | b[2] << 8, b[3] | b[4] << 8,
                    (int8_t)b[5], 1);
}

static int start(struct usbdev *d, struct usbif *f,
                 void (*fn)(struct usbep *, int), const char *name)
{
    struct usbep *e = &d->ep[f->ep];
    if (!(e->buf = kmalloc(16)))
        return -1;
    f->data = e->buf;
    e->len = e->mps < 8 ? (uint8_t)e->mps : 8;
    e->fn = fn;
    usb_ctl(d, 0x21, 10, 0, f->num, 0, 0);      /* SET_IDLE, darf fehlen */
    usb_intr(d, e, 1);
    if (!quiet)
        kprintf("%s\n", name);
    return 0;
}

static int mouse_attach(struct usbdev *d, struct usbif *f)
{
    if (usb_ctl(d, 0x21, 11, 0, f->num, 0, 0) == UE_FAIL)       /* Boot */
        return -1;
    return start(d, f, moved, "USB-Maus");
}
static int tablet_attach(struct usbdev *d, struct usbif *f)
{
    return start(d, f, placed, "USB-Zeigegerät");
}

static void detach(struct usbdev *d, struct usbif *f)
{
    usb_intr(d, &d->ep[f->ep], 0);
    kfree(f->data);
}

const struct usbclass usb_mouse = {
    3, 1, 2, UT_INTR, 1, 0, mouse_attach, detach
};
const struct usbclass usb_tablet = {
    3, 0, 0, UT_INTR, 1, 0x00010627, tablet_attach, detach
};
