/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fensterbibliothek: nebenher arbeiten, Werte spielen und aufnehmen */
#ifndef PCM_H
#define PCM_H
#include "../prog/nk.h"

/* Eine Arbeit nebenher, in einem eigenen Thread. fn haelt sich an die native API: es
 * kennt weder Fenster noch die Sperre der Bibliothek */
struct job {
    void (*fn)(void *who);
    void *who;
    uint8_t *stack;
    int32_t wake, done;                 /* Ereignisse; done bleibt gesetzt */
    uint8_t made;
    volatile uint8_t stop;
};
int  job_start(struct job *j, void (*fn)(void *), void *who);
void job_ask(struct job *j);            /* aufhoeren: stop, wake */
void job_wait(struct job *j);

/* Werte einer Datei (oder woher auch immer) spielen */
struct pcm {
    struct job j;
    uint32_t (*fill)(void *who, uint8_t *b, uint32_t n);        /* 0 = zu Ende */
    void *who;
    uint8_t *room;
    volatile int32_t out;               /* -1 = zu */
    volatile uint32_t put;              /* Byte an den Kernel */
    uint32_t bps, last;
    volatile uint8_t busy;
};
int  pcm_open(struct pcm *p, const struct nk_sndfmt *f);        /* 0 oder NK_E_* */
int  pcm_start(struct pcm *p, uint32_t (*fill)(void *, uint8_t *, uint32_t), void *who);
uint32_t pcm_heard(struct pcm *p);      /* Byte, die zu hoeren waren */
void pcm_stop(struct pcm *p);

/* Werte aufnehmen: sink bekommt sie in seinem Thread; 0 = genug */
struct pcmrec {
    struct job j;
    int  (*sink)(void *who, const uint8_t *b, uint32_t n);
    void *who;
    uint8_t *room;
    int32_t in;
    volatile uint8_t busy, bad;         /* bad: die Karte liefert nichts */
};
int  rec_start(struct pcmrec *p, const struct nk_sndfmt *f,
               int (*sink)(void *, const uint8_t *, uint32_t), void *who);      /* 0, NK_E_* */
void rec_stop(struct pcmrec *p);        /* danach hat sink alles */
#endif
