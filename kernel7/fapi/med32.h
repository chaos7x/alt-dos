/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - was die Medien-Bibliothek (apps/medlib.c) hier anders braucht als in
 * der 6.x: Threads, Marke "hier laeuft ein Film", Kopieren. Siehe fapi/media.c */
#ifndef MED32_H
#define MED32_H
#include <stddef.h>
#include "../prog/nk.h"
void *memcpy(void *d, const void *s, size_t n);

/* vorwaerts wie REP MOVSB, d darf vor s liegen und ueberlappen. Haelt zugleich
 * die Reihenfolge der Zugriffe fest: danach darf die andere Seite nachsehen */
static inline void seg_copy(unsigned ds, unsigned si, unsigned es, unsigned di, unsigned n)
{
    unsigned s = ds + si, d = es + di, k = n >> 2;
    __asm__ volatile("rep movsl\n mov %3, %2\n rep movsb"
                     : "+S"(s), "+D"(d), "+c"(k) : "r"(n & 3) : "memory", "cc");
}
#define FP_SEG(p)       0U
#define FP_OFF(p)       ((unsigned)(p))
#define MD_BARRIER()    __asm__ volatile("" : : : "memory")

/* Thread: fn endet mit med_end, das danach live loescht. Ab dann gehoert der
 * Stapel wieder dem Programm */
int  med_thread(void (*fn)(void), void *sp, unsigned prio);
void med_end(volatile unsigned char *live) __attribute__((noreturn));


/* Speicher fuer n Byte Bild, den der Anzeigedienst mitbenutzen kann (GuiVideoOpen);
 * dahinter ist Platz fuer struct dm_shown. Ergebnis wie DosAllocMem */
#define MED_AREA(n)     (((n) + 8 + 4095) & ~4095U)
unsigned med_pic(unsigned n);

/* Diese Marke haelt, wer einen Film mit Ton offen hat; 0 = haelt schon ein anderer */
unsigned med_mark(void);
void med_unmark(unsigned m);
int  med_marked(void);                  /* haelt sie jemand? */
#endif
