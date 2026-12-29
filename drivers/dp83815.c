/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - DP83815.SYS: National Semiconductor DP83815/DP83816
 * "MacPhyter" (PCI 100Bh:0020h; Netgear FA311/FA312, viele Boards).
 *
 * Seit 6.9 nur noch, was diese Karte von anderen unterscheidet: die Huelle
 * steht in nethull.h, die Karte selbst kennt chip/dp83815.h
 * (docs/TREIBERKERN.md). Jede Sekunde sieht der Treiber nach, ob sich das PHY
 * von selbst zurueckgesetzt hat, und stellt es auf das Kabel ein.
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC.
 */
#include "chip/dp83815.h"

#define NET_WATCH   "DP83815"
#define HULL_NAME   "DP83815"
#define HULL_CARD   struct dpm
#define X(f)        dpm_##f
#define HULL_VENDOR 0x100B
#define HULL_IO     0x100
#define HULL_NONE   "keine NatSemi DP83815/816 gefunden\n"
#define HULL_OFF()  devhlp(DH_POLL, 0, 0, 0)
#define HULL_READY  watch
static void watch(void);
static const unsigned hull_ids[] = { 0x0020, 0 };
#include "nethull.h"

static unsigned char card_up(void)      /* auch aus dem Takt (tick)       */
{
    unsigned k;
    dpm_reset(&card);
    for (k = 0; !dpm_ready(&card); k++)
        if (k > 50000u)
            return 1;
    if (card.mac[0] | card.mac[1] | card.mac[2])
        dpm_phy(&card);
    return 0;
}

static unsigned tick(void __far *v)     /* Nachlauf, jede Sekunde         */
{
    unsigned f = irq_off();
    (void)v;
    if (dpm_tick(&card))
        restart();
    irq_restore(f);
    return 0;
}

static void watch(void)
{
    if (card.intphy)
        devhlp(DH_POLL, 0, fent(2, tick), 100);
}

#pragma code_seg("ITEXT", "ICODE")
static const char *card_first(struct drv_req __far *r)
{
    unsigned long v = pci_rd(ploc, 0x44);
    unsigned i;
    (void)r;
    if (v & 3)                          /* Energie: D0                    */
        pci_wr(ploc, 0x44, v & ~3UL, 2);
    if (card_up()) {
        MSG("Karte reagiert nicht auf Reset\n");
        return 0;
    }
    for (i = 0; i < 6; i++)
        card.mac[i] = reg.mac[i] = dpm_mac(&card, i);
    if (!mac_ok()) {
        MSG("keine g\x81ltige MAC im EEPROM\n");
        return 0;
    }
    dpm_phy(&card);
    return "NS DP83815";
}
#pragma code_seg("_TEXT", "CODE")
