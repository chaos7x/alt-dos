/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Platten-Cache: Eintraege, gemeinsam fuer kernel.c und cdra.c (bc_gather) */
#ifndef BCACHE_H
#define BCACHE_H
#define BC_HASH     1024
#define BC_END      0xFFFFu
struct bce {
    unsigned long lba;                  /* erster Sektor des Blocks      */
    signed char   dev;                  /* -1 = frei                     */
    unsigned char valid, dirty, ref;    /* Bit s: Sektor lba + s         */
    unsigned      next;                 /* Hash-Kette                    */
    pg_t          pg;                   /* Seite der Daten (nur in geraden
                                           Eintraegen: Block i und i + 1) */
};
#define BC_PER      4096u               /* Eintraege je Segment (56 KB)  */
#define BC_NSEG     4
extern unsigned bc_esel[BC_NSEG], bc_hoff, bc_wsel;
#define BCE(i)  bc_e(i)
#define BCH(h)  (((unsigned __far *)MK_FP(bc_esel[0], bc_hoff))[h])
/* Hash aus Geraet und Blockanfang (untere/obere 16 Bit) */
#define BC_HASHV(dev, lo, hi) \
    ((((lo) >> 2) ^ ((lo) >> 12) ^ ((hi) << 4) ^ ((unsigned)(dev) << 7)) & (BC_HASH - 1))
#endif
