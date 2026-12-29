/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - TULIP.SYS: DEC "Tulip" 21040, 21041, 21140 und 21142/
 * 21143 (PCI 1011h:0002h, 0014h, 0009h, 0019h) - DE-435, DE-450, DE-500,
 * die "aeltere Netzwerkkarte" von Hyper-V und Virtual PC (21140), QEMU
 * "tulip" (21143).
 *
 * Seit 6.9 nur noch, was diese Karte von anderen unterscheidet: die Huelle
 * steht in nethull.h, die Karte selbst kennt chip/tulip.h
 * (docs/TREIBERKERN.md).
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC.
 */
#define HW_ITEXT
#include "chip/tulip.h"

#define NET_WATCH   "TULIP"
#define HULL_NAME   "TULIP"
#define HULL_CARD   struct tul
#define X(f)        tul_##f
#define HULL_VENDOR 0x1011
#define HULL_IO     0x80
#define HULL_NONE   "keine DEC 21x4x (Tulip) gefunden\n"
#define HULL_START  card_go
#define HULL_NOLINK
static unsigned char card_go(void);
static const unsigned hull_ids[] = { 0x0019, 0x0009, 0x0014, 0x0002, 0 };
#include "nethull.h"

static unsigned char card_up(void)
{
    tul_reset(&card);
    pause(1);
    tul_setup(&card);
    return 0;
}

static unsigned char card_go(void)      /* 1 = nimmt den Adressfilter nicht */
{
    unsigned k;
    tul_start(&card);
    for (k = 0; !tul_ready(&card); k++) {
        if (k > 50)
            return 1;
        pause(1);
    }
    return 0;
}

#pragma code_seg("ITEXT", "ICODE")
static const char *card_first(struct drv_req __far *r)
{
    unsigned long v = pci_rd(ploc, 0x40);
    unsigned i;
    (void)r;
    if (dev != 0x0002 && (v & 0xC0000000UL))    /* CFDD: aufwecken        */
        pci_wr(ploc, 0x40, v & 0x3FFFFFFFUL, 4);
    card.dev = dev;
    card_up();
    tul_mac(&card);
    for (i = 0; i < 6; i++)
        reg.mac[i] = card.mac[i];
    if (!mac_ok()) {
        MSG("keine g\x81ltige MAC im SROM\n");
        return 0;
    }
    return dev == 0x0019 ? "DEC 21143 Tulip" : dev == 0x0009 ? "DEC 21140 Tulip" :
           dev == 0x0014 ? "DEC 21041 Tulip" : "DEC 21040 Tulip";
}
#pragma code_seg("_TEXT", "CODE")
