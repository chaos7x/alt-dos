/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - EPIC.SYS: SMC EtherPower II - SMC 83C170 "EPIC/100" und 83C175
 * "EPIC/C" (PCI 10B8h:0005h, 0006h).
 *
 * Seit 6.9 nur noch, was diese Karte von anderen unterscheidet: die Huelle
 * steht in nethull.h, die Karte selbst kennt chip/epic.h (docs/TREIBERKERN.md).
 *
 * Schalter: /NOIRQ (Abfrage aus dem Nachlauf von TCPIP.SYS), /PROMISC.
 */
#define HW_ITEXT
#include "chip/epic.h"

#define NET_WATCH   "EPIC"
#define HULL_NAME   "EPIC"
#define HULL_CARD   struct epi
#define X(f)        epi_##f
#define HULL_VENDOR 0x10B8
#define HULL_IO     0x100
#define HULL_NONE   "keine SMC EPIC/100 (83C170/175) gefunden\n"
static const unsigned hull_ids[] = { 0x0005, 0x0006, 0 };
#include "nethull.h"

static unsigned char card_up(void)
{
    epi_reset(&card);
    pause(1);
    epi_wake(&card);
    return 0;
}

#pragma code_seg("ITEXT", "ICODE")
static const char *card_first(struct drv_req __far *r)
{
    unsigned i;
    (void)r;
    card_up();
    for (i = 0; i < 6; i++)
        card.mac[i] = reg.mac[i] = epi_mac(&card, i);
    if (!mac_ok()) {
        MSG("keine g\x81ltige MAC im EEPROM\n");
        return 0;
    }
    epi_phy(&card);
    return dev == 0x0005 ? "SMC 83C170" : "SMC 83C175";
}
#pragma code_seg("_TEXT", "CODE")
