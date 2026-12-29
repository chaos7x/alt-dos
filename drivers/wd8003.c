/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - DP8390-Karten mit gemeinsamem Speicher (ISA)
 *
 * WD8003.SYS: Western Digital/SMC WD8003E/EB/W, WD8013EBT/EP/W ("SMC
 * Elite", 8 und 16 Bit). 3C503.SYS (dieselbe Quelle mit -DEL2): 3Com
 * EtherLink II. Nur 286-Befehle: die Treiber sollen auch unter 5.x laufen.
 * Hier steht nur die Suche; die Karten selbst kennen chip/wd8003.h und
 * chip/el2.h, den Betrieb macht nethullp.h (docs/TREIBERKERN.md).
 *
 * Anders als die NE2000 (Remote-DMA ueber einen Datenport) blenden diese
 * Karten ihren Puffer (8 oder 16 KB) in den oberen Speicher ein (C800h-
 * DC00h); der Treiber greift ueber DH_PHYSMAP darauf zu. Seiten: die
 * ersten sechs (1,5 KB) Sendepuffer, der Rest Empfangsring. Der WD8013
 * schaltet den 16-Bit-Zugriff (LAAR MEM16) nur waehrend des Kopierens
 * ein, damit andere 8-Bit-Karten im selben 128-KB-Block nicht stoeren
 * (wie Linux wd.c).
 *
 * Suche (erst lesen):
 *   WD: 280h, 300h, 240h, 260h, 2A0h, 2C0h, 340h, 380h, 200h, 220h. Ein
 *       Port gilt, wenn die Bytes 8-Fh (Adresse, Kartentyp, Pruefbyte)
 *       zusammen FFh ergeben und Typ und Adresse plausibel sind. Speicher:
 *       Karten mit Schnittstellenchip (Typ 2xh) melden ihn selbst, sonst
 *       /M:D000 (Vorgabe D000h); vorher muss der Bereich leer sein (FFh).
 *   3C503: 300h, 310h, 330h, 350h, 250h, 280h, 2A0h, 2E0h. Das Register
 *       BCFR (Basis + 403h) muss genau den Port melden, PCFR (404h) den
 *       Speicher (DC00h, D800h, CC00h, C800h), die Adresse mit der Kennung
 *       von 3Com beginnen. Ohne gemeinsamen Speicher (Steckbruecke) lehnt
 *       der Treiber ab.
 * Den IRQ sucht der Treiber wie NE2000.SYS (Remote-DMA mit 0 Byte, IRR
 * der PICs); der 3C503 waehlt ihn in Software (IDCFR: 3, 4, 5, 2/9).
 * Schalter: /P:280 /I:3 /M:D000 /NOIRQ /PROMISC, beim 3C503 /AUI (aeus-
 * serer Transceiver statt BNC). Nachschlagewerke: Datenblatt DP8390D,
 * Linux wd.c/3c503.c und 86Box net_wd8003.c/net_3c503.c nur gelesen.
 */
#define HULL_CARD       struct ne
#define X(f)            ne_##f
#define HULL_BANNER(p)  banner(p)
#define HW_ITEXT
static char *banner(char *p);
#ifdef EL2
#define NET_WATCH       "3C503"
#define HULL_RING()     (el2_gate(&card, 0), ne_ring(&card), el2_gate(&card, 1))
#define HULL_RINGOFF()  (ne_stop(&card), el2_gate(&card, 0))
#define HULL_HOOK(w)    pick_irq(w)
#define HULL_OFF()      el2_gate(&card, 0)
static unsigned pick_irq(unsigned want);
#include "chip/el2.h"
#else
#define NET_WATCH       "WD8003"
#define HULL_OFF()      wd_off(&card)
#include "chip/wd8003.h"
#endif
#include "nethullp.h"

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static char *banner(char *p)
{
    p = scat(p, ", Speicher ");
    p = hex(p, (unsigned)(card.mphys >> 4), 4);
    p = scat(p, "h ");
    p = udec(p, card.msize >> 10);
    return scat(p, card.w16 ? " KB 16 Bit" : " KB");
}

/* Speicherfenster einblenden */
static int map_mem(void)
{
    unsigned sel = devhlp(DH_PHYSMAP, (unsigned)(card.mphys >> 16), card.msize,
                          (unsigned)card.mphys);
    if (!sel) {
        MSG("kein Platz f\x81r das Speicherfenster\n");
        return -1;
    }
    card.shm = MK_FP(sel, 0);
    return 0;
}

#ifdef EL2
/* IRQ in Software: 3, 4, 5, 2/9 der Reihe nach probieren */
static unsigned pick_irq(unsigned want)
{
    static const unsigned char no[4] = { 3, 4, 5, 9 };
    unsigned i, n, k = 3;
    for (i = 0; i < 4 && k; i++) {
        if (want && no[i] != want)
            continue;
        el2_irqsel(&card, no[i]);
        n = find_irq();
        if (!n)
            n = want;
        if (n != 3 && n != 4 && n != 5 && n != 9)
            continue;
        el2_irqsel(&card, (uint8_t)n);
        k = hull_take(n);
    }
    if (want && k == 3)
        MSG("/I: nur 2, 3, 4 oder 5\n");
    if (!k)
        el2_gate(&card, 1);
    return k;
}

static int card_find(struct drv_req __far *r)
{
    const char __far *a = opt(r->args, "/P:");
    unsigned i, b, aui = has_opt(r->args, "/AUI");

    for (i = 0; i < 8; i++) {
        b = a ? hexval(a) : el2_ports[i];
        if (el2_look(&card, b) && !claim(RES_IO, b, 0x10) &&
            !claim(RES_IO, b + 0x400, 0x10)) {
            el2_reset(&card, (uint8_t)aui);
            delay(1);
            if (el2_mac(&card))
                break;
        }
        if (a)
            i = 8;
    }
    if (i >= 8) {
        MSG("keine 3Com EtherLink II (3C503) gefunden\n");
        return -1;
    }
    if (!card.mphys) {
        MSG("gemeinsamer Speicher der Karte ist ausgeschaltet (Steckbr\x81" "cke)\n");
        return -1;
    }
    if (map_mem())
        return -1;
    el2_on(&card);
    ne_stop(&card);
    if (!el2_test(&card)) {
        MSG("Speicher der Karte antwortet nicht\n");
        return -1;
    }
    return 0;
}
#else
static const char *wd_name(unsigned t)
{
    switch (t & 0x3F) {
    case 0x01: return "WD8003";
    case 0x02: return "WD8003S";
    case 0x03: return "WD8003E";
    case 0x05: return "WD8013EBT";
    case 0x24: return "WD8003W";
    case 0x25: return "WD8003EB";
    case 0x26: return "WD8013W";
    case 0x27: return "WD8013EP";
    case 0x28: return "WD8013WC";
    case 0x29: return "WD8013EPC";
    case 0x2A: return "SMC8216T";
    case 0x2B: return "SMC8216C";
    case 0x2C: return "WD8013EBP";
    }
    return "WD80x3";
}

static int card_find(struct drv_req __far *r)
{
    static const unsigned ports[] = { 0x280, 0x300, 0x240, 0x260, 0x2A0, 0x2C0,
                                      0x340, 0x380, 0x200, 0x220 };
    const char __far *a;
    unsigned i, found = 0, forced = 0;

    if ((a = opt(r->args, "/P:")) != 0) {
        i = hexval(a);
        found = wd_probe(&card, i) && !claim(RES_IO, i, 0x20);
    } else
        for (i = 0; i < sizeof(ports) / sizeof(ports[0]) && !found; i++)
            found = wd_probe(&card, ports[i]) && !claim(RES_IO, ports[i], 0x20);
    if (!found) {
        MSG("keine WD8003/WD8013 (SMC) gefunden\n");
        return -1;
    }
    kind = wd_name(card.type);
    if (has_opt(r->args, "/8"))
        card.w16 = 0;
    if ((a = opt(r->args, "/M:")) != 0) {
        card.mphys = (unsigned long)hexval(a) << 4;
        forced = 1;
    }
    if (card.mphys < 0xA0000UL || card.mphys + (card.w16 ? 0x4000 : 0x2000) > 0x100000UL ||
        ((unsigned)card.mphys & 0x1FFF)) {
        MSG("Speicheradresse ung\x81ltig (/M:C800 bis /M:DC00)\n");
        return -1;
    }
    wd_reset(&card);
    delay(1);
    wd_map(&card);
    if (map_mem())
        return -1;
    if (!forced && !wd_empty(&card)) {
        MSG("Speicherbereich der Karte ist belegt (/M:xxxx angeben)\n");
        return -1;
    }
    wd_on(&card);
    ne_stop(&card);
    if (!wd_test(&card)) {
        wd_off(&card);
        MSG("Speicher der Karte antwortet nicht (/M:xxxx?)\n");
        return -1;
    }
    return 0;
}
#endif
#pragma code_seg("_TEXT", "CODE")
