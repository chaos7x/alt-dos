/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Creative EMU8008 (Sound Blaster AWE64D, PCI 1102:0003),
 * fuer 6.x und 7.x. Regeln und Zugriffsnamen: hw.h.
 *
 * Der Chip hat keinen Wandler mit eigener DMA: gespielt wird ueber die 32
 * Stimmen der Wavetable, die ihre Klaenge ueber eine Seitentabelle aus dem
 * Hauptspeicher holen. Links und rechts sind je eine Stimme mit eigenem Ring
 * (die Interpolation mischt benachbarte Werte, verschraenkte Daten gehen also
 * nicht). Eine dritte, stumme Stimme laeuft ueber genau einen Abschnitt und
 * meldet mit jedem Durchlauf, dass einer fertig ist - auch bei der Aufnahme,
 * deren eigener Interrupt nur Haelfte und Ende kennt. Alles mit 48000 Hz.
 * Die uebrigen Stimmen (ab EW_NV) sind frei fuer Musik (awe64d.c).
 *
 * Quellen: Stimmenregister wie beim EMU8000 (AWE32, Programmieranleitung von
 * Creative); Ports, Seitentabelle, Aufnahme und Interrupts nachgelesen am
 * Verhalten von 86Box (Datenblatt gibt es keines). Code eigen.
 *
 * Ablauf der Huelle:
 *   io, tab/tphys (32 KB, auf 4 KB) setzen, lphys/rphys (je 8 KB = EW_RING
 *   Werte, auf 4 KB), ew_tab, ew_init
 *   Start:     ew_start; Aufnahme (16 KB, 16 Bit stereo): ew_recstart
 *   Interrupt: ew_irq: Bit 0 Abschnitt (EW_SEG Rahmen) fertig, Bit 2 MPU-401
 */
#ifndef EMU8008_H
#define EMU8008_H
#include "hw.h"

#define EW_RING 4096U                   /* Rahmen im Ring                 */
#define EW_SEG  1024U                   /* Rahmen je Abschnitt            */

struct emu8008 {
    hwreg_t  io;
    uint32_t HWPTR tab;                 /* Seitentabelle, 8192 Eintraege  */
    uint32_t tphys, lphys, rphys;
    uint16_t sb;                        /* Ports des SB16-Teils oder 0    */
};

/* Ports: Datenbaenke zu 16 Bit ab 0, Zeiger, Status, ... */
enum { EW_D0 = 0, EW_VOICE = 4, EW_D4 = 8, EW_D5 = 0x0A, EW_D6 = 0x0C, EW_PTR = 0x0E,
       EW_STAT = 0x10, EW_MPU = 0x14, EW_INTEN = 0x18, EW_AC = 0x1C, EW_ACIDX = 0x1E };
/* Bank 0 (32 Bit) */
enum { EW_TABLE = 0, EW_CAP = 1, EW_LIEN = 0xE0, EW_LSMASK = 0xE4, EW_LEMASK = 0xE5,
       EW_LPEND = 0xE6, EW_LEPEND = 0xE7 };
#define EWS_LOOP    0x40UL              /* Bit 0-4: welche Stimme         */
#define EWS_MPU     0x100UL
#define EW_NV       3                   /* links, rechts, Takt            */

/* PCI 40h: OPL3 an 388h, MPU-401 an 330h, Sound Blaster (nur sein Mischer
   wird gebraucht, er regelt die Lautstaerke der FM) an 220h + n * 20h */
#define EW_LEGFM(n) (0x800C400FUL | (uint32_t)(n) << 16)
#define EW_LEGOFF   0x800C8000UL

static void ew_w32(struct emu8008 *c, uint8_t port, uint8_t idx, uint32_t v)
{
    hw_wr8(c->io, EW_PTR, idx);
    hw_wr32(c->io, port, v);
}

static void ew_w16(struct emu8008 *c, uint8_t port, uint8_t idx, uint16_t v)
{
    hw_wr8(c->io, EW_PTR, idx);
    hw_wr16(c->io, port, v);
}

static void ew_acw(struct emu8008 *c, uint8_t reg, uint16_t v)
{
    hw_wr8(c->io, EW_ACIDX, reg);
    hw_wr16(c->io, EW_AC, v);
}

static uint16_t ew_acr(struct emu8008 *c, uint8_t reg)
{
    hw_wr8(c->io, EW_ACIDX, reg);
    return hw_rd16(c->io, EW_AC);
}

/* Stimme aus */
static void ew_voff(struct emu8008 *c, uint8_t v)
{
    ew_w16(c, EW_D4, 0xA0 | v, 0x0080);         /* DCYSUSV: Huellkurve steht */
    ew_w32(c, EW_VOICE, 0x60 | v, 0x0000FFFFUL);        /* VTFT: stumm    */
    ew_w32(c, EW_VOICE, 0x40 | v, 0x0000FFFFUL);        /* CVCF           */
    ew_w32(c, EW_VOICE, 0x20 | v, 0);                   /* PTRX           */
    ew_w32(c, EW_VOICE, v, 0);                          /* CPF            */
}

/* Stimme vorbereiten: ab a, Schleife bis e, pan FFh links, 0 rechts */
static void ew_vset(struct emu8008 *c, uint8_t v, uint32_t a, uint16_t n, uint8_t pan, uint8_t att)
{
    ew_voff(c, v);
    ew_w16(c, EW_D4, 0x80 | v, 0x8000U);        /* ENVVOL: ohne Verzug    */
    ew_w16(c, EW_D4, 0xC0 | v, 0x8000U);        /* ENVVAL                 */
    ew_w16(c, EW_D4, 0xE0 | v, 0x7F7F);         /* DCYSUS                 */
    ew_w16(c, EW_D5, 0x80 | v, 0x7F7F);         /* ATKHLDV: sofort voll   */
    ew_w16(c, EW_D5, 0xA0 | v, 0x8000U);        /* LFO1VAL                */
    ew_w16(c, EW_D5, 0xC0 | v, 0x7F7F);         /* ATKHLD                 */
    ew_w16(c, EW_D5, 0xE0 | v, 0x8000U);        /* LFO2VAL                */
    ew_w16(c, EW_D6, v, 0xE000U);               /* IP: Tonhoehe 1:1       */
    ew_w16(c, EW_D6, 0x20 | v, (uint16_t)(0xFF00U | att));      /* IFATN  */
    ew_w16(c, EW_D6, 0x40 | v, 0);              /* PEFE, FMMOD, TREMFRQ,  */
    ew_w16(c, EW_D6, 0x60 | v, 0);              /* FM2FRQ2: keine Effekte */
    ew_w16(c, EW_D6, 0x80 | v, 0);
    ew_w16(c, EW_D6, 0xA0 | v, 0);
    ew_w32(c, EW_VOICE, 0xC0 | v, (uint32_t)pan << 24 | a);     /* PSST   */
    ew_w32(c, EW_VOICE, 0xE0 | v, a + n);                       /* CSL    */
    ew_w32(c, EW_D4, v, a);                                     /* CCCA   */
}

static void ew_von(struct emu8008 *c, uint8_t v, uint8_t loud)
{
    ew_w32(c, EW_VOICE, 0x60 | v, loud ? 0xFFFFFFFFUL : 0x0000FFFFUL);  /* VTFT */
    ew_w32(c, EW_VOICE, 0x40 | v, loud ? 0xFFFFFFFFUL : 0x0000FFFFUL);  /* CVCF */
    ew_w16(c, EW_D4, 0xA0 | v, 0x7F7F);                 /* Huellkurve an  */
    ew_w32(c, EW_VOICE, 0x20 | v, 0x40000000UL);        /* PTRX           */
    ew_w32(c, EW_VOICE, v, 0x40000000UL);               /* CPF: laufen    */
}

/* Seiten der Karte (2048 Werte): 1-2 links, 5-6 rechts. Dahinter liegt noch
   einmal der Anfang, denn die Interpolation liest ueber das Ende hinaus.
   Alles uebrige zeigt auf vorhandenen Speicher. */
#define EW_L    0x0800UL
#define EW_R    0x2800UL

static void ew_page(struct emu8008 *c, uint16_t n, uint32_t phys)
{
    c->tab[n] = phys << 1 | n;
}

static void ew_sbw(struct emu8008 *c, uint8_t reg, uint8_t v)
{
    hw_wr8(c->sb, 4, reg);
    hw_wr8(c->sb, 5, v);
}

/* Seitentabelle, einmal vor dem ersten ew_init: Eintraege der Huelle (Klaenge
   der Wavetable, Seiten ab 8) ueberstehen so den Schlaf */
static void ew_tab(struct emu8008 *c)
{
    uint16_t i;
    for (i = 0; i < 8192; i++)
        ew_page(c, i, c->lphys);
    ew_page(c, 2, c->lphys + 4096);
    ew_page(c, 5, c->rphys);
    ew_page(c, 6, c->rphys + 4096);
    ew_page(c, 7, c->rphys);
}

/* PCI 40h (EW_LEGFM, EW_LEGOFF) stellt die Huelle vorher ein */
static void ew_init(struct emu8008 *c)
{
    uint16_t i;
    hw_wr16(c->io, EW_INTEN, 0);
    for (i = 0; i < 32; i++)
        ew_voff(c, (uint8_t)i);
    ew_w32(c, EW_D0, EW_CAP, 0);
    ew_w32(c, EW_D0, EW_TABLE, c->tphys);
    ew_w16(c, EW_D4, 0x3D, 0x0059);             /* HWCF1-3, wie Creative  */
    ew_w16(c, EW_D4, 0x3E, 0x0020);
    ew_w16(c, EW_D4, 0x3F, 0x0026);
    ew_w32(c, EW_D0, EW_LIEN, 0);
    ew_w32(c, EW_D0, EW_LSMASK, 0xFFFFFFFFUL);  /* nur das Ende der Schleife */
    ew_w32(c, EW_D0, EW_LEMASK, 0);
    ew_w32(c, EW_D0, EW_LPEND, 0xFFFFFFFFUL);
    ew_w32(c, EW_D0, EW_LEPEND, 0xFFFFFFFFUL);
    hw_wr32(c->io, EW_STAT, 0xFFFFFFFFUL);
    ew_acw(c, 0x00, 0);
    ew_acw(c, 0x02, 0);                         /* Gesamt                 */
    ew_acw(c, 0x18, 0x0808);                    /* PCM: 0 dB              */
    ew_acw(c, 0x0C, 0x8008U);
    ew_acw(c, 0x0E, 0x8008U);                   /* Mikrofon nicht mithoeren */
    ew_acw(c, 0x10, 0x0808);
    ew_acw(c, 0x12, 0x0808);
    if (c->sb) {
        ew_sbw(c, 0x30, 0xF8);
        ew_sbw(c, 0x31, 0xF8);
        ew_sbw(c, 0x34, 0xC8);
        ew_sbw(c, 0x35, 0xC8);
    }
    hw_wr16(c->io, EW_INTEN, 0x0002);           /* MPU-401                */
}

/* Aufnahme: 0 Mikrofon, 1 Line */
static void ew_source(struct emu8008 *c, uint8_t n)
{
    ew_acw(c, 0x1A, n ? 0x0404 : 0);
    ew_acw(c, 0x1C, n ? 0 : 0x0606);            /* +9 dB                  */
}

static void ew_stop(struct emu8008 *c)
{
    uint8_t v;
    ew_w32(c, EW_D0, EW_LIEN, 0);
    for (v = 0; v < EW_NV; v++)
        ew_voff(c, v);
    ew_w32(c, EW_D0, EW_CAP, 0);
    ew_w32(c, EW_D0, EW_LPEND, 7);
    hw_wr32(c->io, EW_STAT, 0x0003005FUL);
}

static void ew_clock(struct emu8008 *c)
{
    ew_vset(c, 2, EW_L, EW_SEG, 0, 0xFF);
    ew_w32(c, EW_D0, EW_LIEN, 4);
}

static void ew_start(struct emu8008 *c)
{
    ew_stop(c);
    ew_vset(c, 0, EW_L, EW_RING, 0xFF, 0);
    ew_vset(c, 1, EW_R, EW_RING, 0, 0);
    ew_clock(c);
    ew_von(c, 0, 1);
    ew_von(c, 1, 1);
    ew_von(c, 2, 0);                    /* zuletzt: nie zu frueh          */
}

/* phys: 16 KB auf 4 KB */
static void ew_recstart(struct emu8008 *c, uint32_t phys)
{
    ew_stop(c);
    ew_clock(c);
    ew_w32(c, EW_D0, EW_CAP, phys | 0x0300 | 19);       /* stereo, 48000 Hz, */
    ew_von(c, 2, 0);                                    /* 8 KB je Kanal  */
}

static uint8_t ew_irq(struct emu8008 *c)
{
    uint32_t s = hw_rd32(c->io, EW_STAT);
    uint8_t r = 0, p;
    if (s & EWS_MPU)
        r = 4;
    if (s & EWS_LOOP) {
        p = hw_rd8(c->io, EW_PTR);
        ew_w32(c, EW_D0, EW_LPEND, 1UL << ((uint8_t)s & 31));
        hw_wr8(c->io, EW_PTR, p);
        if (((uint8_t)s & 31) == 2)
            r |= 1;
    }
    s &= 0x0003005FUL;                  /* den Rest der MPU-401 leert das Lesen */
    if (s)
        hw_wr32(c->io, EW_STAT, s);
    return r;
}

/* Gesamt, Digital, CD, Line, Mikrofon ueber den Codec (AC'97), wie ich_mixer;
   FM ueber den SB16-Teil */
static uint8_t ew_mixer(struct emu8008 *c, uint8_t n, uint8_t v)
{
    static const uint8_t regs[6] = { 0x02, 0x18, 0, 0x12, 0x10, 0x0E };
    uint8_t r = n > 5 ? 0 : regs[n], null = n ? 8 : 0;
    uint16_t x;
    if (n == 2 && c->sb) {
        if (v != 0xFF) {
            x = (uint8_t)((uint8_t)((v * 31U + 50) / 100) << 3);
            ew_sbw(c, 0x34, (uint8_t)x);
            ew_sbw(c, 0x35, (uint8_t)x);
        }
        hw_wr8(c->sb, 4, 0x34);
        return (uint8_t)(((hw_rd8(c->sb, 5) >> 3) * 100U + 15) / 31);
    }
    if (!r)
        return 0xFF;
    if (v != 0xFF) {
        if (n == 0 && c->sb) {          /* auch fuer die FM               */
            x = (uint8_t)((uint8_t)((v * 31U + 50) / 100) << 3);
            ew_sbw(c, 0x30, (uint8_t)x);
            ew_sbw(c, 0x31, (uint8_t)x);
        }
        x = ((100 - v) * 31U + 50) / 100 * (31 - null) / 31 + null;
        ew_acw(c, r, v ? (uint16_t)(x << 8 | x) : 0x8000U);
    }
    x = ew_acr(c, r);
    if (x & 0x8000U)
        return 0;
    x &= 31;
    return (uint8_t)(x <= null ? 100 : 100 - ((x - null) * 100U + (31 - null) / 2) / (31 - null));
}

#endif
