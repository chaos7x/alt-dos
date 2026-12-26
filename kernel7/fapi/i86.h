/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fernzeiger der 6.x fuer gemeinsame Quellen: ein "Selektor" ist
 * hier die Adresse aus DosAllocSeg. */
#ifndef I86_H
#define I86_H
#define __far
#define __near
#define MK_FP(s, o)     ((void *)((unsigned)(s) + (unsigned)(o)))
#endif
