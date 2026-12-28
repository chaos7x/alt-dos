/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Ton-CDs: cdaudio.c, iso9660.c und die Laufwerke (drivers/dma.c) */
#ifndef CD_H
#define CD_H

#include "drivers/dma.h"

#define CD_FRAME    2352u               /* 1/75 s */
#define CD_PAGES(n) (((n) * CD_FRAME + PAGE_SIZE - 1) / PAGE_SIZE)

/* n Rahmen ab f nach page; wie cd_cmd. b ist ein CD-Laufwerk */
int  cd_frames(struct blkdev *b, uint32_t f, uint32_t n, const uint32_t *page);
int  cd_toc(struct blkdev *b, struct nk_cdtoc *t);      /* 0 oder NK_E_* */
int  cdda_mount(struct volume *v);      /* NK_E_FORMAT: beginnt nicht mit Ton */
int32_t cd_ctl(struct volume *v, uint32_t op, uint32_t a, uint32_t b);

#endif
