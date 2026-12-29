/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Soundkarten: was sound.c (Mischer) von einem Treiber braucht.
 * Es gilt die erste Karte, die sich meldet. Alle Aufrufe [T], immer nur einer. */
#ifndef SND_H
#define SND_H

#include "pci.h"
#include "nkapi.h"

#define SND_SEGS    8                   /* Abschnitte im Ring */

struct sndcard {
    char name[48];
    uint32_t caps;                      /* NKSC_* */
    uint8_t ch, bits;                   /* 2 und 16, nur alte SB weniger */
    uint8_t swap;                       /* rechts zuerst (SB Pro) */
    uint32_t minrate, maxrate;
    /* naechste Rate, die geht; 0: jede zwischen min und max */
    uint32_t (*rate)(uint32_t want);
    /* Ring bei pmem_snd aus SND_SEGS Stuecken zu seg Byte im Kreis spielen */
    void (*start)(uint32_t rate, uint32_t seg);
    void (*stop)(void);
    unsigned (*pos)(void);              /* Stelle: Byte im Ring */
    void (*full)(unsigned k);           /* 0 oder: Abschnitt k ist neu gefuellt */
    int (*mixer)(unsigned n, int v);    /* NKSM_*, 0-100; -1 = hat sie nicht */
    /* FM und MIDI, nur mit NKSC_* */
    void (*fm)(unsigned reg, uint8_t v);
    void (*fm_reset)(void);
    int (*midi)(uint8_t b);             /* 0 = gerade nicht */
    /* Aufnahme, nur mit NKSC_REC: Ring bei pmem_rec, sonst wie oben. recfmt waehlt die
     * Rate (moeglichst nicht unter want) und stellt rch und rbits ein */
    uint8_t rch, rbits;
    uint8_t same;                       /* ein Takt fuer beide Richtungen */
    uint32_t (*recfmt)(uint32_t want, unsigned ch);
    void (*recstart)(uint32_t rate, uint32_t seg);
    void (*recstop)(void);
    unsigned (*recpos)(void);
    int (*source)(unsigned n);          /* 0 Mikrofon, 1 Line; 0 = hat sie nicht */
    /* MIDI-Eingang, nur mit NKSC_MIDIIN */
    void (*midi_rx)(void);              /* [I] alles Wartende an snd_midi */
    uint8_t midi_irq;                   /* meldet sich selbst; sonst wird gefragt */
};
void snd_card(const struct sndcard *c); /* melden; c bleibt */
void snd_tick(void);                    /* [I] ein Abschnitt ist fertig */
void snd_midi(uint8_t b);               /* [I] */
const char *isasnd_find(struct sndcard *m, int *fm);    /* isasnd.c, fuer sb.c */

#endif
