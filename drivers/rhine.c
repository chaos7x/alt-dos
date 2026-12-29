/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - RHINE.SYS: VIA Rhine - VT86C100A (Rhine I), VT6102
 * (Rhine II, auch in den Suedbruecken VT8233/8235/8237), VT6105/VT6105M
 * (Rhine III), PCI 1106h:3043h, 3065h, 3106h, 3053h.
 *
 * Seit 6.9 nur noch, was diese Karte von anderen unterscheidet: die Huelle
 * steht in nethull.h, die Karte selbst kennt chip/rhine.h
 * (docs/TREIBERKERN.md).
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC.
 */
#include "chip/rhine.h"

#define NET_WATCH   "RHINE"
#define HULL_NAME   "RHINE"
#define HULL_CARD   struct rhi
#define X(f)        rhi_##f
#define HULL_VENDOR 0x1106
#define HULL_IO     (dev == 0x3043 ? 0x80 : 0x100)
#define HULL_NONE   "keine VIA Rhine gefunden\n"
#pragma code_seg("ITEXT", "ICODE")
static const unsigned hull_ids[] = { 0x3043, 0x3065, 0x3106, 0x3053, 0 };
#pragma code_seg("_TEXT", "CODE")
#include "nethull.h"

static unsigned char card_up(void)      /* danach ist die MAC neu geladen */
{
    unsigned k;
    rhi_reset(&card);
    for (k = 0; !rhi_ready(&card); k++) {
        if (k > 2)
            rhi_force(&card);
        if (k > 50)
            return 1;
        pause(1);
    }
    if (dev == 0x3043)                  /* braucht Ruhe vor dem EEPROM    */
        pause(1);
    rhi_eeload(&card);
    for (k = 0; k < 50 && !rhi_eeready(&card); k++)
        pause(1);
    return 0;
}

#pragma code_seg("ITEXT", "ICODE")
static const char *card_first(struct drv_req __far *r)
{
    unsigned i;
    (void)r;
    card.dev = dev;
    if (card_up()) {
        MSG("Karte reagiert nicht auf Reset\n");
        return 0;
    }
    for (i = 0; i < 6; i++)
        reg.mac[i] = rhi_mac(&card, i);
    if (!mac_ok()) {
        MSG("keine g\x81ltige MAC im EEPROM\n");
        return 0;
    }
    return dev == 0x3043 ? "VIA-Rhine" : dev == 0x3065 ? "VIA VT6102" :
           dev == 0x3106 ? "VIA VT6105" : "VIA VT6105M";
}
#pragma code_seg("_TEXT", "CODE")
