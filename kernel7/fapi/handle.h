/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32, innen: Handles, die nicht einfach Dateien sind.
 * npipe.o kommt nur in Programme, die etwas daraus rufen (DosComCtl,
 * DosQNmPipeState ...) oder mit -u lib_com_open gelinkt sind; fuer alle anderen
 * ist COM1 ein Name wie jeder andere, und sie bleiben klein */
#ifndef HANDLE_H
#define HANDLE_H

/* Arten neben NKH_* */
#define LIBH_COM        32
#define LIBH_NMPIPE     33

#ifdef WEAK_HERE
#define WEAK
#else
#define WEAK __attribute__((weak))
#endif

unsigned lib_made(int32_t h, unsigned art);
WEAK int      lib_npipe_open(const char *name, unsigned *h);  /* 1 = war eine */
WEAK int      lib_com_open(const char *name, unsigned *h);
WEAK unsigned lib_dev_read(unsigned h, void *buf, unsigned n);
WEAK unsigned lib_dev_write(unsigned h, const void *buf, unsigned n);
WEAK void     lib_dev_close(unsigned h);     /* vor NK_CLOSE */

#endif
