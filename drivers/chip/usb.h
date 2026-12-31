/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - gemeinsamer Schnitt der USB-Controllerkerne uhci.h, ohci.h,
 * ehci.h und xhci.h (6.x, 7.x). Regeln: hw.h, docs/TREIBERKERN.md.
 *
 * Steuer- und Massenauftraege, einer zur Zeit je Controller (xx = Karte):
 *
 *   usbx_begin(x), Felder ausfuellen
 *   while (xx_go(c, x)) ein bisschen warten     (EHCI, xHCI)
 *   do {
 *       warten, bis xx_done(c) 1 liefert; c->prog aendert sich, solange
 *       noch Pakete durchgehen (Fristen gelten ab der letzten Aenderung)
 *       Frist um: xx_halt(c), dann warten, bis xx_still(c) 1 liefert
 *   } while (xx_end(c));                 1 = naechstes Stueck laeuft
 *   x->status, x->actual und x->toggle gelten, auch nach einer Frist.
 *
 * xx_done darf im Interrupt oder bei gesperrten Interrupts laufen.
 *
 * Dauerauftraege (Interrupt-Endpunkte, nur IN): xx_ion(c, x) -> Platz k,
 * USBX_FULL oder USBX_WAIT (gleich noch einmal). Aus dem Interrupt, nach
 * xx_irq(c) = UI_DONE, bzw. ohne IRQ regelmaessig:
 *   while ((k = xx_inext(c)) < USBX_NINT) { c->ist, c->ilen; xx_iarm(c, k); }
 * Wer nicht xx_iarm ruft, haelt den Auftrag an. xx_ioff(c, k) beendet ihn und
 * liefert das Umschaltbit; den Puffer erst freigeben, wenn xx_still(c) 1
 * liefert. Aufrufe ausserhalb des Interrupts mit gesperrten Interrupts.
 *
 * Gewartet wird nur in der Huelle, ebenso gehoeren ihr die Zeiten beim
 * Zuruecksetzen eines Anschlusses.
 */
#ifndef CHIP_USB_H
#define CHIP_USB_H
#include "hw.h"

/* Tempo (wie USB_* der USB-DDI) */
#define UX_FULL     0
#define UX_LOW      1
#define UX_HIGH     2
#define UX_SUPER    3                   /* nur xHCI                       */

/* Ergebnis (wie US_* der USB-DDI) */
#define UX_OK       0
#define UX_STALL    1
#define UX_ERR      2                   /* CRC, keine Antwort, Babble ... */
#define UX_TIMEOUT  3

struct usb_seg { uint32_t phys, len; };

struct usb_xfer {
    uint8_t  addr, speed;
    uint8_t  ep;                        /* | 80h = IN; Steuer: 0          */
    uint8_t  toggle;                    /* Umschaltbit, danach das naechste */
    uint8_t  tt, ttport;                /* Hub, der umsetzt (0 = keiner),
                                           sein Anschluss ab 0            */
    uint8_t  fast;                      /* Dauerauftrag: jede ms          */
    uint8_t  nseg;                      /* 0 = ohne Daten                 */
    uint16_t mps;
    const uint8_t HWPTR setup;          /* 0 = Massenauftrag              */
    const struct usb_seg HWPTR seg;     /* Dauerauftrag: ein Stueck       */
    /* nur xHCI, 6.10 */
    uint8_t  intr;                      /* 1 = Dauerauftrag               */
    uint8_t  burst;                     /* USB 3: Pakete je Zug - 1       */
    uint16_t interval;                  /* Dauerauftrag: ms               */
    /* Ergebnis */
    uint8_t  status;                    /* UX_*                           */
    uint32_t actual;                    /* Bytes ohne SETUP               */
    /* Stand des Kerns */
    uint8_t  at;                        /* naechstes Stueck               */
    uint32_t off;                       /* ... ab hier                    */
};

#define USBX_NINT   8                   /* Dauerauftraege je Controller   */
#define USBX_NFAST  2                   /* davon die letzten jede ms      */
#define USBX_FULL   0xFF
#define USBX_WAIT   0xFE

/* einer davon */
struct usb_intr {
    uint8_t  st;                        /* 0 frei, 1 laeuft, 2 gemeldet   */
    uint8_t  tog, k;                    /* k: gehoert dem Kern            */
    uint16_t len;
    uint32_t w;                         /* gehoert dem Kern               */
    uint32_t buf;
};

/* xx_irq */
#define UI_DONE     1                   /* etwas ist fertig               */
#define UI_PORT     2                   /* an einem Anschluss ist etwas   */
#define UI_MINE     4                   /* war unser, zu tun ist nichts   */

/* xx_port (die ersten acht wie UP_* der USB-DDI) */
#define UXP_CONN    0x0001
#define UXP_ENABLE  0x0002
#define UXP_CHG     0x0004              /* Stecker, bis xx_pclr           */
#define UXP_LOW     0x0008
#define UXP_HIGH    0x0010
#define UXP_RESET   0x0020
#define UXP_OVERCUR 0x0040
#define UXP_OTHER   0x0080              /* EHCI: hat jetzt der Begleiter  */
#define UXP_MISC    0x0100              /* andere Merker, bis xx_pclr     */
#define UXP_SUPER   0x0200              /* USB 3 (xHCI)                   */

/* Doppelworte im DMA-Speicher, die der Controller mitliest */
#define um_rd(m, o)     hm_rd32(m, o)
#define um_wr(m, o, v)  hm_wr32(m, o, v)

static void usbx_begin(struct usb_xfer *x)
{
    uint8_t *p = (uint8_t *)x;
    uint16_t i;
    for (i = 0; i < sizeof *x; i++)
        p[i] = 0;
}

/* freier Platz fuer einen Dauerauftrag */
static uint8_t usbx_slot(const struct usb_intr *in, uint8_t fast)
{
    uint8_t k;
    if (fast)
        for (k = USBX_NINT - USBX_NFAST; k < USBX_NINT; k++)
            if (!in[k].st)
                return k;
    for (k = 0; k < USBX_NINT; k++)
        if (!in[k].st)
            return k;
    return USBX_FULL;
}

/* Rest des laufenden Stuecks, hoechstens max */
static uint32_t usbx_rest(const struct usb_xfer *x, uint32_t max)
{
    uint32_t l = x->seg[x->at].len - x->off;
    return l > max ? max : l;
}

static void usbx_adv(struct usb_xfer *x, uint32_t l)
{
    x->off += l;
    if (x->off >= x->seg[x->at].len) {
        x->off = 0;
        x->at++;
    }
}

#endif
