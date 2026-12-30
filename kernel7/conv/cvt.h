/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Laufwerke umwandeln: zwischen Umwandler (conv.c) und Huelle (autoconv.c in
 * Ring 3, host.c auf dem Baurechner) */
#ifndef CVT_H
#define CVT_H
#include <stdint.h>

enum { K_FAT, K_NTFS, K_HPFS, K_EXT2, K_EXT3, K_EXT4 };
struct job {
    char     drive;
    uint8_t  kind;                      /* K_*: das soll es werden */
    uint8_t  bits;                      /* FAT: 12, 16, 32 oder 0 = passend */
    uint8_t  noea, verbose;
    uint8_t  gpt;
    uint32_t sectors, hidden;           /* wie jetzt; hidden: Anfang auf der Platte */
    uint16_t heads, spt;
    uint32_t time, stamp;               /* jetzt: Sekunden seit 1970; FAT-Datum << 16 | Zeit */
    uint32_t pages;                     /* so viele Seiten darf der Cache haben */
    uint32_t free_kb;
};
/* 0 = umgewandelt, 1 = nicht, alles wie vorher (Meldung ist da), 2 = beim Umschalten
 * gescheitert: das setzt der naechste Start fort */
int cv_main(struct job *j);

/* --- liefert die Huelle; Sektoren ab Laufwerksanfang, 0 = gut --- */
int   io_read(uint32_t sec, uint32_t n, void *buf);
int   io_write(uint32_t sec, uint32_t n, const void *buf);
int   io_sync(void);
void  io_out(const char *s);
void *io_mem(uint32_t size);            /* genullt, bleibt; 0 = keiner */
/* fn mit frisch geladenen Variablen laufen lassen (die Pruefkerne wollen das). Danach ist
 * alles weg, auch chk_mem, nur nicht io_mem und der Zeiger cv_state */
int   io_run(int (*fn)(void));
/* Partition ab start: Art type (07h, 83h ..., GPT nach type) und Anfang nstart */
int   io_table(uint32_t start, uint32_t nstart, uint8_t type);
extern struct cv *cv_state;

/* --- kern.c --- */
void  kern_start(const struct job *j);
extern uint32_t kern_inuse;

/* --- dos.c: FAPI-Aufrufe fuer die Quellen der 6.x --- */
void  dos_start(uint32_t sectors, uint32_t hidden, uint32_t stamp);
void  dos_end(void);
/* aus der Huelle: Platte des Laufwerks; n = 0: oeffnen (write = 1) und schliessen */
int   dos_disk(uint32_t sec, uint32_t n, void *b, int write);
uint32_t dos_disk_size(void);
void  dos_file(const void *p, uint32_t n);      /* das oeffnet DosOpen */
#endif
