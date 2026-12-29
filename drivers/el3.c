/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - 3C509.SYS: 3Com EtherLink III ISA (3C509, 3C509B)
 * und PC Card (3C589, seit 6.9)
 *
 * Hier steht nur die Suche. Die Karte selbst kennt chip/el3.h, den Betrieb
 * und die Anmeldung macht nethullp.h (docs/TREIBERKERN.md). Nur
 * 286-Befehle: der Treiber soll auch unter 5.x laufen.
 *
 * Die Karte hat keinen Speicher im Adressraum: Senden und Empfangen laufen
 * ueber zwei FIFOs am Datenport (Fenster 1, Basis + 0), Rahmen fuer Rahmen
 * (Empfangsstatus Basis + 8, freier Sendeplatz Basis + 0Ch, Befehle und
 * Status Basis + 0Eh, Befehl = Nummer << 11 | Argument). Im IRQ liest der
 * Treiber den Rahmen direkt in den Platz, den der Stapel ueber DH_NETRX
 * vergibt. Mehrfachempfang kennt die Karte nur ganz oder gar nicht
 * (NF_ALLMULTI).
 *
 * Suche: Die 3C509 meldet sich erst, wenn man sie ueber ihren ID-Port
 * (110h, 120h ... 1F0h - einer, an dem nichts antwortet) mit der Folge
 * aus 255 Bytes weckt (Isolation wie spaeter ISA-PnP, nur ein Port). Der
 * Treiber liest dann das EEPROM (Wort 7 = 6D50h, Kennung von 3Com),
 * Adresse, I/O-Basis und Transceiver, markiert die Karte (Tag 1) und
 * schaltet sie an der Basis aus dem EEPROM ein (/P:300 legt eine andere
 * fest). Vorher muss die Basis frei sein (alles FFh) oder schon die Karte
 * zeigen (eine 3C509B im PnP-Betrieb hat pnp.c evtl. schon eingeschaltet).
 * Den IRQ nennt das Ressourcenregister (auch nach PnP); der Treiber prueft
 * ihn mit einem angeforderten Interrupt (IRR der PICs), /I:n stellt ihn um.
 * PC Card: PCMCIA.SYS hat die Karte vorher an 300h, 320h, 340h oder 360h
 * eingeblendet und ihr einen IRQ gegeben. Dort sucht der Treiber zuerst
 * (liest nur), den IRQ zeigt derselbe angeforderte Interrupt. /BNC waehlt
 * den Koax-Anschluss, sonst 10BASE-T.
 * Schalter: /P:300 /I:10 /BNC /NOIRQ /PROMISC.
 * Nachschlagewerke: 3Com EtherLink III Technical Reference, Linux
 * 3c509.c und 86Box net_3c509b.c nur gelesen.
 */
#define NET_WATCH       "3C509"
#define HULL_CARD       struct el3
#define X(f)            el3_##f
#define HULL_FEAT       NF_ALLMULTI
#define HULL_MCAST(v)   card.multi = (v)->len >= 6
#define HULL_COLL
#define HULL_TXFREE(n)  el3_txfree(&card, n)
#define HULL_RING()     el3_ring(&card)
#define HULL_RINGOFF()  el3_ringoff(&card)
#define HULL_HOOK(w)    pick_irq(w)
#define HULL_OFF()      el3_off(&card)
#define HULL_WAKES      card.pc         /* ISA: Karte braucht die Suche */
#define HULL_WAKE()     el3_pcon(&card)
#define HULL_BANNER(p)  scat(scat(p, ", "), xn[card.xcvr & 3])
#define HW_ITEXT
static const char *const xn[4] = { "10BASE-T", "AUI", "?", "BNC" };
static unsigned pick_irq(unsigned want);
#include "chip/el3.h"
#include "nethullp.h"

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int ports_free(unsigned b)       /* 16 Ports, alle FFh?             */
{
    unsigned i;
    for (i = 0; i < 16; i++)
        if (inp(b + i) != 0xFF)
            return 0;
    return 1;
}

/* Die Karte nennt ihren IRQ selbst; meldet sie sich bei der Probe auf
   einem anderen, gilt der */
static unsigned pick_irq(unsigned want)
{
    unsigned n;
    if (card.pc)                        /* legt der Sockel fest           */
        return hull_take(want ? want : find_irq());
    if (want)
        el3_irqsel(&card, (uint8_t)want);
    n = find_irq();
    return hull_take(n ? n : card.irq);
}

static int card_find(struct drv_req __far *r)
{
    static const unsigned pcp[] = { 0x300, 0x320, 0x340, 0x360 };
    const char __far *a = opt(r->args, "/P:");
    unsigned id;

    for (id = 0; id < sizeof(pcp) / sizeof(pcp[0]); id++) {
        card.io = pcp[id];
        if ((a && (hexval(a) & 0x3F0) != card.io) || inw(card.io + EL3_W0MFG) != EL3_ID ||
            (inw(card.io + EL3_W0PROD) & 0xF0FF) != 0x9058 || claim(RES_IO, card.io, 0x10))
            continue;
        if (el3_pcfind(&card)) {
            if (has_opt(r->args, "/BNC"))
                card.xcvr = 3;
            el3_pcon(&card);
            kind = "3C589";
            return 0;
        }
        card.pc = 0;
    }

    /* ID-Port: ein freier 1x0h-Port, an dem niemand antwortet */
    for (id = 0x110; id < 0x200; id += 0x10) {
        if (inp(id) != 0xFF || claim(RES_IO, id, 1))
            continue;
        card.idport = id;
        if (el3_find(&card))
            break;
    }
    if (id >= 0x200) {
        MSG("keine 3Com EtherLink III (3C509) gefunden\n");
        return -1;
    }
    card.io = a ? hexval(a) & 0x3F0 : card.eio;
    if (card.io < 0x200 || card.io > 0x3E0) {
        MSG("Karte im EISA-Betrieb (3C5X9CFG) - nicht unterst\x81tzt\n");
        return -1;
    }
    if (!ports_free(card.io) && inw(card.io + EL3_W0MFG) != EL3_ID) {
        MSG("Ports der Karte sind belegt (/P:xxx angeben)\n");
        return -1;
    }
    if (claim(RES_IO, card.io, 0x10)) {
        MSG("Ports geh\x94ren einem anderen Treiber\n");
        return -1;
    }
    if (!el3_on(&card)) {
        MSG("Karte antwortet an der neuen Basis nicht\n");
        return -1;
    }
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
