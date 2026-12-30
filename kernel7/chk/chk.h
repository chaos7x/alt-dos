/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Pruefkerne (fat.c, uhpfs.c, uext.c, ntfs.c) und zwei Huellen: CHKDSK.EXE
 * (FAPI32) und AUTOCHK.EXE (nur native API, vor allen anderen Programmen).
 * Texte in CP437, wie sie auf den Bildschirm gehen. */
#ifndef CHK_H
#define CHK_H
#include <stdint.h>

struct chk {
    uint32_t sectors;                   /* des Laufwerks */
    uint32_t stamp;                     /* jetzt: FAT-Datum << 16 | Zeit */
    uint32_t free_kb;                   /* Speicher, den es geben darf; 0 = egal */
    char     drive;                     /* 'C' */
    uint8_t  fix, verbose;
    uint8_t  scan;                      /* /R: jeden Sektor lesen, nur mit fix */
};
/* 0 keine Fehler, 1 behoben, 3 nicht (alle) behoben oder nicht pruefbar */
int   chk_fat(const struct chk *c);
int   chk_hpfs(const struct chk *c);
int   chk_ext(const struct chk *c);             /* ext2, ext3, ext4 */
int   chk_ntfs(const struct chk *c);
int   chk_any(const struct chk *c);             /* was davon passt (kind.c) */
/* Anlegen, fuer FORMAT. label: hoechstens 11 bzw. 16 Zeichen; ask: fragen,
 * wenn es leer ist. 0 = gut, 3 = nicht, Meldungen sind schon da */
int   fmt_hpfs(unsigned drive, int quick, const char *label, int ask);
int   fmt_ext(unsigned drive, int art /* 0 ext2, 1 ext3, 2 ext4 */, int quick, const char *label, int ask);
void  ext_bsize(unsigned shift);        /* fuer fmt_ext: Bloecke zu 1 << shift, 0 = passend */
int   boot_ext(unsigned drive, const char *file);   /* Startcode, fuer SYS */
void  chk_num(uint64_t v, const char *text);    /* Zeile der Uebersicht */

/* /R (scan.c): bad(erster, Zahl) je Bereich, der sich nicht lesen laesst, step Sektoren am Stueck */
void  chk_scan(uint32_t from, uint32_t end, uint32_t step, void (*bad)(uint32_t sec, uint32_t n));

/* Liefert die Huelle. Sektoren ab Laufwerksanfang, 0 = gut */
int   chk_read(uint32_t sec, uint32_t n, void *buf);
int   chk_write(uint32_t sec, uint32_t n, const void *buf);
int   chk_sync(void);                   /* alles auf dem Datentraeger? */
void  chk_out(const char *s);
int   chk_yes(void);                    /* J/N, zeigt die Antwort an */
void *chk_mem(uint32_t size);           /* genullt, belegt erst beim Zugriff */
void  chk_free(void *p);
void *memcpy(void *d, const void *s, __SIZE_TYPE__ n);
void *memset(void *d, int c, __SIZE_TYPE__ n);
#endif
