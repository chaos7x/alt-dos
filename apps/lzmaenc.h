/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * LZMA-Packer (lzmaenc.c): eigene Umsetzung nach der LZMA-Spezifikation
 * von Igor Pavlov (lzma-specification.txt, gemeinfrei). Woerterbuch
 * 128 KB bis 4 MB (lme_open nach Stufe und Speicher), Hash-Ketten,
 * verzoegerte Suche, Wiederholungsabstaende rep0-3. lc 3, lp 0, pb 2.
 * Daten werden zugeschoben (lme_feed), die Ausgabe geht an lme_write.
 */
#ifndef LZMAENC_H
#define LZMAENC_H

extern int (*lme_write)(const unsigned char *p, unsigned n);   /* 0 = ok */
extern unsigned long lme_nout;          /* geschriebene Bytes           */

extern unsigned long lme_dict;          /* Woerterbuchgroesse (Kopf)     */

extern int lme_lzma2;                   /* vor lme_open: LZMA2-Strom (XZ) */

int  lme_open(int level);               /* 3 * wn + 4 Segmente zu 64 KB  */
void lme_close(void);
void lme_begin(int level);              /* 1 (schnell) - 9 (gut)         */
int  lme_feed(const unsigned char *p, unsigned n);
int  lme_end(void);                     /* ohne Endmarke                 */
void lme_props(unsigned char *p5);      /* 5 Byte Eigenschaften          */

#endif
