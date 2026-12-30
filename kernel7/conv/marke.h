/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Laufwerke umwandeln: die Marke im Bootsektor und das Umschalten, fuer conv.c
 * und den Kernel (fs.c). boot/convboot.asm macht dasselbe, wenn der Rechner vom Laufwerk
 * startet.
 *
 * Solange die Marke dasteht, ist das neue Dateisystem fertig, aber ein Teil seiner Seiten
 * liegt noch woanders. Umschalten darf beliebig oft von vorn beginnen: die Quellen bleiben
 * bis zum Schluss stehen. */
#ifndef MARKE_H
#define MARKE_H
#include <stdint.h>

#define MARKE_AT    16                  /* im Bootsektor; davor Sprung und Kennung */
#define MARKE_NAME  "ATCONV  "          /* bei 3 */
struct marke {
    uint32_t phase;                     /* 0 = Seiten kopieren, 1 = fertig, faengt bei shift an */
    uint32_t start;                     /* Laufwerk auf der Platte (fuer das BIOS) */
    uint32_t shift;                     /* das neue beginnt so viele Sektoren spaeter; Seiten
                                         * zaehlen ab dort */
    uint32_t first;                     /* erste Seite der Liste, ~0 = keine */
    uint32_t zero;                      /* Schattenseite von Seite 0, kommt zuletzt */
    uint32_t sectors;                   /* des neuen */
    uint32_t sum;                       /* marke_sum mit sum = 0 */
};
#define LISTE_MAGIC 0x314C5643UL        /* "CVL1" */
#define LISTE_N     510
struct liste {                          /* eine Seite */
    uint32_t magic, next, n, sum;
    struct { uint32_t to, from; } e[LISTE_N];   /* from ~0 = Nullen */
};

static inline uint32_t marke_sum(const uint32_t *p, uint32_t n)
{
    uint32_t s = 0x41544456UL;
    while (n--)
        s = (s << 5 | s >> 27) + *p++;
    return s;
}

/* rd, wr: n Sektoren ab dem alten Anfang, 0 = gut; l, b: je eine Seite; sec: 512 Byte mit
 * dem Bootsektor. 0 = fertig, der neue Bootsektor steht da */
struct marke_io {
    int (*rd)(void *x, uint32_t sec, uint32_t n, void *d);
    int (*wr)(void *x, uint32_t sec, uint32_t n, const void *d);
    int (*sync)(void *x);
    void *x;
};
static int marke_run(const struct marke_io *io, uint8_t *sec, struct liste *l, uint8_t *b)
{
    struct marke *m = (struct marke *)(sec + MARKE_AT);
    uint32_t p, i, s, n;
    if (m->phase)
        return 0;
    for (p = m->first; p != ~(uint32_t)0; p = l->next) {
        if (io->rd(io->x, m->shift + (p << 3), 8, l))
            return -1;
        s = l->sum;
        l->sum = 0;
        if (l->magic != LISTE_MAGIC || l->n > LISTE_N || marke_sum((uint32_t *)l, 1024) != s)
            return -1;
        for (i = 0; i < l->n; i++) {
            s = l->e[i].to << 3;
            n = m->sectors - s < 8 ? m->sectors - s : 8;
            if (l->e[i].from == ~(uint32_t)0)
                __builtin_memset(b, 0, 4096);
            else if (io->rd(io->x, m->shift + (l->e[i].from << 3), 8, b))
                return -1;
            if (io->wr(io->x, m->shift + s, n, b))
                return -1;
        }
    }
    if (io->rd(io->x, m->shift + (m->zero << 3), 8, b) || io->wr(io->x, m->shift + 1, 7, b + 512) ||
        io->sync(io->x) || io->wr(io->x, m->shift, 1, b))
        return -1;
    if (m->shift) {
        m->phase = 1;
        m->sum = 0;
        m->sum = marke_sum((uint32_t *)m, sizeof *m / 4);
        if (io->sync(io->x) || io->wr(io->x, 0, 1, sec))
            return -1;
    }
    return io->sync(io->x);
}
static inline int marke_ok(const uint8_t *sec)
{
    struct marke m;
    uint32_t s;
    __builtin_memcpy(&m, sec + MARKE_AT, sizeof m);
    s = m.sum;
    m.sum = 0;
    return !__builtin_memcmp(sec + 3, MARKE_NAME, 8) && marke_sum((uint32_t *)&m, sizeof m / 4) == s;
}
#endif
