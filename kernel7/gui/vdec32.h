/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - was gui/vdec.c (6.x) aus gui.h braucht, fuer 32 Bit
 *
 * Ein "Segment" ist hier die Nummer eines Speicherblocks in vd_block. */
#ifndef VDEC32_H
#define VDEC32_H
#include <stdint.h>
#include <stddef.h>
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
#define FAR
#define __far
#ifdef GI_H                             /* avi.c: WORD ist sonst unsigned */
#define WORD uint16_t
#else
typedef uint8_t BYTE;
typedef uint16_t WORD;
typedef unsigned long DWORD;            /* 32 Bit wie long */
#endif
extern uint8_t *vd_block[];
uint16_t seg_new(uint16_t n);           /* avi.c; 0 = kein Speicher */
void seg_del(uint16_t s);
#define MKFP(s, o)      ((void *)(vd_block[s] + (WORD)(o)))
#define fmemcpy(d, s, n) memcpy((d), (s), (n))
#define fmemset(d, v, n) memset((d), (v), (n))
/* Punktwerte der Karte (VO_DEV) gibt es hier nicht: der Anzeigedienst bekommt
 * 00RRGGBB (VO_32) oder ein Bild mit Farbtabelle */
static inline WORD gdi_vfmt(void) { return 0; }
static inline void gdi_vpx(const BYTE *bgr, BYTE *o, WORD n) { (void)bgr, (void)o, (void)n; }
static inline void gdi_vrgb(const BYTE *p, BYTE *bgr, WORD n) { (void)p, (void)bgr, (void)n; }
#endif
