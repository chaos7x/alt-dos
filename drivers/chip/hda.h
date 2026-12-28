/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Intel High Definition Audio (Rechner ab 2004; in QEMU und
 * Proxmox intel-hda und ich9-intel-hda), fuer 7.x; Regeln und Zugriffsnamen: hw.h.
 * Nachschlagewerk: Intel "High Definition Audio Specification 1.0a".
 *
 * Befehle gehen einzeln ueber die Immediate-Register: ohne Ringe, und nach dem
 * Einrichten fallen kaum welche an. Gesucht wird je Codec der Weg von jedem
 * Anschluss (Line, Lautsprecher, Kopfhoerer) zu einem Wandler; alle Wandler
 * hoeren auf denselben Strom.
 *
 * Ablauf der Huelle:
 *   reg; hda_reset(c, 0), 1 ms, hda_reset(c, 1), bis hda_up, dann 1 ms; hda_init,
 *   danach je Codec, dessen Bit in c->there steht, hda_codec bis es 1 liefert
 *   Start:     mem/lphys (256 Byte, auf 128), phys, seg, nseg (hoechstens 16), fmt
 *              (hda_fmt), hda_start
 *   Interrupt: hda_irq != 0: ein Abschnitt ist fertig
 */
#ifndef HDA_H
#define HDA_H
#include "hw.h"

#define HDA_WAY     6                   /* Knoten auf einem Weg           */
#define HDA_AMPS    8

struct hda {
    /* von der Huelle */
    HWREGS   reg;
    uint32_t HWPTR mem;
    uint32_t lphys, phys, seg;
    uint8_t  nseg;
    uint16_t fmt;
    /* Ergebnisse */
    uint16_t there;                     /* Codecs, nach hda_up            */
    uint32_t rates;                     /* Bit 5: 44100, Bit 6: 48000     */
    uint8_t  pins;                      /* gefundene Anschluesse          */
    /* intern */
    uint16_t sd;                        /* Register des Stroms            */
    uint8_t  cad, off;
    uint8_t  way[HDA_WAY], sel[HDA_WAY], len[HDA_WAY];
    struct { uint8_t cad, nid, max; } amp[HDA_AMPS];    /* Regler         */
    uint8_t  namp;
};

enum { HD_GCAP = 0, HD_GCTL = 8, HD_STATESTS = 0x0E, HD_INTCTL = 0x20, HD_ICOI = 0x60,
       HD_ICII = 0x64, HD_ICIS = 0x68, HD_SD = 0x80 };
enum { HS_CTL = 0, HS_STS = 3, HS_POS = 4, HS_LEN = 8, HS_LVI = 0x0C, HS_FMT = 0x12,
       HS_LIST = 0x18, HS_LISTHI = 0x1C };

/* so breit, wie das Register ist: QEMU kennt nur das */
#define hda_rd16(c, r)      (*(volatile uint16_t HWPTR)((c)->reg + (r)))

static void hda_reset(struct hda *c, uint8_t on)
{
    hm_wr32(c->reg, HD_GCTL, on);
}

/* 1 = die Karte lebt, 2 = und wenigstens ein Codec hat sich gemeldet */
static uint8_t hda_up(struct hda *c)
{
    if (!(hm_rd8(c->reg, HD_GCTL) & 1))
        return 0;
    c->there = hda_rd16(c, HD_STATESTS) & 0x7FFF;
    return c->there ? 2 : 1;
}

/* Befehl an Knoten nid. verb F00h und 700h ff. mit 8 Bit, 200h und 300h mit 16 */
static uint32_t hda_cmd(struct hda *c, uint8_t nid, uint16_t verb, uint16_t v)
{
    uint32_t w = (uint32_t)c->cad << 28 | (uint32_t)nid << 20;
    uint16_t n;
    w |= (uint32_t)verb << 8 | v;
    for (n = 0; n < 20000 && hm_rd8(c->reg, HD_ICIS) & 1; n++)
        ;
    hm_wr16(c->reg, HD_ICIS, 2);
    hm_wr32(c->reg, HD_ICOI, w);
    hm_wr16(c->reg, HD_ICIS, 1);
    for (n = 0; n < 20000; n++)
        if ((hm_rd8(c->reg, HD_ICIS) & 3) == 2)
            return hm_rd32(c->reg, HD_ICII);
    return 0;
}
#define hda_par(c, nid, p)  hda_cmd(c, nid, 0xF00, p)

static void hda_init(struct hda *c)
{
    uint8_t in = (uint8_t)(hda_rd16(c, HD_GCAP) >> 8) & 15;     /* erst die Eingaenge */
    c->sd = HD_SD + in * 0x20;
    c->pins = c->namp = 0;
    c->rates = 0x60;
    hm_wr32(c->reg, HD_INTCTL, 0x80000000UL | 1UL << in);
}

/* Eingang k von Knoten nid */
static uint8_t hda_input(struct hda *c, uint8_t nid, uint8_t k)
{
    uint8_t n = (uint8_t)hda_par(c, nid, 0x0E), i, at, last = 0;
    uint32_t v;
    uint16_t e;
    if (n & 0x80) {                     /* lange Eintraege: zwei je Antwort */
        v = hda_cmd(c, nid, 0xF02, k & ~1);
        return (uint8_t)(k & 1 ? v >> 16 : v);
    }
    for (i = at = 0; i < (n & 0x7F); i++) {     /* Bit 7: Bereich ab dem vorigen */
        v = hda_cmd(c, nid, 0xF02, i & ~3);
        e = (uint16_t)(i & 2 ? v >> 16 : v);
        e = i & 1 ? e >> 8 : e & 0xFF;
        if (e & 0x80) {
            if (k < at + (e & 0x7F) - last)
                return last + 1 + k - at;
            at += (e & 0x7F) - last;
        } else if (at++ == k)
            return (uint8_t)e;
        last = e & 0x7F;
    }
    return 0;
}

/* Tiefensuche von way[0] (Anschluss) zu einem Wandler; Laenge des Wegs oder 0 */
static uint8_t hda_find(struct hda *c)
{
    uint8_t d = 0, t, nid;
    c->sel[0] = 0;
    c->len[0] = (uint8_t)hda_par(c, c->way[0], 0x0E) & 0x7F;
    for (;;) {
        if (c->sel[d] >= c->len[d]) {
            if (!d--)
                return 0;
            c->sel[d]++;
            continue;
        }
        nid = hda_input(c, c->way[d], c->sel[d]);
        t = (uint8_t)(hda_par(c, nid, 9) >> 20) & 15;
        if (nid && t == 0) {                    /* Wandler                */
            c->way[d + 1] = nid;
            return d + 2;
        }
        if (nid && (t == 2 || t == 3) && d + 2 < HDA_WAY) {
            d++;
            c->way[d] = nid;
            c->sel[d] = 0;
            c->len[d] = (uint8_t)hda_par(c, nid, 0x0E) & 0x7F;
            continue;
        }
        c->sel[d]++;
    }
}

/* Verstaerker eines Knotens auf 0 dB bzw. den hoechsten Wert darunter */
static void hda_amp(struct hda *c, uint8_t nid, uint8_t in, uint8_t note)
{
    uint32_t w = hda_par(c, nid, 9), a;
    if (in >= 0x10 ? !(w & 4) : !(w & 2))       /* 10h = Ausgang          */
        return;
    a = hda_par(c, w & 8 ? nid : 1, in >= 0x10 ? 0x12 : 0x0D);
    hda_cmd(c, nid, 0x300, (in >= 0x10 ? 0xB000 : 0x7000 | (uint16_t)in << 8) |
                           ((uint16_t)a & 0x7F));
    if (note && (a >> 8 & 0x7F) && c->namp < HDA_AMPS) {
        c->amp[c->namp].cad = c->cad;
        c->amp[c->namp].nid = nid;
        c->amp[c->namp++].max = (uint8_t)a & 0x7F;
    }
}

/* einen Codec einrichten. 1 = fertig, 0 = noch einmal rufen (nach etwa 10 ms:
   die Knoten bekommen gerade Strom) */
static uint8_t hda_codec(struct hda *c, uint8_t cad, uint8_t again)
{
    uint32_t v, w;
    uint8_t fg, nid, end, dev, n, i;
    c->cad = cad;
    v = hda_par(c, 0, 4);
    fg = (uint8_t)(v >> 16);
    for (end = (uint8_t)(fg + (uint8_t)v); fg < end; fg++)
        if ((hda_par(c, fg, 5) & 0xFF) == 1)
            break;
    if (fg == end)
        return 1;                       /* nur ein Modem                  */
    v = hda_par(c, fg, 4);
    nid = (uint8_t)(v >> 16);
    end = (uint8_t)(nid + (uint8_t)v);
    if (!again) {
        hda_cmd(c, fg, 0x705, 0);
        for (; nid < end; nid++)
            if (hda_par(c, nid, 9) & 0x400)
                hda_cmd(c, nid, 0x705, 0);
        return 0;
    }
    for (; nid < end; nid++) {
        if (((uint8_t)(hda_par(c, nid, 9) >> 20) & 15) != 4)
            continue;
        v = hda_cmd(c, nid, 0xF1C, 0);
        dev = (uint8_t)(v >> 20) & 15;
        w = hda_par(c, nid, 0x0C);
        /* angeschlossen; Line, Lautsprecher, Kopfhoerer; kann ausgeben */
        if ((v >> 30) == 1 || dev > 2 || !(w & 0x10))
            continue;
        c->way[0] = nid;
        n = hda_find(c);
        if (!n)
            continue;
        for (i = 0; i < n; i++) {
            if (i + 1 < n) {
                if (c->len[i] > 1)
                    hda_cmd(c, c->way[i], 0x701, c->sel[i]);
                hda_amp(c, c->way[i], c->sel[i], 0);
            }
            hda_amp(c, c->way[i], 0x10, i + 1 == n);
        }
        hda_cmd(c, nid, 0x707, dev == 2 ? 0xC0 : 0x40);
        if (w & 0x10000UL)              /* Endverstaerker                 */
            hda_cmd(c, nid, 0x70C, 2);
        i = c->way[n - 1];
        hda_cmd(c, i, 0x706, 0x10);     /* Strom 1, ab Kanal 0            */
        v = hda_par(c, i, 0x0A);
        if (!v)
            v = hda_par(c, fg, 0x0A);
        c->rates &= v;
        c->pins++;
    }
    return 1;
}

/* 16 Bit stereo mit 48000 oder 44100 Hz */
static uint16_t hda_fmt(uint8_t r44) { return r44 ? 0x4011 : 0x0011; }

/* das Format auch den Wandlern sagen (Verb 2h) */
static void hda_tell(struct hda *c, uint8_t cad)
{
    uint32_t v;
    uint8_t fg, nid, end;
    c->cad = cad;
    v = hda_par(c, 0, 4);
    for (fg = (uint8_t)(v >> 16), end = (uint8_t)(fg + (uint8_t)v); fg < end; fg++)
        if ((hda_par(c, fg, 5) & 0xFF) == 1)
            break;
    v = hda_par(c, fg, 4);
    for (nid = (uint8_t)(v >> 16), end = (uint8_t)(nid + (uint8_t)v); nid < end; nid++)
        if (!((uint8_t)(hda_par(c, nid, 9) >> 20) & 15))
            hda_cmd(c, nid, 0x200, c->fmt);
}

static void hda_stop(struct hda *c)
{
    uint16_t n;
    hm_wr8(c->reg, c->sd + HS_CTL, 0);
    for (n = 0; n < 10000 && hm_rd8(c->reg, c->sd + HS_CTL) & 2; n++)
        ;
    hm_wr8(c->reg, c->sd + HS_CTL, 1);          /* zuruecksetzen          */
    for (n = 0; n < 10000 && !(hm_rd8(c->reg, c->sd + HS_CTL) & 1); n++)
        ;
    hm_wr8(c->reg, c->sd + HS_CTL, 0);
    for (n = 0; n < 10000 && hm_rd8(c->reg, c->sd + HS_CTL) & 1; n++)
        ;
    hm_wr8(c->reg, c->sd + HS_STS, 0x1C);
}

static void hda_start(struct hda *c)
{
    uint8_t i;
    uint32_t a = c->phys, n = 0;
    hda_stop(c);
    for (i = 0; i < c->nseg; i++, a += c->seg, n += c->seg) {
        c->mem[i * 4] = a;
        c->mem[i * 4 + 1] = 0;
        c->mem[i * 4 + 2] = c->seg;
        c->mem[i * 4 + 3] = 1;
    }
    hm_wr32(c->reg, c->sd + HS_LIST, c->lphys);
    hm_wr32(c->reg, c->sd + HS_LISTHI, 0);
    hm_wr32(c->reg, c->sd + HS_LEN, n);
    hm_wr16(c->reg, c->sd + HS_LVI, c->nseg - 1);
    hm_wr16(c->reg, c->sd + HS_FMT, c->fmt);
    hm_wr8(c->reg, c->sd + HS_CTL + 2, 0x10);   /* Strom 1                */
    hm_wr8(c->reg, c->sd + HS_CTL, 6);          /* laufen, Interrupt je Stueck */
}

/* Stelle im Ring (Byte) */
static uint32_t hda_pos(struct hda *c)
{
    return hm_rd32(c->reg, c->sd + HS_POS);
}

static uint8_t hda_irq(struct hda *c)
{
    uint8_t s = hm_rd8(c->reg, c->sd + HS_STS) & 0x1C;
    if (s)
        hm_wr8(c->reg, c->sd + HS_STS, s);
    return s;
}

/* wie sb_mixer; der Regler sitzt an den Wandlern, also am digitalen Ton */
static uint8_t hda_mixer(struct hda *c, uint8_t n, uint8_t v)
{
    uint8_t i, x;
    if (n != 1 || !c->namp)
        return 0xFF;
    for (i = 0; i < c->namp && v != 0xFF; i++) {
        c->cad = c->amp[i].cad;
        x = (uint8_t)((c->amp[i].max * (uint16_t)v + 50) / 100);
        hda_cmd(c, c->amp[i].nid, 0x300, 0xB000 | (v ? x : 0x80));
    }
    return v;
}

#endif
