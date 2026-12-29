/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.2 - NE2000.SYS: Novell NE1000/NE2000 und Nachbauten (DP8390)
 *
 * ISA: NE1000 (8 Bit), NE2000 (16 Bit), RTL8019AS (ISA-PnP, die Ressourcen
 * vergibt pnp.c), PCI: RTL8029, Winbond W89C940 u. a. (ne2k_pci).
 *
 * Hier steht nur die Suche. Die Karte selbst kennt chip/ne2000.h, den
 * Betrieb und die Anmeldung macht nethullp.h (docs/TREIBERKERN.md). Alles
 * auf main und 5.x gleich, also nur 286-Befehle.
 *
 * Suche (erst lesen): /P:300 /I:3 legen Port und IRQ fest (mit /P auch
 * Karten ohne Kennung "WW", z. B. PC-Cards hinter PCMCIA.SYS); sonst PCI,
 * dann 300h, 280h, 320h, 340h, 360h, 240h. Ein Port gilt erst, wenn das
 * Befehlsregister wie ein DP8390 aussieht, der Zaehler beim Lesen 0 wird
 * und das Adress-PROM die Kennung "WW" traegt. Ohne /I sucht der Treiber
 * den IRQ, indem die Karte einen Interrupt ausloest (IRR der PICs).
 * /NOIRQ: Abfragebetrieb (Empfang beim Senden und aus dem Nachlauf).
 */
#define NET_WATCH       "NE2000"
#define HULL_CARD       struct ne
#define X(f)            ne_##f
#define HULL_SLEEP
#define HULL_BANNER(p)  scat(p, card.w16 ? ", 16 Bit" : ", 8 Bit")
#include "chip/ne2000.h"
#include "nethullp.h"

static const unsigned pci_ids[][2] = {
    { 0x10EC, 0x8029 }, { 0x1050, 0x0940 }, { 0x1050, 0x5A5A },
    { 0x11F6, 0x1401 }, { 0x8E2E, 0x3000 }, { 0x4A14, 0x5000 },
    { 0x1106, 0x0926 }, { 0x10BD, 0x0E34 }, { 0x12C3, 0x0058 }
};

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* Karte am Port b? 0 = nein, 1 = ja, 2 = ohne Kennung "WW" im PROM */
static unsigned probe(unsigned b)
{
    unsigned k;
    card.io = b;
    if (!ne_look(&card) || claim(RES_IO, b, 0x20) || !ne_probe(&card))
        return 0;                       /* oder gehoert einem anderen      */
    ne_reset(&card);
    for (k = 0; k < 30000 && !ne_ready(&card); k++)
        ;
    return ne_prom(&card) ? 1 : 2;
}

static int card_find(struct drv_req __far *r)
{
    static const unsigned isa[] = { 0x300, 0x280, 0x320, 0x340, 0x360, 0x240 };
    const char __far *a;
    unsigned i, k, l, found = 0;
    unsigned long v;

    if ((a = opt(r->args, "/P:")) != 0) {
        /* von Hand gewaehlter Port: auch ohne Kennung "WW" (PC-Card-
           Nachbauten, PCMCIA.SYS), wenn die Adresse wie eine MAC aussieht */
        found = probe(hexval(a));
        if (found == 2) {
            for (found = i = 0; i < 6 && !(card.mac[0] & 1); i++)
                if (card.mac[i])
                    found = 1;
            if (found)
                kind = "NE2000 ohne PROM-Kennung";
        }
    } else {
        for (i = 0; i < sizeof(pci_ids) / sizeof(pci_ids[0]) && !found; i++)
            if ((l = pci_find(pci_ids[i][0], pci_ids[i][1], 0)) != 0xFFFF &&
                l != 0 && ((v = pci_rd(l, 0x10)) & 1)) {
                k = (unsigned)v & 0xFFFC;
                v = pci_rd(l, 0x04);
                pci_wr(l, 0x04, (unsigned)v | 0x0001, 2);       /* I/O an */
                if (probe(k) == 1) {
                    found = 1;
                    ploc = l;
                    kind = "NE2000-PCI";
                }
            }
        for (i = 0; i < sizeof(isa) / sizeof(isa[0]) && !found; i++)
            found = probe(isa[i]) == 1;
    }
    if (!found) {
        MSG("keine NE1000/NE2000-kompatible Karte gefunden\n");
        return -1;
    }
    if (!card.w16 && ploc == 0xFFFF)
        kind = "NE1000";
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
