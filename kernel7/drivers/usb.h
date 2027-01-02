/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - USB: der Kern (usb.c), darunter die Controller (uhci.c, ohci.c,
 * ehci.c, xhci.c), darueber die Klassen (Hubs in usb.c, usbkbd.c, usbstor.c)
 *
 * Aufteilung wie in der 6.x (docs/USB.md), neu geschrieben: hier darf jeder
 * Auftrag warten, An- und Abstecken bearbeitet ein eigener Thread. */
#ifndef USB_H
#define USB_H

#include "dma.h"

struct usbdev;
struct usbhc;

enum { US_FULL, US_LOW, US_HIGH, US_SUPER };
enum { UT_CTRL, UT_ISO, UT_BULK, UT_INTR };

/* Ergebnis eines Auftrags: Bytes oder */
#define UE_STALL    (-1)                /* Endpunkt angehalten */
#define UE_FAIL     (-2)                /* CRC, Frist, abgezogen ... */

struct usbep {
    uint8_t addr;                       /* Endpunkt | 80h = IN */
    uint8_t attr;                       /* UT_* */
    uint8_t interval;                   /* wie im Deskriptor */
    uint8_t burst;
    uint16_t mps;
    uint8_t toggle;
    uint16_t sent;                      /* UT_BULK: Bytes des letzten Auftrags,
                                         * auch wenn er gescheitert ist (bis 64 KB) */
    uint8_t slot;                       /* gehoert dem Controllertreiber */
    /* UT_INTR: Dauerauftrag, fn laeuft im Interrupt, n = Bytes in buf. dead:
     * angehalten, der USB-Thread setzt ihn wieder in Gang */
    uint8_t dead, tries;
    uint8_t *buf;                       /* kmalloc */
    uint8_t len;
    void (*fn)(struct usbep *e, int n);
    void *arg;
};
#define USB_EPS     4
#define USB_IFS     4

struct usbif {                          /* eine bediente Schnittstelle */
    const struct usbclass *c;
    void *data;                         /* der Klasse */
    uint8_t num, sub, proto;
    uint8_t ep, nep;                    /* in usbdev.ep */
    uint8_t alts;                       /* hat weitere Fassungen (Alternativen) */
    uint16_t hidlen;                    /* Laenge der Berichtsbeschreibung */
};

struct usbclass {
    uint8_t cls, sub, proto;            /* FFh = jede */
    uint8_t want, nep;                  /* braucht nep Endpunkte der Art want */
    uint8_t dev;                        /* NKDC_* im Verzeichnis */
    uint32_t id;                        /* nur dieses Geraet, 0 = jedes */
    /* [T] 0 = uebernommen, 1 = nichts fuer uns, sonst Fehler. detach: d->gone steht schon; danach ist d weg */
    const char *drv;                    /* Name im Verzeichnis */
    int (*attach)(struct usbdev *d, struct usbif *i);
    void (*detach)(struct usbdev *d, struct usbif *i);
    uint8_t out;                        /* nur Endpunkte zum Geraet */
};

struct usbdev {
    struct usbhc *hc;
    struct usbdev *up;                  /* Hub davor, 0 = Controller */
    uint8_t port;                       /* dort, ab 0 */
    uint8_t addr, speed, level;
    uint8_t rootport;
    uint8_t slot;                       /* gehoert dem Controllertreiber */
    struct usbdev *tt;                  /* Hub, der auf Full-Speed umsetzt */
    uint8_t ttport;
    volatile uint8_t gone;
    uint16_t mps0;
    uint8_t hubports, ttt;              /* ist selbst ein Hub */
    uint8_t nep, nif;
    uint32_t id;                        /* Hersteller | Produkt << 16 */
    struct dev *dev;                    /* Eintrag im Verzeichnis, vielleicht 0 */
    struct usbep ep[USB_EPS];
    struct usbif iface[USB_IFS];
};

/* Anschluesse; reset wartet, bis er fertig ist */
enum { PO_GET, PO_RESET, PO_CLEAR };
#define UP_CONN     1
#define UP_ENABLE   2
#define UP_CHG      4                   /* Stecker, seit PO_CLEAR */
#define UP_MISC     8                   /* andere Merker eines Hubs */
#define UP_SPEED(s) ((s) >> 4 & 3)
#define UP_OF(sp)   ((uint32_t)(sp) << 4)

struct hc_ops {
    /* [T] unter hc->lock. ep 0: Steuerauftrag mit setup. Bytes oder UE_* */
    int (*xfer)(struct usbdev *d, struct usbep *ep, const uint8_t *setup,
                const struct dmaseg *s, unsigned ns, uint32_t ms);
    /* Dauerauftrag an (0 = laeuft) oder aus, unter hc->lock */
    int (*intr)(struct usbdev *d, struct usbep *ep, int on);
    uint32_t (*port)(struct usbhc *h, unsigned n, int op);      /* [T] */
    /* Fertiges einsammeln, Interrupts aus; 1 = es war etwas */
    int (*poll)(struct usbhc *h);
    /* 0 = braucht es nicht, sonst unter hc->lock, Ergebnis 0 oder UE_* */
    int (*open)(struct usbdev *d);      /* vergibt die Adresse selbst */
    int (*setup)(struct usbdev *d);     /* mps0 bzw. ep[] stehen jetzt fest */
    void (*close)(struct usbdev *d);
    int (*fresh)(struct usbdev *d, struct usbep *ep);   /* wieder ab DATA0 */
    void (*idle)(struct usbhc *h);      /* seit ueber 500 ms nichts zu tun */
};

#define HUB_PORTS   30
struct usbhub {
    struct usbdev *d;                   /* 0 = im Controller */
    uint8_t n, pwr;
    uint8_t buf[4];                     /* gemeldete Anschluesse */
    volatile uint32_t chg;
    struct usbdev *kid[HUB_PORTS];
    uint8_t bad[HUB_PORTS];             /* Versuche, 3 = lassen */
};

struct usbhc {                          /* muss im Treiber vorn stehen */
    struct dev *dev;                    /* dev.h */
    const struct hc_ops *ops;
    struct usbhc *next;
    struct mutex lock;                  /* ein Auftrag zur Zeit */
    struct irqwait w;
    struct usbhub root;
    uint32_t addrs[4];                  /* vergebene Adressen */
    uint8_t used;                       /* seit dem letzten Blick */
    uint8_t first;                      /* EHCI: sieht vor den anderen nach */
};

/* Treiber: ops und root.n sind gesetzt, der Controller laeuft; seine
 * Interrupts erst danach einschalten */
void usb_add(struct usbhc *h, unsigned irq);
void usb_wake(void);                    /* [I] an einem Anschluss ist etwas */
/* [I] Bericht eines Dauerauftrags; der Controller hat ihn angehalten */
static inline void usb_report(struct usbep *e, int n)
{
    e->tries = 0;
    e->fn(e, n);
}
static inline void usb_halted(struct usbep *e)
{
    e->dead = 1;
    usb_wake();
}
/* Fertige Auftraege abholen und auf done warten; 0 oder -1 nach ms */
int  usb_wait(struct usbhc *h, int (*done)(void *), void *arg, uint32_t ms);

/* [T] Steuerauftrag; buf aus kmalloc. Bytes oder UE_* */
int  usb_ctl(struct usbdev *d, uint8_t type, uint8_t req, uint16_t val,
             uint16_t idx, void *buf, uint16_t len);
int  usb_bulk(struct usbdev *d, struct usbep *ep, const struct dmaseg *s,
              unsigned ns, uint32_t ms);
int  usb_clear_halt(struct usbdev *d, struct usbep *ep);
int  usb_intr(struct usbdev *d, struct usbep *ep, int on);

extern const struct usbclass usb_mouse, usb_kbd, usb_stor, usb_prn;
void usb_leds(void);                    /* [T] Leuchten nachstellen */

/* Eintraege einer Seite, wie sie der Controller liest */
static inline uint32_t le(const volatile void *p, unsigned o)
{
    return *(const volatile uint32_t *)((const volatile uint8_t *)p + o);
}
static inline void sl(volatile void *p, unsigned o, uint32_t v)
{
    *(volatile uint32_t *)((volatile uint8_t *)p + o) = v;
}

#endif
