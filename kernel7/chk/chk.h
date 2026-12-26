/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - ein Pruefkern, zwei Huellen: CHKDSK.EXE (FAPI32) und
 * AUTOCHK.EXE (nur native API, vor allen anderen Programmen).
 * Texte in CP437, wie sie auf den Bildschirm gehen. */
#ifndef CHK_H
#define CHK_H
#include <stdint.h>

struct chk {
    uint32_t sectors;                   /* des Laufwerks */
    uint32_t stamp;                     /* jetzt: FAT-Datum << 16 | Zeit */
    char     drive;                     /* 'C' */
    uint8_t  fix, verbose;
};
/* 0 keine Fehler, 1 behoben, 3 nicht (alle) behoben oder nicht pruefbar */
int   chk_fat(const struct chk *c);
void  chk_num(uint64_t v, const char *text);    /* Zeile der Uebersicht */

/* Liefert die Huelle. Sektoren ab Laufwerksanfang, 0 = gut */
int   chk_read(uint32_t sec, uint32_t n, void *buf);
int   chk_write(uint32_t sec, const void *buf);         /* einer */
int   chk_sync(void);                   /* alles auf dem Datentraeger? */
void  chk_out(const char *s);
int   chk_yes(void);                    /* J/N, zeigt die Antwort an */
void *chk_mem(uint32_t size);           /* genullt, belegt erst beim Zugriff */
void  chk_free(void *p);
void *memcpy(void *d, const void *s, __SIZE_TYPE__ n);
void *memset(void *d, int c, __SIZE_TYPE__ n);
#endif
