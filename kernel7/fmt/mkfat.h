/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - FAT (mkfat.c) und NTFS (mkntfs.c) anlegen, fuer FORMAT.EXE und
 * (host.c) den Baurechner. Texte in CP437. */
#ifndef MKFAT_H
#define MKFAT_H
#include <stdint.h>

struct fmt {
    /* gibt der Rufer vor */
    uint32_t sectors, hidden;           /* des Laufwerks; davor auf der Platte */
    uint16_t heads, spt;
    uint8_t  bits;                      /* 12, 16, 32; 0 = passend zur Groesse */
    uint8_t  floppy;                    /* Aufbau wie MS-DOS auf Disketten */
    uint8_t  ss;                        /* Sektoren der Platte: 512 << ss Byte; alles hier
                                         * zaehlt zu 512 */
    uint8_t  quick;                     /* Oberflaeche nicht pruefen */
    uint32_t serial, stamp;             /* stamp: FAT-Datum << 16 | Zeit */
    char     label[12];                 /* gross; "" = keine */
    uint8_t  want;                      /* Sektoren je Cluster, 0 = passend zur Groesse */
    uint8_t  mod, phase;                /* mod: erster Cluster bei Sektor % mod == phase */
    /* fmt_plan */
    uint32_t spc, nclus, per, data;     /* Sektoren je Cluster bzw. FAT */
    uint32_t res, root_n;
    uint8_t  media;                     /* Kennbyte, F8h = Festplatte */
    /* fmt_fat */
    uint32_t bad;                       /* gesperrte Cluster */
};
const char *fmt_plan(struct fmt *f);    /* 0 oder warum es nicht geht */
const char *fmt_fat(struct fmt *f);     /* 0 oder Meldung; nach fmt_plan */
/* dasselbe fuer NTFS; benutzt sectors, hidden, heads, spt, floppy, quick, serial, stamp und
 * label (CP437), fuellt nclus, data (belegte Cluster) und bad; spc 0 = passend zur Groesse, sonst 1 bis 8 */
const char *ntfs_plan(struct fmt *f);
const char *fmt_ntfs(struct fmt *f);
void fmt_nosys(uint8_t *b);             /* Bootsektor: "Kein Systemdatentraeger" */

/* Liefert die Huelle. Sektoren ab Laufwerksanfang, 0 = gut */
#define FMT_BUF 128                     /* Sektoren in fmt_buf */
extern uint8_t fmt_buf[FMT_BUF * 512];
int   fmt_read(uint32_t sec, uint32_t n, void *buf);
int   fmt_write(uint32_t sec, uint32_t n, const void *buf);
int   fmt_sync(void);
void  fmt_progress(unsigned percent);
uint16_t cp437_uni(uint8_t c);          /* utf.c */
void *memcpy(void *d, const void *s, __SIZE_TYPE__ n);
void *memmove(void *d, const void *s, __SIZE_TYPE__ n);
void *memset(void *d, int c, __SIZE_TYPE__ n);
#endif
